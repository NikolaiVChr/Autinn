#include "Autinn.hpp"
#include "Autinn-resampler.hpp"
#include <cmath>
#include "Autinn-dsp.hpp"



/*

    Autinn VCV Rack Plugin
    Copyright (C) 2021  Nikolai V. Chr.

    Polyphonic + SIMD integration based on PR #28 by Vospi

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

**/

#define VCV_TO_MOOG 0.18f         // 0.18 to convert from VCV to Moog audio rate voltages.
#define INPUT_TO_CAPACITOR 0.05f  // factor for input voltage to voltage over capacitor in first stage. 0.035 is when +-5V input, will match the g tuning, but a little higher for effect.
#define DRIVE_MAX 4.0f
#define FREQ_MIN 20.0f            // standard Moog minimum cutoff
#define FREQ_MAX 18000.0f         // beyond 18000 it does not react well and g is very out of tune at higher frequencies anyway.
#define RESONANCE_MAX 1.0f

static constexpr int oversample2 = 2;
static constexpr int oversample4 = 4;
static constexpr int oversample8 = 8;

struct Flora : Module {
	enum ParamIds {
		CUTOFF_PARAM,
		CUTOFF_INFL_PARAM,
		RESONANCE_PARAM,
		RESONANCE_INFL_PARAM,
		DRIVE_PARAM,
		DRIVE_INFL_PARAM,
		NUM_PARAMS
	};
	enum InputIds {
		FLORA_INPUT,
		CUTOFF_INPUT,
		RESONANCE_INPUT,
		DRIVE_INPUT,
		FLORA_INPUT2,
		NUM_INPUTS
	};
	enum OutputIds {
		FLORA_OUTPUT,
		FLORA_OUTPUT2,
		//OUTPUT_W,
		NUM_OUTPUTS
	};
	enum LightIds {
		NUM_LIGHTS
	};

	//float Boltzman = 0.000086173303f;// eV/K
	//float t = 30.0f + 273.15f; // 30 celcius
	//float V_t = 2.0f * t * Boltzman; // thermal voltage * 2 (should be divided by q also). Thermal V should be around 0.026V, times 2 its 0.052. Something divided by that gets multiplied by 19.23.
	const float V_t = 2.0f * 0.026f;// more standard 2xthermalvoltage.
	const float inv_Vt = 1.0f / V_t;

	// Polyphony: voice c is processed in SIMD lane c % 4 of batch c / 4 (except in the paired layout below).
	static constexpr int MAX_VOICES = PORT_MAX_CHANNELS;
	static constexpr int BATCHES = MAX_VOICES / 4;
	// Sides: index 0 is left, 1 is right.
	const int inputIds[2] = {FLORA_INPUT, FLORA_INPUT2};
	const int outputIds[2] = {FLORA_OUTPUT, FLORA_OUTPUT2};

	float F_s = 0.0f;
	int current_oversample = 2;
	float gComp = 0.0f;
	bool autoLevel = false;// This adjusts the output gain to compensate for drive.

	// Context menu: where the number of voices comes from.
	enum VoiceModes {
		VOICES_FROM_AUDIO,// one voice per channel of the audio inputs (VCV's standard for filters)
		VOICES_FROM_AUDIO_OR_CV,// the largest channel count of the audio and CV inputs
	};
	int voiceMode = VOICES_FROM_AUDIO;

	// Cutoff tuning curve. Saved in the patch, so patches keep the tuning they were made with.
	enum Tunings {
		TUNING_V1,// original: about 49 Hz too high at 8x oversampling (69 Hz at the lowest knob setting)
		TUNING_V2,// self-oscillation within about 10 cents of the cutoff frequency, 20 Hz to 18 kHz
		NUM_TUNINGS
	};
	static constexpr int TUNING_LATEST = NUM_TUNINGS - 1;
	int tuning = TUNING_LATEST;
	int tuningUsed = TUNING_LATEST;// the tuning the cached g values were computed with

	// Per voice
	float g[MAX_VOICES] = {}; // tuning parameter
	float Gres[MAX_VOICES] = {};
	float F_c_prev[MAX_VOICES] = {};
	float F_s_prev[MAX_VOICES] = {};
	struct Upsamplers {
		FastUpsampler<oversample2, 16> upsampler2;
		FastUpsampler<oversample4, 16> upsampler4;
		FastUpsampler<oversample8, 16> upsampler8;
	};
	Upsamplers upsamplers[2][MAX_VOICES];// [side][voice]

	// Per side and batch of 4 voices: filter state and decimators
	struct Ladder {
		simd::float_4 y_a_prev = 0.0f, y_b_prev = 0.0f, y_c_prev = 0.0f, y_d_prev = 0.0f, y_d_prev_prev = 0.0f;
		simd::float_4 W_a_prev = 0.0f, W_b_prev = 0.0f, W_c_prev = 0.0f;
	};
	struct Decimators {
		dsp::Decimator<oversample2, 16, simd::float_4> decimator2;
		dsp::Decimator<oversample4, 16, simd::float_4> decimator4;
		dsp::Decimator<oversample8, 16, simd::float_4> decimator8;
	};
	Ladder ladder[2][BATCHES];
	Decimators decimators[2][BATCHES];

	// Stereo with 1 or 2 voices: both sides share one batch, lanes (voice 0 L, 0 R, 1 L, 1 R),
	// so it takes one SIMD pass instead of two.
	Ladder pairLadder;
	Decimators pairDecimators;
	bool paired = false;

	// Number of voices that ran on the previous sample, per side. The others hold old state.
	int activeVoices[2] = {0, 0};
	// Oversampling used on the previous sample. Each amount has its own resamplers.
	int prevOversample = 0;

	Flora() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(CUTOFF_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff"," Hz",FREQ_MAX/FREQ_MIN, FREQ_MIN);
		configParam<Param4Digits>(CUTOFF_INFL_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff CV", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(RESONANCE_PARAM, 0.0f, RESONANCE_MAX, 0.0f, "Resonance", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(RESONANCE_INFL_PARAM, 0.0f, RESONANCE_MAX/5.0f, 0.0f, "Resonance CV", "%", 0.0f, 500.0f);
		configParam<Param4Digits>(DRIVE_INFL_PARAM, 0.0f, DRIVE_MAX/5.0f, 0.0f, "Drive CV", "%", 0.0f, 125.0f);
		configParam<Param3Digits>(DRIVE_PARAM, 0.0f, DRIVE_MAX, 1.00f, "Drive", " dB", -10, 20);
		configBypass(FLORA_INPUT, FLORA_OUTPUT);
		configBypass(FLORA_INPUT2, FLORA_OUTPUT2);

		configInput(CUTOFF_INPUT, "1V/Oct Cutoff CV");
		configInput(RESONANCE_INPUT, "Resonance CV");
		configInput(DRIVE_INPUT, "Drive CV");

		configInput(FLORA_INPUT, "Left");
		configInput(FLORA_INPUT2, "Right");
		configOutput(FLORA_OUTPUT, "Left");
		configOutput(FLORA_OUTPUT2, "Right");
	}

	void process(const ProcessArgs &args) override;
	simd::float_4 processBatch(Ladder &state, Decimators &decimators, const simd::float_4* inInter, int oversample_protected, simd::float_4 g, simd::float_4 Gres, simd::float_4 r);
	void writeOutput(int side, int c, float out, Ladder &state, int lane, float inv_drive);

	// Where one side of one voice lives: its batch's filter state and decimators, and its lane.
	struct Slot {
		Ladder *state;
		Decimators *decimators;
		int lane;
	};
	Slot slot(int side, int c, bool inPairedLayout);
	void resetVoice(int side, int c);
	void switchLayout(bool toPaired, int channels, const bool *connected, int oversample);
	static float toExp(float x);

	json_t *dataToJson() override {
		json_t *root = json_object();
		//json_object_set_new(root, "Gcomp", json_righteal((double) gComp));
		json_object_set_new(root, "autoLevel", json_boolean(autoLevel));
		json_object_set_new(root, "voiceMode", json_integer(voiceMode));
		json_object_set_new(root, "tuning", json_integer(tuning));
		return root;
	}

	void dataFromJson(json_t *rootJ) override {
		//json_t *ext = json_object_get(rootJ, "Gcomp");
		//if (ext)
		//	gComp = (float) json_number_value(ext);
		json_t *ext2 = json_object_get(rootJ, "autoLevel");
		if (ext2)
			autoLevel = json_boolean_value(ext2);

		json_t *modeJ = json_object_get(rootJ, "voiceMode");// absent in older patches: keep the default
		if (modeJ)
			voiceMode = clamp((int) json_integer_value(modeJ), (int) VOICES_FROM_AUDIO, (int) VOICES_FROM_AUDIO_OR_CV);

		// Patches saved before tuning versions existed do not have this key: they keep the original
		// tuning. A version from a newer plugin than this one falls back to the latest known.
		json_t *tuningJ = json_object_get(rootJ, "tuning");
		tuning = tuningJ ? clamp((int) json_integer_value(tuningJ), 0, TUNING_LATEST) : (int) TUNING_V1;
	}

	void onReset(const ResetEvent& e) override {
		gComp = 0.0f;
		autoLevel = false;
		voiceMode = VOICES_FROM_AUDIO;
		tuning = TUNING_LATEST;
		current_oversample = 2;
		Module::onReset(e);
	}

	static int getOversampleAmount(float sampleRate);
};

static const float LOG_FREQ_RANGE = logf(FREQ_MAX/FREQ_MIN);

float Flora::toExp(const float x) {
	// 0 to 1 to exp range
	return FREQ_MIN * expf( x*LOG_FREQ_RANGE );
}


int Flora::getOversampleAmount(const float sampleRate) {
	if (sampleRate < 50000.0f) return 8;
	if (sampleRate < 100000.0f) return 4;
	if (sampleRate < 200000.0f) return 2;
	return 1;
}

// Clears one SIMD lane of a decimator's history.
template <class D>
static void clearLane(D &decimator, int lane) {
	for (simd::float_4 &x : decimator.inBuffer) {
		x[lane] = 0.0f;
	}
}

// Reads one lane of a decimator's history, newest sample first.
// The decimator writes at inIndex, so its newest sample is at inIndex - 1.
template <int OS, class D>
static void readLane(const D &decimator, int lane, float *history) {
	const int length = OS * 16;
	for (int i = 0; i < length; i++) {
		history[i] = decimator.inBuffer[(decimator.inIndex - 1 - i + length) % length][lane];
	}
}

// Writes one lane of history (newest first) into a decimator that was just reset (inIndex 0),
// so the newest sample goes at the end of the buffer.
template <int OS, class D>
static void writeLane(D &decimator, int lane, const float *history) {
	const int length = OS * 16;
	for (int i = 0; i < length; i++) {
		decimator.inBuffer[length - 1 - i][lane] = history[i];
	}
}

Flora::Slot Flora::slot(int side, int c, bool inPairedLayout) {
	if (inPairedLayout) {
		return {&pairLadder, &pairDecimators, 2 * c + side};
	}
	return {&ladder[side][c / 4], &decimators[side][c / 4], c % 4};
}

void Flora::resetVoice(int side, int c) {
	// Start voice c on this side from silence: filter state and resampler history.
	const Slot v = slot(side, c, paired);
	v.state->y_a_prev[v.lane] = 0.0f;
	v.state->y_b_prev[v.lane] = 0.0f;
	v.state->y_c_prev[v.lane] = 0.0f;
	v.state->y_d_prev[v.lane] = 0.0f;
	v.state->y_d_prev_prev[v.lane] = 0.0f;
	v.state->W_a_prev[v.lane] = 0.0f;
	v.state->W_b_prev[v.lane] = 0.0f;
	v.state->W_c_prev[v.lane] = 0.0f;
	clearLane(v.decimators->decimator2, v.lane);
	clearLane(v.decimators->decimator4, v.lane);
	clearLane(v.decimators->decimator8, v.lane);
	upsamplers[side][c].upsampler2.reset();
	upsamplers[side][c].upsampler4.reset();
	upsamplers[side][c].upsampler8.reset();
}

void Flora::switchLayout(bool toPaired, int channels, const bool *connected, int oversample) {
	// Moves the voices that keep running to the other layout: filter state and the history of the
	// decimator in use, so they continue exactly as if nothing happened. At most 2 voices per side
	// move, since one of the two layouts is the paired one.
	int keep[2];
	float state[2][2][8];// [side][voice][state variable]
	float history[2][2][oversample8 * 16];// [side][voice][newest first]
	for (int side = 0; side < 2; side++) {
		keep[side] = connected[side] ? std::min({activeVoices[side], channels, 2}) : 0;
		for (int c = 0; c < keep[side]; c++) {
			const Slot from = slot(side, c, paired);
			const Ladder &l = *from.state;
			const simd::float_4 *vars[8] = {&l.y_a_prev, &l.y_b_prev, &l.y_c_prev, &l.y_d_prev, &l.y_d_prev_prev, &l.W_a_prev, &l.W_b_prev, &l.W_c_prev};
			for (int k = 0; k < 8; k++) {
				state[side][c][k] = (*vars[k])[from.lane];
			}
			if (oversample == oversample2) readLane<oversample2>(from.decimators->decimator2, from.lane, history[side][c]);
			if (oversample == oversample4) readLane<oversample4>(from.decimators->decimator4, from.lane, history[side][c]);
			if (oversample == oversample8) readLane<oversample8>(from.decimators->decimator8, from.lane, history[side][c]);
		}
	}

	// Clear the batches the voices move into. Lanes not written below belong to voices that
	// are not running and are reset before they run.
	if (toPaired) {
		pairLadder = Ladder();
		pairDecimators.decimator2.reset();
		pairDecimators.decimator4.reset();
		pairDecimators.decimator8.reset();
	}
	else {
		for (int side = 0; side < 2; side++) {
			ladder[side][0] = Ladder();
			decimators[side][0].decimator2.reset();
			decimators[side][0].decimator4.reset();
			decimators[side][0].decimator8.reset();
		}
	}
	paired = toPaired;

	for (int side = 0; side < 2; side++) {
		for (int c = 0; c < keep[side]; c++) {
			const Slot to = slot(side, c, paired);
			Ladder &l = *to.state;
			simd::float_4 *vars[8] = {&l.y_a_prev, &l.y_b_prev, &l.y_c_prev, &l.y_d_prev, &l.y_d_prev_prev, &l.W_a_prev, &l.W_b_prev, &l.W_c_prev};
			for (int k = 0; k < 8; k++) {
				(*vars[k])[to.lane] = state[side][c][k];
			}
			if (oversample == oversample2) writeLane<oversample2>(to.decimators->decimator2, to.lane, history[side][c]);
			if (oversample == oversample4) writeLane<oversample4>(to.decimators->decimator4, to.lane, history[side][c]);
			if (oversample == oversample8) writeLane<oversample8>(to.decimators->decimator8, to.lane, history[side][c]);
		}
	}
}

void Flora::writeOutput(int side, int c, float out, Ladder &state, int lane, float inv_drive) {
	if(!std::isfinite(out) || out > 100.0f || out < -100.0f) {
		out = 0.0f;

		// Reset all State Variables of this voice to 0 to stop the NaN
		state.y_a_prev[lane] = 0.0f; state.y_b_prev[lane] = 0.0f; state.y_c_prev[lane] = 0.0f;
		state.y_d_prev[lane] = 0.0f; state.y_d_prev_prev[lane] = 0.0f;
		state.W_a_prev[lane] = 0.0f; state.W_b_prev[lane] = 0.0f; state.W_c_prev[lane] = 0.0f;
	}
	outputs[outputIds[side]].setVoltage(out/inv_drive, c);
}

void Flora::process(const ProcessArgs &args) {
	// Implements a 4-Pole transistor ladder LP filter
	// notice conversion between Moog Volts and VCV Rack Volts
	// VCV Rack audio rate is +-5V, Moog is +-0.9V
	// VCV Rack CV is +-5V or 0V-10V

	// TODO: Need at least x2 over-sampling [done]
	// TODO: Implement non-linear as fast function [done]
	// TODO: Light that indicates saturation of circuit. [done, and removed again]
	// TODO: Tune F_c. [done]
	// TODO: Tune r. [done]
	// TODO: Setting for how many poles [wont do, cause g and resonance tuned to 4 right now]
	// TODO: In Rack 0.6: Tune the cutoff CV and infl param. [done]
	// TODO: Increase passband gain when turning up resonance. [done]
	// TODO: Make cutoff knob be logarithmic [done]
	// TODO: Convert to drive knob with CV [done]
	// TODO: Pre-decimation filtering for anti-aliasing [done]
	// TODO: Protection against non finite numbers. [done]
	// TODO: Passband gain compensation amount should be selectable via context menu. [done]
	// TODO: Higher pole decimation filters. [done]
	// TODO: Switch decimation and upsampling filters to Rack API. [done]
	// TODO: Add auto level option in context menu to counter low drive settings. [done]
	// TODO: Polyphony with SIMD [done]

	const bool connected[2] = {outputs[FLORA_OUTPUT].isConnected(), outputs[FLORA_OUTPUT2].isConnected()};
	// One voice per channel of the audio inputs, at least one. Optionally the CV inputs can add
	// voices: a mono audio input is then shared by all voices, and voices beyond the channels of
	// a polyphonic audio input get 0V.
	int channels = std::max({1, inputs[FLORA_INPUT].getChannels(), inputs[FLORA_INPUT2].getChannels()});
	if (voiceMode == VOICES_FROM_AUDIO_OR_CV) {
		channels = std::max({channels, inputs[CUTOFF_INPUT].getChannels(), inputs[RESONANCE_INPUT].getChannels(), inputs[DRIVE_INPUT].getChannels()});
	}

	const int oversample_protected = getOversampleAmount(args.sampleRate);
	if (oversample_protected != prevOversample) {
		// Each oversampling amount has its own resamplers, holding old history: restart all voices.
		activeVoices[0] = 0;
		activeVoices[1] = 0;
		prevOversample = oversample_protected;
	}

	// Stereo with at most 2 voices runs in the paired layout. When that changes, the running
	// voices move to the other layout and continue unchanged.
	const bool usePaired = connected[0] and connected[1] and channels <= 2;
	if (usePaired != paired) {
		switchLayout(usePaired, channels, connected, oversample_protected);
	}

	for (int side = 0; side < 2; side++) {
		const int voices = connected[side] ? channels : 0;
		// A voice that did not run on the previous sample (new voice, or its output was just
		// connected) starts from silence instead of from the state it was left in.
		for (int c = activeVoices[side]; c < voices; c++) {
			resetVoice(side, c);
		}
		activeVoices[side] = voices;
		outputs[outputIds[side]].setChannels(voices);
	}
	if (!connected[0] and !connected[1]) {
		return;
	}
	F_s   = args.sampleRate*float(oversample_protected);

	// The tuning can be switched in the context menu: then recompute g and Gres for all voices.
	const int tuningNow = tuning;
	if (tuningNow != tuningUsed) {
		tuningUsed = tuningNow;
		for (int c = 0; c < MAX_VOICES; c++) {
			F_c_prev[c] = -1.0f;
		}
	}

	// Per voice values
	float r[MAX_VOICES];
	float inv_drive[MAX_VOICES];
	float inInter[2][oversample8][MAX_VOICES];// [side][oversample step][voice]
	const int batches = (channels + 3) / 4;
	for (int c = channels; c < 4 * batches; c++) {
		// Unused lanes of the last batch get 0 input and resonance, which keeps those filters idle.
		r[c] = 0.0f;
		for (int i = 0; i < oversample_protected; i++) {
			inInter[0][i][c] = inInter[1][i][c] = 0.0f;
		}
	}

	for (int c = 0; c < channels; c++) {
		float drive = clamp(params[DRIVE_PARAM].getValue()+inputs[DRIVE_INPUT].getPolyVoltage(c)*params[DRIVE_INFL_PARAM].getValue(),0.0f,DRIVE_MAX);

		r[c]  = clamp(params[RESONANCE_PARAM].getValue()+(inputs[RESONANCE_INPUT].getPolyVoltage(c)*params[RESONANCE_INFL_PARAM].getValue()), 0.0f, RESONANCE_MAX);
		float input_cutoff =  std::exp2f(inputs[CUTOFF_INPUT].getPolyVoltage(c)*params[CUTOFF_INFL_PARAM].getValue());
		float F_c   = clamp(Flora::toExp(params[CUTOFF_PARAM].getValue())*input_cutoff, FREQ_MIN, FREQ_MAX);

		if (F_c != F_c_prev[c] || F_s != F_s_prev[c]) {
			auto w_c = double(2.0*M_PI*F_c/F_s);// cutoff in radians per sample.
			// w_c can be very tiny, so we use double:
			if (tuningNow == TUNING_V1) {
				// Original tuning, for patches saved before V2.
				g[c] = float(V_t * (0.0008116984 + w_c * (0.9724111 + w_c * (-0.5077766 + w_c * 0.1534058))));
			} else {
				// Tuned so self-oscillation lands on the cutoff frequency: within about 10 cents from
				// 20 Hz to 18 kHz at all sample rates. Fitted through 0 to the g measured for 48 target
				// frequencies, minimizing the error in cents.
				g[c] = float(V_t * (w_c * (1.01018627 + w_c * (-0.276257612 + w_c * (-0.809599585 + w_c * 0.890929734)))));
			}
			Gres[c] = float(1.037174 + w_c * (3.606925 + w_c * (7.074555 + w_c * (-18.14674 + w_c * 9.364587))));
		}
		F_c_prev[c] = F_c;
		F_s_prev[c] = F_s;

		inv_drive[c] = VCV_TO_MOOG*INPUT_TO_CAPACITOR*((autoLevel && drive != 0.0f)?clamp(drive,0.10f,DRIVE_MAX):1.0f);

		for (int side = 0; side < 2; side++) {
			if (connected[side]) {
				float in = inputs[inputIds[side]].getPolyVoltage(c)*drive*VCV_TO_MOOG*INPUT_TO_CAPACITOR;
				float up[oversample8];
				if (oversample_protected == oversample2) {
					upsamplers[side][c].upsampler2.process(in, up);
				} else if (oversample_protected == oversample4) {
					upsamplers[side][c].upsampler4.process(in, up);
				} else if (oversample_protected == oversample8) {
					upsamplers[side][c].upsampler8.process(in, up);
				} else {
					up[0] = in;// 200 kHz and above: no oversampling
				}
				for (int i = 0; i < oversample_protected; i++) {
					inInter[side][i][c] = up[i];
				}
			}
		}
	}

	if (paired) {
		// Both sides of up to 2 voices in one batch: voice c, side s is lane 2 * c + s.
		float g4[4] = {}, Gres4[4] = {}, r4[4] = {}, in4[oversample8][4] = {};
		for (int c = 0; c < channels; c++) {
			for (int side = 0; side < 2; side++) {
				const int lane = 2 * c + side;
				g4[lane] = g[c];
				Gres4[lane] = Gres[c];
				r4[lane] = r[c];
				for (int i = 0; i < oversample_protected; i++) {
					in4[i][lane] = inInter[side][i][c];
				}
			}
		}
		simd::float_4 in[oversample8];
		for (int i = 0; i < oversample_protected; i++) {
			in[i] = simd::float_4::load(in4[i]);
		}
		const simd::float_4 out4 = processBatch(pairLadder, pairDecimators, in, oversample_protected, simd::float_4::load(g4), simd::float_4::load(Gres4), simd::float_4::load(r4));
		for (int c = 0; c < channels; c++) {
			for (int side = 0; side < 2; side++) {
				writeOutput(side, c, out4[2 * c + side], pairLadder, 2 * c + side, inv_drive[c]);
			}
		}
		return;
	}

	for (int b = 0; b < batches; b++) {
		const simd::float_4 g4 = simd::float_4::load(&g[4 * b]);
		const simd::float_4 Gres4 = simd::float_4::load(&Gres[4 * b]);
		const simd::float_4 r4 = simd::float_4::load(&r[4 * b]);

		for (int side = 0; side < 2; side++) {
			if (!connected[side]) {
				continue;
			}
			simd::float_4 in4[oversample8];
			for (int i = 0; i < oversample_protected; i++) {
				in4[i] = simd::float_4::load(&inInter[side][i][4 * b]);
			}
			const simd::float_4 out4 = processBatch(ladder[side][b], decimators[side][b], in4, oversample_protected, g4, Gres4, r4);

			for (int lane = 0; lane < 4; lane++) {
				const int c = 4 * b + lane;
				if (c >= channels) {
					break;
				}
				writeOutput(side, c, out4[lane], ladder[side][b], lane, inv_drive[c]);
			}
		}
	}
}

simd::float_4 Flora::processBatch(Ladder &state, Decimators &decimators, const simd::float_4* inInter, int oversample_protected, simd::float_4 g, simd::float_4 Gres, simd::float_4 r) {
	// The 4 filters of one batch, one per SIMD lane. Same arithmetic as the scalar filter per lane,
	// but in float instead of double.
	// The state is copied to local variables, so the compiler can keep it in registers.
	simd::float_4 y_a_prev = state.y_a_prev;
	simd::float_4 y_b_prev = state.y_b_prev;
	simd::float_4 y_c_prev = state.y_c_prev;
	simd::float_4 y_d_prev = state.y_d_prev;
	simd::float_4 y_d_prev_prev = state.y_d_prev_prev;
	simd::float_4 W_a_prev = state.W_a_prev;
	simd::float_4 W_b_prev = state.W_b_prev;
	simd::float_4 W_c_prev = state.W_c_prev;
	simd::float_4 outBuf  [oversample8];

	for (int i = 0; i < oversample_protected; i++) {
		// x is the voltage over the capacitor in the first stage:
		simd::float_4 x   = inInter[i] - 2.0f*r*Gres*(y_d_prev+y_d_prev_prev) + 1e-9f;//unit and a half feedback delay to get phaseshift close to 180 deg at cutoff.

		// 1st transistor stage:
		const simd::float_4 y_a = y_a_prev+g*(tanh_fast_high( x*inv_Vt )-W_a_prev);
		const simd::float_4 W_a = tanh_fast_high( y_a*inv_Vt );
		// 2nd transistor stage:
		const simd::float_4 y_b = y_b_prev+g*(W_a-W_b_prev);
		const simd::float_4 W_b = tanh_fast_high( y_b*inv_Vt );
		// 3rd transistor stage:
		const simd::float_4 y_c = y_c_prev+g*(W_b-W_c_prev);
		const simd::float_4 W_c = tanh_fast_high( y_c*inv_Vt );
		// 4th transistor stage:
		const simd::float_4 y_d = y_d_prev+g*(W_c-tanh_fast_high( y_d_prev*inv_Vt ));

		// record stuff for next step
		y_d_prev_prev = y_d_prev;
		y_a_prev = y_a;
		y_b_prev = y_b;
		y_c_prev = y_c;
		y_d_prev = y_d;

		W_a_prev = W_a;
		W_b_prev = W_b;
		W_c_prev = W_c;

		outBuf[i] = y_d;
	}
	state.y_a_prev = y_a_prev;
	state.y_b_prev = y_b_prev;
	state.y_c_prev = y_c_prev;
	state.y_d_prev = y_d_prev;
	state.y_d_prev_prev = y_d_prev_prev;
	state.W_a_prev = W_a_prev;
	state.W_b_prev = W_b_prev;
	state.W_c_prev = W_c_prev;

	if (oversample_protected == oversample2) {
		return decimators.decimator2.process(outBuf);
	} else if (oversample_protected == oversample4) {
		return decimators.decimator4.process(outBuf);
	} else if (oversample_protected == oversample8) {
		return decimators.decimator8.process(outBuf);
	}
	return outBuf[0];// 200 kHz and above: no oversampling
}

struct FloraWidget : ModuleWidget {
	FloraWidget(Flora *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/RetriModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		//addParam(createParam<RoundMediumAutinnKnob>(Vec(75, RACK_GRID_HEIGHT-275-HALF_KNOB_MED), module, Flora::CUTOFF_PARAM));
		auto cutKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT-275-HALF_KNOB_MED), module, Flora::CUTOFF_PARAM);
		cutKnob->setModulation(Flora::CUTOFF_INPUT, [](float cv, float val, float att) {
					// Calculate how many Octaves the knob covers
					const float totalOctaves = std::log2f(FREQ_MAX / FREQ_MIN);
					// 2. Scale CV so 1V = 1 Octave of knob travel
					float cvNormalized = (cv*att) / totalOctaves;
					// 3. Add to knob position (Linear Pitch Space)
					return clamp(val + cvNormalized, 0.0f, 1.0f);
				}, Flora::CUTOFF_INFL_PARAM);
		addParam(cutKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT-275-HALF_KNOB_SMALL), module, Flora::CUTOFF_INFL_PARAM));

		//addParam(createParam<RoundMediumAutinnKnob>(Vec(75, RACK_GRID_HEIGHT-205-HALF_KNOB_MED), module, Flora::RESONANCE_PARAM));
		auto qKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT-205-HALF_KNOB_MED), module, Flora::RESONANCE_PARAM);
		qKnob->setModulation(Flora::RESONANCE_INPUT, [](float cv, float val, float att) {
					return clamp(val + cv*att, 0.0f, RESONANCE_MAX);
				}, Flora::RESONANCE_INFL_PARAM);
		addParam(qKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT-205-HALF_KNOB_SMALL), module, Flora::RESONANCE_INFL_PARAM));

		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT-135-HALF_KNOB_SMALL), module, Flora::DRIVE_INFL_PARAM));
		//addParam(createParam<RoundMediumAutinnKnob>(Vec(75, RACK_GRID_HEIGHT-135-HALF_KNOB_MED), module, Flora::DRIVE_PARAM));
		auto drvKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT-135-HALF_KNOB_MED), module, Flora::DRIVE_PARAM);
		drvKnob->setModulation(Flora::DRIVE_INPUT, [](float cv, float val, float att) {
					return clamp(val + cv*att, 0.0f, DRIVE_MAX);
				}, Flora::DRIVE_INFL_PARAM);
		addParam(drvKnob);


		addInput(createInput<InPortAutinn>(Vec(10.f, RACK_GRID_HEIGHT-275.f-HALF_PORT), module, Flora::CUTOFF_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10.f, RACK_GRID_HEIGHT-205.f-HALF_PORT), module, Flora::RESONANCE_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10.f, RACK_GRID_HEIGHT-135.f-HALF_PORT), module, Flora::DRIVE_INPUT));

		addInput(createInput<InPortAutinn>(Vec(9.f * RACK_GRID_WIDTH*0.15f-HALF_PORT, 300.f), module, Flora::FLORA_INPUT));
		addInput(createInput<InPortAutinn>(Vec(9.f * RACK_GRID_WIDTH*0.35f-HALF_PORT, 300.f), module, Flora::FLORA_INPUT2));
		addOutput(createOutput<OutPortAutinn>(Vec(9.f * RACK_GRID_WIDTH*0.60f-HALF_PORT, 300.f), module, Flora::FLORA_OUTPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(9.f * RACK_GRID_WIDTH*0.85f-HALF_PORT, 300.f), module, Flora::FLORA_OUTPUT2));
		//addOutput(createOutput<OutPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Flora::OUTPUT_W));
	}

	void appendContextMenu(Menu* menu) override {
		auto* a = dynamic_cast<Flora*>(module);
		assert(a);

		//menu->addChild(new MenuLabel());
		//menu->addChild(new EmphasizeMenuItem(a, "Passband gain comp.",  1.0f));
		//menu->addChild(new EmphasizeMenuItem(a, "Medium compensation",  0.5f));
		//menu->addChild(new EmphasizeMenuItem(a, "No compensation", 0.0f));

		menu->addChild(new MenuLabel());
		menu->addChild(createBoolPtrMenuItem("Auto level", "", &a->autoLevel));
		menu->addChild(createIndexPtrSubmenuItem("Polyphony", {"Voices from audio inputs", "Voices from audio or CV inputs, whichever has more"}, &a->voiceMode));
		menu->addChild(createIndexPtrSubmenuItem("Cutoff tuning", {"v1: legacy (older patches)", "v2: accurate"}, &a->tuning));
	}
};

Model *modelFlora = createModel<Flora, FloraWidget>("Retri");