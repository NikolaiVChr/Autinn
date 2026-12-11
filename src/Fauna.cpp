#include "Autinn.hpp"
#include "Autinn-resampler.hpp"
#include <cmath>

/*

    Autinn VCV Rack Plugin
    Copyright (C) 2026  Nikolai V. Chr.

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
#define FREQ_MAX 20000.0f         // beyond 18,000 it does not react well and g is very out of tune at higher frequencies anyway.
#define RESONANCE_MAX 1.0f

struct Fauna : Module {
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
		FAUNA_INPUT,
		CUTOFF_INPUT,
		RESONANCE_INPUT,
		DRIVE_INPUT,
		FAUNA_INPUT2,
		NUM_INPUTS
	};
	enum OutputIds {
		FAUNA_OUTPUT,
		FAUNA_OUTPUT2,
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
	const int inputIds[2] = {FAUNA_INPUT, FAUNA_INPUT2};
	const int outputIds[2] = {FAUNA_OUTPUT, FAUNA_OUTPUT2};

	float F_s = 0.0f;
	const int current_oversample = 2;
	bool autoLevel = false;// This adjusts the output gain to compensate for drive.

	// Context menu: where the number of voices comes from.
	enum VoiceModes {
		VOICES_FROM_AUDIO,// one voice per channel of the audio inputs (VCV's standard for filters)
		VOICES_FROM_AUDIO_OR_CV,// the largest channel count of the audio and CV inputs
	};
	int voiceMode = VOICES_FROM_AUDIO;

	// Per voice
	float g[MAX_VOICES] = {}; // tuning parameter
	float F_c_prev[MAX_VOICES] = {};
	float F_s_prev[MAX_VOICES] = {};
	FastUpsampler<2, 8> upsampler2[2][MAX_VOICES];// [side][voice]

	// Per side and batch of 4 voices
	struct Ladder {
		simd::float_4 s1 = 0.0f, s2 = 0.0f, s3 = 0.0f, s4 = 0.0f;
	};
	using Decimator4 = dsp::Decimator<2, 8, simd::float_4>;
	static constexpr int DECIMATOR_LENGTH = 2 * 8;// samples of history in a decimator
	Ladder ladder[2][BATCHES];
	Decimator4 decimator2[2][BATCHES];

	// Stereo with 1 or 2 voices: both sides share one batch, lanes (voice 0 L, 0 R, 1 L, 1 R),
	// so it takes one SIMD pass instead of two.
	Ladder pairLadder;
	Decimator4 pairDecimator;
	bool paired = false;

	// Number of voices that ran on the previous sample, per side. The others hold old state.
	int activeVoices[2] = {0, 0};

	Fauna() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(Fauna::CUTOFF_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff"," Hz",FREQ_MAX/FREQ_MIN, FREQ_MIN);
		configParam<Param4Digits>(Fauna::CUTOFF_INFL_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff CV", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(Fauna::RESONANCE_PARAM, 0.0f, RESONANCE_MAX, 0.0f, "Resonance", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(Fauna::RESONANCE_INFL_PARAM, 0.0f, RESONANCE_MAX/5.0f, 0.0f, "Resonance CV", "%", 0.0f, 500.0f);
		configParam<Param4Digits>(Fauna::DRIVE_INFL_PARAM, 0.0f, DRIVE_MAX/5.0f, 0.0f, "Drive CV", "%", 0.0f, 125.0f);
		configParam<Param3Digits>(Fauna::DRIVE_PARAM, 0.0f, DRIVE_MAX, 1.00f, "Drive", " dB", -10, 20);
		configBypass(FAUNA_INPUT, FAUNA_OUTPUT);
		configBypass(FAUNA_INPUT2, FAUNA_OUTPUT2);

		configInput(CUTOFF_INPUT, "1V/Oct Cutoff CV");
		configInput(RESONANCE_INPUT, "Resonance CV");
		configInput(DRIVE_INPUT, "Drive CV");

		configInput(FAUNA_INPUT, "Left");
		configInput(FAUNA_INPUT2, "Right");
		configOutput(FAUNA_OUTPUT, "Left");
		configOutput(FAUNA_OUTPUT2, "Right");
	}

	void process(const ProcessArgs &args) override;
	simd::float_4 processBatch(Ladder &state, Decimator4 &decimator, const simd::float_4* inInter, simd::float_4 g, simd::float_4 r);
	void writeOutput(int side, int c, float out, Ladder &state, int lane, float inv_drive);

	// Where one side of one voice lives: its batch's filter state and decimator, and its lane.
	struct Slot {
		Ladder *state;
		Decimator4 *decimator;
		int lane;
	};
	Slot slot(int side, int c, bool inPairedLayout);
	void resetVoice(int side, int c);
	void switchLayout(bool toPaired, int channels, const bool *connected);
	static float toExp(float x);

	json_t *dataToJson() override {
		json_t *root = json_object();
		json_object_set_new(root, "autoLevel", json_boolean(autoLevel));
		json_object_set_new(root, "voiceMode", json_integer(voiceMode));
		return root;
	}

	void dataFromJson(json_t *rootJ) override {
		json_t *ext2 = json_object_get(rootJ, "autoLevel");
		if (ext2)
			autoLevel = json_boolean_value(ext2);

		json_t *modeJ = json_object_get(rootJ, "voiceMode");// absent in older patches: keep the default
		if (modeJ)
			voiceMode = clamp((int) json_integer_value(modeJ), (int) VOICES_FROM_AUDIO, (int) VOICES_FROM_AUDIO_OR_CV);

	}

	void onReset(const ResetEvent& e) override {
		autoLevel = false;
		voiceMode = VOICES_FROM_AUDIO;
		Module::onReset(e);
	}
};

static const float LOG_FREQ_RANGE = float(logf(FREQ_MAX/FREQ_MIN));

float Fauna::toExp(float x) {
	// 0 to 1 to exp range
	return FREQ_MIN * expf( x*LOG_FREQ_RANGE );
}

Fauna::Slot Fauna::slot(int side, int ch, bool inPairedLayout) {
	if (inPairedLayout) {
		return {&pairLadder, &pairDecimator, 2 * ch + side};
	}
	return {&ladder[side][ch / 4], &decimator2[side][ch / 4], ch % 4};
}

void Fauna::resetVoice(int side, int ch) {
	// Start voice c on this side from silence: filter state and resampler history.
	const Slot v = slot(side, ch, paired);
	v.state->s1[v.lane] = 0.0f;
	v.state->s2[v.lane] = 0.0f;
	v.state->s3[v.lane] = 0.0f;
	v.state->s4[v.lane] = 0.0f;
	for (simd::float_4 &x : v.decimator->inBuffer) {
		x[v.lane] = 0.0f;
	}
	upsampler2[side][ch].reset();
}

void Fauna::switchLayout(bool toPaired, int channels, const bool *connected) {
	// Moves the voices that keep running to the other layout: filter state and decimator
	// history, so they continue exactly as if nothing happened. At most 2 voices per side
	// move, since one of the two layouts is the paired one.
	int keep[2];
	float state[2][2][4];// [side][voice][s1..s4]
	float history[2][2][DECIMATOR_LENGTH];// [side][voice][newest first]
	for (int side = 0; side < 2; side++) {
		keep[side] = connected[side] ? std::min({activeVoices[side], channels, 2}) : 0;
		for (int c = 0; c < keep[side]; c++) {
			const Slot from = slot(side, c, paired);
			state[side][c][0] = from.state->s1[from.lane];
			state[side][c][1] = from.state->s2[from.lane];
			state[side][c][2] = from.state->s3[from.lane];
			state[side][c][3] = from.state->s4[from.lane];
			// The decimator writes at inIndex, so its newest sample is at inIndex - 1.
			const Decimator4 &d = *from.decimator;
			for (int i = 0; i < DECIMATOR_LENGTH; i++) {
				history[side][c][i] = d.inBuffer[(d.inIndex - 1 - i + DECIMATOR_LENGTH) % DECIMATOR_LENGTH][from.lane];
			}
		}
	}

	// Clear the batches the voices move into. Lanes not written below belong to voices that
	// are not running and are reset before they run.
	if (toPaired) {
		pairLadder = Ladder();
		pairDecimator.reset();
	}
	else {
		for (int side = 0; side < 2; side++) {
			ladder[side][0] = Ladder();
			decimator2[side][0].reset();
		}
	}
	paired = toPaired;

	for (int side = 0; side < 2; side++) {
		for (int c = 0; c < keep[side]; c++) {
			const Slot to = slot(side, c, paired);
			to.state->s1[to.lane] = state[side][c][0];
			to.state->s2[to.lane] = state[side][c][1];
			to.state->s3[to.lane] = state[side][c][2];
			to.state->s4[to.lane] = state[side][c][3];
			// After reset() inIndex is 0, so the newest sample goes at the end of the buffer.
			for (int i = 0; i < DECIMATOR_LENGTH; i++) {
				to.decimator->inBuffer[DECIMATOR_LENGTH - 1 - i][to.lane] = history[side][c][i];
			}
		}
	}
}

void Fauna::writeOutput(int side, int c, float out, Ladder &state, int lane, float inv_drive) {
	if(!std::isfinite(out) || out > 100.0f || out < -100.0f) {
		out = 0.0f;
		// Reset all State Variables of this voice to 0 to stop the NaN
		state.s1[lane] = 0.0f; state.s2[lane] = 0.0f; state.s3[lane] = 0.0f; state.s4[lane] = 0.0f;
	}
	outputs[outputIds[side]].setVoltage(out/inv_drive, c);
}

void Fauna::process(const ProcessArgs &args) {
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
	// TODO: Implement zero-delay feedback [done]
	// TODO: Polyphony with SIMD [done]

	const bool connected[2] = {outputs[FAUNA_OUTPUT].isConnected(), outputs[FAUNA_OUTPUT2].isConnected()};
	// One voice per channel of the audio inputs, at least one. Optionally the CV inputs can add
	// voices: a mono audio input is then shared by all voices, and voices beyond the channels of
	// a polyphonic audio input get 0V.
	int channels = std::max({1, inputs[FAUNA_INPUT].getChannels(), inputs[FAUNA_INPUT2].getChannels()});
	if (voiceMode == VOICES_FROM_AUDIO_OR_CV) {
		channels = std::max({channels, inputs[CUTOFF_INPUT].getChannels(), inputs[RESONANCE_INPUT].getChannels(), inputs[DRIVE_INPUT].getChannels()});
	}

	// Stereo with at most 2 voices runs in the paired layout. When that changes, the running
	// voices move to the other layout and continue unchanged.
	const bool usePaired = connected[0] and connected[1] and channels <= 2;
	if (usePaired != paired) {
		switchLayout(usePaired, channels, connected);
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
	F_s   = args.sampleRate*current_oversample;

	// Per voice values
	float r[MAX_VOICES];
	float inv_drive[MAX_VOICES];
	float inInter[2][2][MAX_VOICES];// [side][oversample step][voice]
	const int batches = (channels + 3) / 4;
	for (int c = channels; c < 4 * batches; c++) {
		// Unused lanes of the last batch get 0 input and resonance, which keeps those filters idle.
		r[c] = 0.0f;
		inInter[0][0][c] = inInter[0][1][c] = inInter[1][0][c] = inInter[1][1][c] = 0.0f;
	}

	for (int c = 0; c < channels; c++) {
		float drive = clamp(params[DRIVE_PARAM].getValue()+inputs[DRIVE_INPUT].getPolyVoltage(c)*params[DRIVE_INFL_PARAM].getValue(),0.0f,DRIVE_MAX);

		r[c]  = clamp(params[RESONANCE_PARAM].getValue()+(inputs[RESONANCE_INPUT].getPolyVoltage(c)*params[RESONANCE_INFL_PARAM].getValue()), 0.0f, RESONANCE_MAX);
		float input_cutoff =  std::exp2f(inputs[CUTOFF_INPUT].getPolyVoltage(c)*params[CUTOFF_INFL_PARAM].getValue());
		float F_c   = clamp(this->toExp(params[CUTOFF_PARAM].getValue())*input_cutoff, FREQ_MIN, FREQ_MAX);

		if (F_c != F_c_prev[c] || F_s != F_s_prev[c]) {
			// Bilinear Transform pre-warping
			g[c] = std::tan(float(M_PI) * F_c / F_s);
		}
		F_c_prev[c] = F_c;
		F_s_prev[c] = F_s;

		inv_drive[c] = VCV_TO_MOOG*INPUT_TO_CAPACITOR*((autoLevel && drive != 0.0f)?clamp(drive,0.10f,DRIVE_MAX):1.0f);

		for (int side = 0; side < 2; side++) {
			if (connected[side]) {
				float in = inputs[inputIds[side]].getPolyVoltage(c)*drive*VCV_TO_MOOG*INPUT_TO_CAPACITOR;
				float up[2];
				upsampler2[side][c].process(in, up);
				inInter[side][0][c] = up[0];
				inInter[side][1][c] = up[1];
			}
		}
	}

	if (paired) {
		// Both sides of up to 2 voices in one batch: voice c, side s is lane 2 * c + s.
		float g4[4] = {}, r4[4] = {}, in4[2][4] = {};
		for (int c = 0; c < channels; c++) {
			for (int side = 0; side < 2; side++) {
				const int lane = 2 * c + side;
				g4[lane] = g[c];
				r4[lane] = r[c];
				in4[0][lane] = inInter[side][0][c];
				in4[1][lane] = inInter[side][1][c];
			}
		}
		const simd::float_4 in[2] = {simd::float_4::load(in4[0]), simd::float_4::load(in4[1])};
		const simd::float_4 out4 = processBatch(pairLadder, pairDecimator, in, simd::float_4::load(g4), simd::float_4::load(r4));
		for (int c = 0; c < channels; c++) {
			for (int side = 0; side < 2; side++) {
				writeOutput(side, c, out4[2 * c + side], pairLadder, 2 * c + side, inv_drive[c]);
			}
		}
		return;
	}

	for (int b = 0; b < batches; b++) {
		const simd::float_4 g4 = simd::float_4::load(&g[4 * b]);
		const simd::float_4 r4 = simd::float_4::load(&r[4 * b]);

		for (int side = 0; side < 2; side++) {
			if (!connected[side]) {
				continue;
			}
			const simd::float_4 in4[2] = {simd::float_4::load(&inInter[side][0][4 * b]), simd::float_4::load(&inInter[side][1][4 * b])};
			const simd::float_4 out4 = processBatch(ladder[side][b], decimator2[side][b], in4, g4, r4);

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

simd::float_4 Fauna::processBatch(Ladder &state, Decimator4 &decimator, const simd::float_4* inInter, simd::float_4 g, simd::float_4 r) {
	// The 4 filters of one batch, one per SIMD lane. Same arithmetic as the scalar filter, per lane.
	// The state is copied to local variables, so the compiler can keep it in registers.
	simd::float_4 s1 = state.s1;
	simd::float_4 s2 = state.s2;
	simd::float_4 s3 = state.s3;
	simd::float_4 s4 = state.s4;
	simd::float_4 outBuf  [2];

	const simd::float_4 G = g / (1.0f + g);
	const simd::float_4 k = 4.0f * r;
	const simd::float_4 G2 = G * G;
	const simd::float_4 G3 = G2 * G;
	const simd::float_4 G4 = G3 * G;

	for (int i = 0; i < current_oversample; i++) {
		const simd::float_4 S1 = s1 / (1.0f + g);
		const simd::float_4 S2 = s2 / (1.0f + g);
		const simd::float_4 S3 = s3 / (1.0f + g);
		const simd::float_4 S4 = s4 / (1.0f + g);


		const simd::float_4 drive_in = inInter[i] * inv_Vt;

		// Pure Linear ZDF Feedback Prediction
		const simd::float_4 feedback_linear = (G4 * drive_in + G3 * S1 + G2 * S2 + G * S3 + S4) / (1.0f + k * G4);

		// Use a hard clamp strictly to prevent NaN blowouts under heavy drive.
		const simd::float_4 feedback = clamp(feedback_linear, -2.0f, 2.0f);

		const simd::float_4 x = drive_in - k * feedback;

		// Audio path (1-pass explicit TPT updates)
		const simd::float_4 y0 = tanh_fast_high(x);
		const simd::float_4 v1 = (y0 - s1) * G;
		const simd::float_4 y1 = s1 + v1;
		s1 = 2.0f * y1 - s1;

		const simd::float_4 y1_sat = tanh_fast_high(y1);
		const simd::float_4 v2 = (y1_sat - s2) * G;
		const simd::float_4 y2 = s2 + v2;
		s2 = 2.0f * y2 - s2;

		const simd::float_4 y2_sat = tanh_fast_high(y2);
		const simd::float_4 v3 = (y2_sat - s3) * G;
		const simd::float_4 y3 = s3 + v3;
		s3 = 2.0f * y3 - s3;

		const simd::float_4 y3_sat = tanh_fast_high(y3);
		const simd::float_4 v4 = (y3_sat - s4) * G;
		const simd::float_4 y4 = s4 + v4;
		s4 = 2.0f * y4 - s4;

		outBuf[i] = y4 * V_t;
	}
	state.s1 = s1;
	state.s2 = s2;
	state.s3 = s3;
	state.s4 = s4;
	return decimator.process(outBuf);
}

struct FaunaWidget : ModuleWidget {
	FaunaWidget(Fauna *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/FaunaModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		//addParam(createParam<RoundMediumAutinnKnob>(Vec(75, RACK_GRID_HEIGHT-275-HALF_KNOB_MED), module, Fauna::CUTOFF_PARAM));
		auto cutKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT-275-HALF_KNOB_MED), module, Fauna::CUTOFF_PARAM);
		cutKnob->setModulation(Fauna::CUTOFF_INPUT, [](float cv, float val, float att) {
					// Calculate how many Octaves the knob covers
					const float totalOctaves = std::log2f(FREQ_MAX / FREQ_MIN);
					// 2. Scale CV so 1V = 1 Octave of knob travel
					float cvNormalized = (cv*att) / totalOctaves;
					// 3. Add to knob position (Linear Pitch Space)
					return clamp(val + cvNormalized, 0.0f, 1.0f);
				}, Fauna::CUTOFF_INFL_PARAM);
		addParam(cutKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT-275-HALF_KNOB_SMALL), module, Fauna::CUTOFF_INFL_PARAM));

		//addParam(createParam<RoundMediumAutinnKnob>(Vec(75, RACK_GRID_HEIGHT-205-HALF_KNOB_MED), module, Fauna::RESONANCE_PARAM));
		auto qKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT-205-HALF_KNOB_MED), module, Fauna::RESONANCE_PARAM);
		qKnob->setModulation(Fauna::RESONANCE_INPUT, [](float cv, float val, float att) {
					return clamp(val + cv*att, 0.0f, RESONANCE_MAX);
				}, Fauna::RESONANCE_INFL_PARAM);
		addParam(qKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT-205-HALF_KNOB_SMALL), module, Fauna::RESONANCE_INFL_PARAM));

		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT-135-HALF_KNOB_SMALL), module, Fauna::DRIVE_INFL_PARAM));
		//addParam(createParam<RoundMediumAutinnKnob>(Vec(75, RACK_GRID_HEIGHT-135-HALF_KNOB_MED), module, Fauna::DRIVE_PARAM));
		auto drvKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT-135-HALF_KNOB_MED), module, Fauna::DRIVE_PARAM);
		drvKnob->setModulation(Fauna::DRIVE_INPUT, [](float cv, float val, float att) {
					return clamp(val + cv*att, 0.0f, DRIVE_MAX);
				}, Fauna::DRIVE_INFL_PARAM);
		addParam(drvKnob);


		addInput(createInput<InPortAutinn>(Vec(10, RACK_GRID_HEIGHT-275-HALF_PORT), module, Fauna::CUTOFF_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10, RACK_GRID_HEIGHT-205-HALF_PORT), module, Fauna::RESONANCE_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10, RACK_GRID_HEIGHT-135-HALF_PORT), module, Fauna::DRIVE_INPUT));

		addInput(createInput<InPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.15-HALF_PORT, 300), module, Fauna::FAUNA_INPUT));
		addInput(createInput<InPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.35-HALF_PORT, 300), module, Fauna::FAUNA_INPUT2));
		addOutput(createOutput<OutPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.60-HALF_PORT, 300), module, Fauna::FAUNA_OUTPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.85-HALF_PORT, 300), module, Fauna::FAUNA_OUTPUT2));
		//addOutput(createOutput<OutPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Fauna::OUTPUT_W));
	}

	void appendContextMenu(Menu* menu) override {
		Fauna* a = dynamic_cast<Fauna*>(module);
		assert(a);

		//menu->addChild(new MenuLabel());
		//menu->addChild(new EmphasizeMenuItem(a, "Passband gain comp.",  1.0f));
		//menu->addChild(new EmphasizeMenuItem(a, "Medium compensation",  0.5f));
		//menu->addChild(new EmphasizeMenuItem(a, "No compensation", 0.0f));

		menu->addChild(new MenuLabel());
		menu->addChild(createBoolPtrMenuItem("Auto level", "", &a->autoLevel));
		menu->addChild(createIndexPtrSubmenuItem("Polyphony", {"Voices from audio inputs", "Voices from audio or CV inputs, whichever has more"}, &a->voiceMode));
	}
};

Model *modelFauna = createModel<Fauna, FaunaWidget>("Fauna");