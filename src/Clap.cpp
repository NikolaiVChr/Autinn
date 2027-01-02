#include "Autinn.hpp"
#include "Autinn-metaldrum.hpp"
#include "Autinn-clap.hpp"

/*

	Autinn VCV Rack Plugin
	Copyright (C) 2026  Nikolai V. Chr.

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

// Hands: hand claps. The sound is Autinn-clap.hpp. A module of its own, as it has a knob more than the metal drums
// (MetalDrum), but it works as they do: 16 voices, one per trigger channel; the knobs and CVs are read every 33 samples
// and at each hit. People, Spread and Tail are for the next hit, the others also change a sounding one.
struct Clap : Module {
	// Patches save a knob by its place in this list, and a cable by its jack's, so new ones only go at the end.
	// MetaModule keeps a knob as its position between min and max, and 10 V of CV always spans the whole range.
	enum ParamIds {
		TUNE_PARAM,
		DECAY_PARAM,
		TONE_PARAM,
		BLEND_PARAM,
		SPREAD_PARAM,
		DRIVE_PARAM,
		TAIL_PARAM,
		PEOPLE_PARAM,
		NUM_PARAMS
	};
	enum InputIds {
		TRIG_INPUT,
		ACCENT_INPUT,
		VOCT_INPUT,
		DECAY_CV_INPUT,
		TONE_CV_INPUT,
		BLEND_CV_INPUT,
		SPREAD_CV_INPUT,
		DRIVE_CV_INPUT,
		TAIL_CV_INPUT,
		PEOPLE_CV_INPUT,
		NUM_INPUTS
	};
	enum OutputIds {
		AUDIO_OUTPUT,
		NUM_OUTPUTS
	};
	enum LightIds {
		ACT_LIGHT,
		NUM_LIGHTS
	};

	static constexpr int MAX_CHANNELS = 16;
	static constexpr int CV_DIVIDER = 33;          // read the knobs and CVs every this many samples
	static constexpr float TUNE_RANGE = 24.0f;     // semitones, each way
	static constexpr float TUNE_LIMIT = 4.0f;      // octaves, each way, with V/OCT
	static constexpr float DECAY_MIN = -3.0f;      // the decay time is 2^knob of the designed one: 1/8x
	static constexpr float DECAY_MAX = 2.0f;       // to 4x
	static constexpr float TONE_MAX = 1.0f;        // -1 to 1
	static constexpr float SPREAD_MAX = 40.0f;     // ms
	static constexpr float SPREAD_DEFAULT = 11.0f;
	static constexpr float DRIVE_MAX = 5.0f;       // gain 1 to 6, as the other drums
	static constexpr float DRIVE_DEFAULT = 0.5f;
	static constexpr float TAIL_DEFAULT = 0.5f;    // as designed
	static constexpr float BLEND_DEFAULT = 1.0f;   // the hands
	static constexpr float PEOPLE_MIN = 1.0f;
	static constexpr float PEOPLE_MAX = float(clap::MAX_PEOPLE);
	static constexpr float PEOPLE_DEFAULT = 4.0f;
	static constexpr float LIGHT_TIME = 0.2f;      // s
	static constexpr float CATCH_TIME = 0.003f;    // s: an accent may come this much after its trigger (see MetalDrum)

	clap::Voice voice[MAX_CHANNELS];
	dsp::SchmittTrigger triggers[MAX_CHANNELS];
	float catchLeft[MAX_CHANNELS] = {};   // seconds left to catch this hit's accent
	float accent[MAX_CHANNELS] = {};      // 0 to 1: the max seen in the catch time
	float sampleRate = 0.0f;              // what the voices are set for; 0 = not yet
	int divider = CV_DIVIDER;
	float lightDecay = 0.0f;

	Clap() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(TUNE_PARAM, -TUNE_RANGE, TUNE_RANGE, 0.0f, "Tune", " semitones");
		configParam(DECAY_PARAM, DECAY_MIN, DECAY_MAX, 0.0f, "Decay", "x", 2.0f);
		configParam(TONE_PARAM, -TONE_MAX, TONE_MAX, 0.0f, "Tone", "%", 0.0f, 100.0f);
		configParam(BLEND_PARAM, 0.0f, 1.0f, BLEND_DEFAULT, "Blend", "% acoustic", 0.0f, 100.0f)
			->description = "0 % = drum machine. 100 % = acoustic.";
		configParam(SPREAD_PARAM, 0.0f, SPREAD_MAX, SPREAD_DEFAULT, "Spread", " ms");
		configParam<Param3Digits>(DRIVE_PARAM, 0.0f, DRIVE_MAX, DRIVE_DEFAULT, "Drive", "");
		configParam<AmountQuantity>(TAIL_PARAM, 0.0f, 1.0f, TAIL_DEFAULT, "Tail", " dB");
		configParam(PEOPLE_PARAM, PEOPLE_MIN, PEOPLE_MAX, PEOPLE_DEFAULT, "People")->snapEnabled = true;

		configInput(TRIG_INPUT, "Trigger");
		configInput(ACCENT_INPUT, "Accent amount");
		configInput(VOCT_INPUT, "V/Oct");
		configInput(DECAY_CV_INPUT, "Decay CV");
		configInput(TONE_CV_INPUT, "Tone CV");
		configInput(BLEND_CV_INPUT, "Blend CV");
		configInput(SPREAD_CV_INPUT, "Spread CV");
		configInput(DRIVE_CV_INPUT, "Drive CV");
		configInput(TAIL_CV_INPUT, "Tail CV");
		configInput(PEOPLE_CV_INPUT, "People CV");
		configOutput(AUDIO_OUTPUT, "Audio");

		setSampleRate(44100.0f);   // until process() knows the engine's rate
	}

	/// Every voice from scratch at this rate, each with a seed of its own
	void setSampleRate(float rate) {
		sampleRate = rate;
		for (int c = 0; c < MAX_CHANNELS; c++) {
			voice[c].init(rate, random::u32(), random::u32());
			catchLeft[c] = 0.0f;
			accent[c] = 0.0f;
		}
		divider = CV_DIVIDER;   // read everything at the next sample
	}

	void onReset(const ResetEvent& e) override {
		Module::onReset(e);
		setSampleRate(sampleRate);
		for (int c = 0; c < MAX_CHANNELS; c++) outputs[AUDIO_OUTPUT].setVoltage(0.0f, c);
	}

	/// A port's voltage for channel c, or 0 when it is not finite (NaN from a misbehaving module)
	float finitePolyVoltage(int id, int c) {
		const float v = inputs[id].getPolyVoltage(c);
		return std::isfinite(v) ? v : 0.0f;
	}

	/// 0 V (or unplugged) a hit as always, 10 V full accent
	float accentNow(int c) {
		return clamp(finitePolyVoltage(ACCENT_INPUT, c) * 0.1f, 0.0f, 1.0f);
	}

	static float velocityFor(float accentAmount) {
		return clap::PLAIN_VELOCITY + (1.0f - clap::PLAIN_VELOCITY) * accentAmount;
	}

	/// How many clap: the knob and its CV, in whole people. Also what the knob's arc shows.
	static float peopleFor(float knob, float cv) {
		return std::round(knobPlusCv(knob, cv, PEOPLE_MIN, PEOPLE_MAX));
	}

	float knobAndCv(int param, int input, int c, float min, float max) {
		return knobPlusCv(params[param].getValue(), finitePolyVoltage(input, c), min, max);
	}

	/// The knobs and CVs of channel c into its voice. The voice only works things out again for what changed.
	void voiceSettings(int c) {
		auto& v = voice[c];
		const float octaves = params[TUNE_PARAM].getValue() / 12.0f + finitePolyVoltage(VOCT_INPUT, c);
		v.setTuneDecay(std::exp2(clamp(octaves, -TUNE_LIMIT, TUNE_LIMIT)), std::exp2(knobAndCv(DECAY_PARAM, DECAY_CV_INPUT, c, DECAY_MIN, DECAY_MAX)));
		v.setTone(knobAndCv(TONE_PARAM, TONE_CV_INPUT, c, -TONE_MAX, TONE_MAX));
		v.setBlend(knobAndCv(BLEND_PARAM, BLEND_CV_INPUT, c, 0.0f, 1.0f));
		// The accent is velocity and drive together, as on Shut and Unshut: a full one doubles the gain into the drive
		const float drive = knobAndCv(DRIVE_PARAM, DRIVE_CV_INPUT, c, 0.0f, DRIVE_MAX);
		v.setDrive(drive + accent[c] * (1.0f + drive));
		clap::Crowd crowd;
		crowd.people = int(peopleFor(params[PEOPLE_PARAM].getValue(), finitePolyVoltage(PEOPLE_CV_INPUT, c)));
		crowd.spread = 0.001f * knobAndCv(SPREAD_PARAM, SPREAD_CV_INPUT, c, 0.0f, SPREAD_MAX);
		crowd.tail = AmountQuantity::gain(knobAndCv(TAIL_PARAM, TAIL_CV_INPUT, c, 0.0f, 1.0f));
		v.setCrowd(crowd);
	}

	void process(const ProcessArgs& args) override {
		if (!outputs[AUDIO_OUTPUT].isConnected()) return;
		if (args.sampleRate != sampleRate) setSampleRate(args.sampleRate);

		const int channels = std::max(1, inputs[TRIG_INPUT].getChannels());
		outputs[AUDIO_OUTPUT].setChannels(channels);

		if (++divider >= CV_DIVIDER) {
			divider = 0;
			for (int c = 0; c < channels; c++) voiceSettings(c);
		}

		bool hitNow = false;
		for (int c = 0; c < channels; c++) {
			if (triggers[c].process(inputs[TRIG_INPUT].getPolyVoltage(c))) {
				catchLeft[c] = CATCH_TIME;
				accent[c] = accentNow(c);
				voiceSettings(c);   // the hit starts with the CVs as they are now
				voice[c].hit(velocityFor(accent[c]));
				hitNow = true;
			}
			else if (catchLeft[c] > 0.0f) {
				catchLeft[c] -= args.sampleTime;
				const float a = accentNow(c);
				if (a > accent[c]) {   // the accent came after its trigger
					accent[c] = a;
					voice[c].raiseVelocity(velocityFor(a));
					voiceSettings(c);
				}
			}
			outputs[AUDIO_OUTPUT].setVoltage(voice[c].sounding() ? voice[c].process() : 0.0f, c);
		}

		if (hitNow) lightDecay = 1.0f;
		lightDecay = std::max(0.0f, lightDecay - args.sampleTime / LIGHT_TIME);
		lights[ACT_LIGHT].setBrightness(lightDecay);
	}
};

struct ClapWidget : ModuleWidget {
	/// A knob that shows its CV as an arc, by the Autinn standard
	template <typename Knob>
	void arcKnob(Clap* module, Vec pos, int param, int input, float minValue, float maxValue) {
		auto* knob = createParamCentered<Knob>(pos, module, param);
		knob->setModulation(input, [minValue, maxValue](float cv, float val, float att) {
			return knobPlusCv(val, cv, minValue, maxValue);
		});
		addParam(knob);
	}

	void input(Clap* module, int column, int row, int id) {
		addInput(createInputCentered<InPortAutinn>(Vec(drumPanel::COLUMN_X[column], drumPanel::ROW_Y[row]), module, id));
	}

	ClapWidget(Clap* module) {
		using namespace drumPanel;
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/ClapModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Top: TUNE (its CV is V/OCT) and DECAY, the activity light between them
		addParam(createParamCentered<RoundMediumAutinnKnob>(Vec(BIG_KNOB_X[0], BIG_KNOB_Y), module, Clap::TUNE_PARAM));
		arcKnob<AutinnArcMidKnob>(module, Vec(BIG_KNOB_X[1], BIG_KNOB_Y), Clap::DECAY_PARAM, Clap::DECAY_CV_INPUT, Clap::DECAY_MIN, Clap::DECAY_MAX);
		addChild(createLightCentered<SmallLight<GreenLight>>(Vec(LIGHT_X, BIG_KNOB_Y), module, Clap::ACT_LIGHT));

		// Row 1: TONE, BLEND, SPREAD, DRIVE
		arcKnob<AutinnArcSmallKnob>(module, Vec(COLUMN_X[0], ROW_Y[0]), Clap::TONE_PARAM, Clap::TONE_CV_INPUT, -Clap::TONE_MAX, Clap::TONE_MAX);
		arcKnob<AutinnArcSmallKnob>(module, Vec(COLUMN_X[1], ROW_Y[0]), Clap::BLEND_PARAM, Clap::BLEND_CV_INPUT, 0.0f, 1.0f);
		arcKnob<AutinnArcSmallKnob>(module, Vec(COLUMN_X[2], ROW_Y[0]), Clap::SPREAD_PARAM, Clap::SPREAD_CV_INPUT, 0.0f, Clap::SPREAD_MAX);
		arcKnob<AutinnArcSmallKnob>(module, Vec(COLUMN_X[3], ROW_Y[0]), Clap::DRIVE_PARAM, Clap::DRIVE_CV_INPUT, 0.0f, Clap::DRIVE_MAX);

		// Row 2: TRIG, ACCENT, and the knobs PEOPLE and TAIL
		input(module, 0, 1, Clap::TRIG_INPUT);
		input(module, 1, 1, Clap::ACCENT_INPUT);
		auto* peopleKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[2], ROW_Y[1]), module, Clap::PEOPLE_PARAM);
		peopleKnob->setModulation(Clap::PEOPLE_CV_INPUT, [](float cv, float val, float att) {
			return Clap::peopleFor(val, cv);
		});
		addParam(peopleKnob);
		arcKnob<AutinnArcSmallKnob>(module, Vec(COLUMN_X[3], ROW_Y[1]), Clap::TAIL_PARAM, Clap::TAIL_CV_INPUT, 0.0f, 1.0f);

		// Row 3: CVs for TONE, BLEND, SPREAD and TAIL
		input(module, 0, 2, Clap::TONE_CV_INPUT);
		input(module, 1, 2, Clap::BLEND_CV_INPUT);
		input(module, 2, 2, Clap::SPREAD_CV_INPUT);
		input(module, 3, 2, Clap::TAIL_CV_INPUT);

		// Row 4: V/OCT, and CVs for DECAY, PEOPLE and DRIVE
		input(module, 0, 3, Clap::VOCT_INPUT);
		input(module, 1, 3, Clap::DECAY_CV_INPUT);
		input(module, 2, 3, Clap::PEOPLE_CV_INPUT);
		input(module, 3, 3, Clap::DRIVE_CV_INPUT);

		addOutput(createOutputCentered<OutPortAutinn>(Vec(COLUMN_X[3], OUT_Y), module, Clap::AUDIO_OUTPUT));
	}
};

Model *modelClap = createModel<Clap, ClapWidget>("Clap");