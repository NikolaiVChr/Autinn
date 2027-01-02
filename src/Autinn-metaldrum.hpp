#pragma once
#include "Autinn.hpp"
#include "Autinn-metal.hpp"
#include <cmath>
#include <algorithm>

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

/*
 * Clash (crash), Cruise (ride), Edgy (rim), Shut and Unshut (hi-hats): one module and one panel layout, five drums. What differs is in a
 * traits struct in each drum's .cpp: which voice and specs it plays, the names of its two character knobs, how it
 * takes ACCENT, and whether it has CHOKE. The sound itself is in Autinn-metal.hpp.
 *
 * As Stomp and Punch: 16 voices, one per trigger channel; the knobs and CVs are read every 33 samples and at each
 * hit, and act at once, also on a ringing hit; CVs follow the Autinn standard (knobPlusCv: 10 V across the range).
 */

/**
 * The character knobs (BLOOM, PING, ATTACK, SIZZLE, WIRES, WASH, LOOSE, BODY): 0 to 1, noon = as designed. The gain is (2 x knob)^3, so the
 * knob works as a mixer's fader: silent at 0, -18 dB at a quarter, as designed at noon, +10.6 dB at three quarters,
 * +18 dB (metal::MAX_AMOUNT) at full. Shown in dB.
 */
struct AmountQuantity : ParamQuantity {
	static float gain(float knob) {
		const float g = 2.0f * knob;
		return g * g * g;
	}

	float getDisplayValue() override {
		const float g = gain(getValue());
		return (g > 0.0f) ? 20.0f * std::log10(g) : -INFINITY;
	}

	std::string getDisplayValueString() override {
		if (getValue() <= 0.0f) return "-inf";
		return string::f("%+.1f", getDisplayValue());
	}

	void setDisplayValue(float dB) override {
		setValue(0.5f * std::cbrt(std::pow(10.0f, dB / 20.0f)));   // -inf dB gives 0
	}
};

template <typename Traits>
struct MetalDrum : Module {
	// MetaModule keeps a knob as its position
	// between min and max, and 10 V of CV always spans the whole range.
	enum ParamIds {
		TUNE_PARAM,
		DECAY_PARAM,
		TONE_PARAM,
		BLEND_PARAM,
		CHARACTER_PARAM,   // Clash: BLOOM. Cruise: PING. Edgy: WIRES. Shut: ATTACK. Unshut: SIZZLE.
		DRIVE_PARAM,
		WASH_PARAM,        // WASH. Edgy: BODY. Shut, Unshut: LOOSE.
		NUM_PARAMS
	};
	enum InputIds {
		TRIG_INPUT,
		ACCENT_INPUT,
		CHOKE_INPUT,       // not on Edgy and Shut
		VOCT_INPUT,
		DECAY_CV_INPUT,
		TONE_CV_INPUT,
		BLEND_CV_INPUT,
		CHARACTER_CV_INPUT,
		WASH_CV_INPUT,
		DRIVE_CV_INPUT,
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
	static constexpr float TUNE_LIMIT = 4.0f;      // octaves, each way, with V/OCT: past it the machine's squares would
	                                               // move more than one period per (2x) sample at 96 kHz and up
	static constexpr float DECAY_MIN = -3.0f;      // the decay time is 2^knob of the designed one: 1/8x
	static constexpr float DECAY_MAX = 2.0f;       // to 4x
	static constexpr float TONE_MAX = 1.0f;        // -1 to 1
	static constexpr float DRIVE_MAX = 5.0f;       // gain 1 to 6, as Stomp and Punch
	static constexpr float DECAY_DEFAULT = 0.0f;   // 1x: as designed
	static constexpr float BLEND_DEFAULT = 1.0f;   // the modal engine
	static constexpr float AMOUNT_DEFAULT = 0.5f;  // as designed
	static constexpr float LIGHT_TIME = 0.2f;      // s, as Stomp

	// The accent CV of a hit. Each voice keeps reading it for CATCH_TIME after its trigger: in Rack every cable delays
	// a sample, so a sequencer's accent can come a sample or two after its trigger. A higher accent in that time
	// raises the hit (as Stomp and Punch); later changes do nothing.
	static constexpr float CATCH_TIME = 0.003f;

	typename Traits::Voice voice[MAX_CHANNELS];
	dsp::SchmittTrigger triggers[MAX_CHANNELS];
	dsp::SchmittTrigger chokes[MAX_CHANNELS];
	float catchLeft[MAX_CHANNELS] = {};   // seconds left to catch this hit's accent
	float accent[MAX_CHANNELS] = {};      // 0 to 1: the max seen in the catch time
	float sampleRate = 0.0f;              // what the voices are set for; 0 = not yet
	int divider = CV_DIVIDER;
	float lightDecay = 0.0f;

	// The knobs, read every CV_DIVIDER samples
	float tuneKnob = 0.0f, decayKnob = DECAY_DEFAULT, toneKnob = 0.0f, blendKnob = BLEND_DEFAULT;
	float characterKnob = AMOUNT_DEFAULT, washKnob = AMOUNT_DEFAULT, driveKnob = Traits::DRIVE_DEFAULT;

	MetalDrum() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(TUNE_PARAM, -TUNE_RANGE, TUNE_RANGE, 0.0f, "Tune", " semitones");
		configParam(DECAY_PARAM, DECAY_MIN, DECAY_MAX, DECAY_DEFAULT, "Decay", "x", 2.0f);
		configParam(TONE_PARAM, -TONE_MAX, TONE_MAX, 0.0f, "Tone", "%", 0.0f, 100.0f);
		configParam(BLEND_PARAM, 0.0f, 1.0f, BLEND_DEFAULT, "Blend", "% acoustic", 0.0f, 100.0f)
			->description = "0 % = drum machine. 100 % = acoustic.";
		configAmount(CHARACTER_PARAM, Traits::characterName(), Traits::CHARACTER_IN_DB);
		configParam<Param3Digits>(DRIVE_PARAM, 0.0f, DRIVE_MAX, Traits::DRIVE_DEFAULT, "Drive", "");
		configAmount(WASH_PARAM, Traits::washName(), Traits::WASH_IN_DB);

		configInput(TRIG_INPUT, "Trigger");
		configInput(ACCENT_INPUT, "Accent amount");
		if (Traits::HAS_CHOKE) configInput(CHOKE_INPUT, "Choke");
		configInput(VOCT_INPUT, "V/Oct");
		configInput(DECAY_CV_INPUT, "Decay CV");
		configInput(TONE_CV_INPUT, "Tone CV");
		configInput(BLEND_CV_INPUT, "Blend CV");
		configInput(CHARACTER_CV_INPUT, std::string(Traits::characterName()) + " CV");
		configInput(WASH_CV_INPUT, std::string(Traits::washName()) + " CV");
		configInput(DRIVE_CV_INPUT, "Drive CV");
		configOutput(AUDIO_OUTPUT, "Audio");

		setSampleRate(44100.0f);   // until process() knows the engine's rate
	}

	/// A character knob. In dB where it is the level of something, in % where it goes from one sound to another.
	void configAmount(int param, const char* name, bool inDb) {
		if (inDb) configParam<AmountQuantity>(param, 0.0f, 1.0f, AMOUNT_DEFAULT, name, " dB");
		else configParam(param, 0.0f, 1.0f, AMOUNT_DEFAULT, name, "%", 0.0f, 100.0f);
	}

	/// Every voice from scratch at this rate. A seed of its own for every voice and every module: with fixed seeds,
	/// two modules hit by the same trigger made exactly the same noise (as found on Stomp and Punch).
	void setSampleRate(float rate) {
		sampleRate = rate;
		for (int c = 0; c < MAX_CHANNELS; c++) {
			Traits::init(voice[c], rate, random::u32(), random::u32());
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

	static float accentVolts(float volts) {
		return clamp(volts * 0.1f, 0.0f, 1.0f);   // 0 V (or unplugged) a hit as always, 10 V full accent
	}

	/// The velocity a hit is struck at. Cruise takes its accent as velocity; Clash and Edgy as drive (driveFor); Shut and
	/// Unshut as both.
	static float velocityFor(float accentAmount) {
		if (!Traits::ACCENT_AS_VELOCITY) return 1.0f;
		return Traits::plainVelocity() + (1.0f - Traits::plainVelocity()) * accentAmount;
	}

	/// The drive a voice plays with: the knob and its CV, and on all but Cruise the accent, as on Stomp and Punch:
	/// a full accent doubles the gain into the saturation (DRIVE k plays as k + accent (1 + k)).
	static float driveFor(float drive, float accentAmount) {
		if (!Traits::ACCENT_AS_DRIVE) return drive;
		return drive + accentAmount * (1.0f + drive);
	}

	/// The knobs and CVs of channel c into its voice. At 0 V, or unplugged, every value is the knob's. The voice only
	/// works things out again for what changed.
	void voiceSettings(int c) {
		auto& v = voice[c];
		const float octaves = tuneKnob / 12.0f + finitePolyVoltage(VOCT_INPUT, c);
		const float decay = knobPlusCv(decayKnob, finitePolyVoltage(DECAY_CV_INPUT, c), DECAY_MIN, DECAY_MAX);
		v.setTuneDecay(std::exp2(clamp(octaves, -TUNE_LIMIT, TUNE_LIMIT)), std::exp2(decay));
		v.setTone(knobPlusCv(toneKnob, finitePolyVoltage(TONE_CV_INPUT, c), -TONE_MAX, TONE_MAX));
		v.setBlend(knobPlusCv(blendKnob, finitePolyVoltage(BLEND_CV_INPUT, c), 0.0f, 1.0f));
		const float character = AmountQuantity::gain(knobPlusCv(characterKnob, finitePolyVoltage(CHARACTER_CV_INPUT, c), 0.0f, 1.0f));
		const float wash = AmountQuantity::gain(knobPlusCv(washKnob, finitePolyVoltage(WASH_CV_INPUT, c), 0.0f, 1.0f));
		Traits::setAmounts(v, character, wash);
		const float drive = knobPlusCv(driveKnob, finitePolyVoltage(DRIVE_CV_INPUT, c), 0.0f, DRIVE_MAX);
		v.setDrive(driveFor(drive, accent[c]));
	}

	void process(const ProcessArgs& args) override {
		if (!outputs[AUDIO_OUTPUT].isConnected()) return;
		if (args.sampleRate != sampleRate) setSampleRate(args.sampleRate);

		const int channels = std::max(1, inputs[TRIG_INPUT].getChannels());
		outputs[AUDIO_OUTPUT].setChannels(channels);

		if (++divider >= CV_DIVIDER) {
			divider = 0;
			tuneKnob = params[TUNE_PARAM].getValue();
			decayKnob = params[DECAY_PARAM].getValue();
			toneKnob = params[TONE_PARAM].getValue();
			blendKnob = params[BLEND_PARAM].getValue();
			characterKnob = params[CHARACTER_PARAM].getValue();
			washKnob = params[WASH_PARAM].getValue();
			driveKnob = params[DRIVE_PARAM].getValue();
			// Only the voices in use
			for (int c = 0; c < channels; c++) voiceSettings(c);
		}

		bool hitNow = false;
		for (int c = 0; c < channels; c++) {
			if (triggers[c].process(inputs[TRIG_INPUT].getPolyVoltage(c))) {
				catchLeft[c] = CATCH_TIME;
				accent[c] = accentVolts(finitePolyVoltage(ACCENT_INPUT, c));
				voiceSettings(c);   // the hit starts with the CVs as they are now
				voice[c].hit(velocityFor(accent[c]));
				hitNow = true;
			}
			else if (catchLeft[c] > 0.0f) {
				catchLeft[c] -= args.sampleTime;
				const float a = accentVolts(finitePolyVoltage(ACCENT_INPUT, c));
				if (a > accent[c]) {   // the accent came after its trigger
					accent[c] = a;
					if (Traits::ACCENT_AS_VELOCITY) voice[c].raiseVelocity(velocityFor(a));
					if (Traits::ACCENT_AS_DRIVE) voiceSettings(c);
				}
			}
			// A choke cable with one channel chokes every voice (getPolyVoltage)
			if (Traits::HAS_CHOKE && chokes[c].process(inputs[CHOKE_INPUT].getPolyVoltage(c))) voice[c].choke();

			outputs[AUDIO_OUTPUT].setVoltage(voice[c].sounding() ? voice[c].process() : 0.0f, c);
		}

		if (hitNow) lightDecay = 1.0f;
		lightDecay = std::max(0.0f, lightDecay - args.sampleTime / LIGHT_TIME);
		lights[ACT_LIGHT].setBrightness(lightDecay);
	}
};

template <typename Traits>
struct MetalDrumWidget : ModuleWidget {
	using M = MetalDrum<Traits>;

	/// A small knob that shows its CV as an arc, by the Autinn standard
	void arcKnob(M* module, Vec pos, int param, int input, float minValue, float maxValue) {
		auto* knob = createParamCentered<AutinnArcSmallKnob>(pos, module, param);
		knob->setModulation(input, [minValue, maxValue](float cv, float val, float att) {
			return knobPlusCv(val, cv, minValue, maxValue);
		});
		addParam(knob);
	}

	MetalDrumWidget(M* module) {
		using namespace drumPanel;
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, Traits::panel())));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Top: TUNE (its CV is V/OCT) and DECAY, the activity light between them
		addParam(createParamCentered<RoundMediumAutinnKnob>(Vec(BIG_KNOB_X[0], BIG_KNOB_Y), module, M::TUNE_PARAM));
		auto* decayKnob = createParamCentered<AutinnArcMidKnob>(Vec(BIG_KNOB_X[1], BIG_KNOB_Y), module, M::DECAY_PARAM);
		decayKnob->setModulation(M::DECAY_CV_INPUT, [](float cv, float val, float att) {
			return knobPlusCv(val, cv, M::DECAY_MIN, M::DECAY_MAX);
		});
		addParam(decayKnob);
		addChild(createLightCentered<SmallLight<GreenLight>>(Vec(LIGHT_X, BIG_KNOB_Y), module, M::ACT_LIGHT));

		// Row 1: TONE, BLEND, the character knob, DRIVE
		arcKnob(module, Vec(COLUMN_X[0], ROW_Y[0]), M::TONE_PARAM, M::TONE_CV_INPUT, -M::TONE_MAX, M::TONE_MAX);
		arcKnob(module, Vec(COLUMN_X[1], ROW_Y[0]), M::BLEND_PARAM, M::BLEND_CV_INPUT, 0.0f, 1.0f);
		arcKnob(module, Vec(COLUMN_X[2], ROW_Y[0]), M::CHARACTER_PARAM, M::CHARACTER_CV_INPUT, 0.0f, 1.0f);
		arcKnob(module, Vec(COLUMN_X[3], ROW_Y[0]), M::DRIVE_PARAM, M::DRIVE_CV_INPUT, 0.0f, M::DRIVE_MAX);

		// Row 2: TRIG, ACCENT, CHOKE, and the second character knob
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[1]), module, M::TRIG_INPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[1]), module, M::ACCENT_INPUT));
		if (Traits::HAS_CHOKE) addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[2], ROW_Y[1]), module, M::CHOKE_INPUT));
		arcKnob(module, Vec(COLUMN_X[3], ROW_Y[1]), M::WASH_PARAM, M::WASH_CV_INPUT, 0.0f, 1.0f);

		// Row 3: CVs for TONE, BLEND and the two character knobs, under their knobs
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[2]), module, M::TONE_CV_INPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[2]), module, M::BLEND_CV_INPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[2], ROW_Y[2]), module, M::CHARACTER_CV_INPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[3], ROW_Y[2]), module, M::WASH_CV_INPUT));

		// Row 4: V/OCT, DECAY CV, and DRIVE CV under its knob
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[3]), module, M::VOCT_INPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[3]), module, M::DECAY_CV_INPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[3], ROW_Y[3]), module, M::DRIVE_CV_INPUT));

		addOutput(createOutputCentered<OutPortAutinn>(Vec(COLUMN_X[3], OUT_Y), module, M::AUDIO_OUTPUT));
	}
};