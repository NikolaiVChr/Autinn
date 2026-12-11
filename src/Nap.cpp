#include "Autinn.hpp"
#include "Autinn-resampler.hpp"
#include <cmath>

/*

    Autinn VCV Rack Plugin
    Copyright (C) 2021  Alex Jilkin, Nikolai V. Chr.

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

// Converted to real-time C++ for VCV Rack from
// algorithm by Alex Jilkin, who wrote a non-real-time python distortion program.

static constexpr int oversample2 = 2;
static constexpr int oversample4 = 4;

#define SNORING_MAX 25.0f
#define SNORING_MIN 0.0f
#define DREAMING_MIN 0.5f
#define DREAMING_MAX 2.0f

struct Nap : Module {
	enum ParamIds {
		SNORING_PARAM,
		DREAMING_PARAM,
		NUM_PARAMS
	};
	enum InputIds {
		NAP_INPUT,
		NUM_INPUTS
	};
	enum OutputIds {
		NAP_OUTPUT,
		NUM_OUTPUTS
	};
	enum LightIds {
		LOW_LIGHT,
		MID_LIGHT,
		HIGH_LIGHT,
		NUM_LIGHTS
	};

	Nap() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam<Param3Digits>(SNORING_PARAM, 0.0f, 1.0f, 0.0f, "Snore amount", " ", 0.0f, SNORING_MAX);
		configParam<Param3Digits>(DREAMING_PARAM, DREAMING_MIN, DREAMING_MAX, 1.00f, "Dream amount", " ", 0.0f, 1.0f);
		configBypass(NAP_INPUT, NAP_OUTPUT);
		configInput(NAP_INPUT, "Audio");
		configOutput(NAP_OUTPUT, "Audio");

		configLight(HIGH_LIGHT, "Heavy snoring.. ");
		configLight(MID_LIGHT, "REM sleep.. ");
		configLight(LOW_LIGHT, "Trying to fall asleep.. ");

		for (int c = 0; c < 16; c++) {
			upsampler2[c] = FastUpsampler<oversample2, resamplerQuality>(resamplerCutoff);
			decimator2[c] = FastDecimator<oversample2, resamplerQuality>(resamplerCutoff);
			upsampler4[c] = FastUpsampler<oversample4, resamplerQuality>(resamplerCutoff);
			decimator4[c] = FastDecimator<oversample4, resamplerQuality>(resamplerCutoff);
		}
	}

	float out_prev[16] = {0.1f};

	static constexpr int OVERSAMPLE_DEFAULT = 2;// new modules, Initialize, and invalid saved values
	int current_oversample = OVERSAMPLE_DEFAULT;// set by the menu (UI thread)
	int oversampleUsed = OVERSAMPLE_DEFAULT;// what process() last ran with, see process()

	// Taps per phase and cutoff of all the resamplers (same for 2x and 4x).
	// Was 10 taps. Nap's aliasing is made inside the oversampled signal itself, so more taps do not lower it
	// (only 4x does). What the taps fix is the treble: up+down lost 2.1 dB at 15 kHz and 5.2 dB at 18 kHz at
	// 48 kHz with 10 taps, 0.4 and 2.7 dB with 16. 24 taps at cutoff 0.95 would be flat to 18 kHz, but 16 at
	// 0.9 was chosen for less latency: this costs 6 samples more (about 0.13 ms at 48 kHz), 24 would have
	// cost 14. Keep 0.9 with 16 taps: 0.95 needs at least 24 taps, with 16 it lets more fold-back through.
	static constexpr int resamplerQuality = 16;
	static constexpr float resamplerCutoff = 0.9f;
	FastUpsampler<oversample2, resamplerQuality> upsampler2[16];
	FastDecimator<oversample2, resamplerQuality> decimator2[16];
	FastUpsampler<oversample4, resamplerQuality> upsampler4[16];
	FastDecimator<oversample4, resamplerQuality> decimator4[16];

	json_t *dataToJson() override {
		json_t *root = json_object();
		json_object_set_new(root, "oversample", json_integer(current_oversample));
		return root;
	}

	void dataFromJson(json_t *rootJ) override {
		json_t *ext3 = json_object_get(rootJ, "oversample");
		if (ext3) {
			current_oversample = json_integer_value(ext3);
			if (current_oversample != 2 and current_oversample != 4) {
				current_oversample = OVERSAMPLE_DEFAULT;// was 4, unlike new modules and Initialize
			}
		}
	}

	void onReset(const ResetEvent& e) override {
		current_oversample = OVERSAMPLE_DEFAULT;
		Module::onReset(e);
	}

	float fwdEuler(float out_prev, float in, int oversample);
	float distort(float out_prev, float in);
	void process(const ProcessArgs &args) override;
};

void Nap::process(const ProcessArgs &args) {
	// VCV Rack audio rate is +-5V
	// VCV Rack CV is +-5V or 0V-10V

	if (!outputs[NAP_OUTPUT].isConnected()) {
		return;
	}

	// The menu changes current_oversample from the UI thread. Read it once, so all of this sample uses one
	// factor. When it changes, start the resamplers from silence, instead of from whatever they held when
	// that factor was last used.
	const int oversample = current_oversample;
	if (oversample != oversampleUsed) {
		for (int c = 0; c < 16; c++) {
			upsampler2[c].reset();
			decimator2[c].reset();
			upsampler4[c].reset();
			decimator4[c].reset();
		}
		oversampleUsed = oversample;
	}

	int channels = std::max(1, inputs[NAP_INPUT].getChannels());
	outputs[NAP_OUTPUT].setChannels(channels);

	for (int c = 0; c < channels; c++) {
		float pre = inputs[NAP_INPUT].getPolyVoltage(c) * (1.0f + params[SNORING_PARAM].getValue() * SNORING_MAX);

		float inInter [4];
		float outBuf  [4];

		if (oversample == oversample2) {
			upsampler2[c].process(pre, inInter);
		} else if (oversample == oversample4) {
			upsampler4[c].process(pre, inInter);
		}

		for (int i = 0; i < oversample; i++) {

			// Distortion

			float out = this->fwdEuler(out_prev[c], inInter[i], oversample);

			if (!std::isfinite(out)) {
				out = 0.0f;
				out_prev[c] = 0.0f; // Reset state
			} else {
				out_prev[c] = out;
			}
			float x = out / 10.0f; // Slightly more gain into the clipper
			if (x > 1.0f) x = 1.0f;
			else if (x < -1.0f) x = -1.0f;
			outBuf[i] = x;
		}
		float final;
		if (oversample == oversample2) {
			final = decimator2[c].process(outBuf);
		} else {
			final = decimator4[c].process(outBuf);
		}

		outputs[NAP_OUTPUT].setVoltage(final*5.0f, c);

		if (c == 0) {
			float pre_abs = fabsf(pre);
			lights[HIGH_LIGHT].value = fmax(0,(pre_abs-18.0f)*4.0f);
			lights[MID_LIGHT].value = fmax(0,(pre_abs-4.5f)*2.0f);
			lights[LOW_LIGHT].value = fmax(0,rescale(pre_abs, 0.0f, 4.5f, 1.0f, 0.0f));
		}
	}
}

float Nap::fwdEuler(float out_prv, float in, int oversample) {
	float step = this->distort(out_prv, in) * params[DREAMING_PARAM].getValue();
	return out_prv + (step / (float)oversample);
}

float Nap::distort(float out_prv, float in) {
    return (in - out_prv) / 22.0f - 0.504f * sinh_fast_low(out_prv / 45.3f);
}

struct NapWidget : ModuleWidget {
	NapWidget(Nap *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/NapModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		addParam(createParam<RoundMediumAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 130), module, Nap::SNORING_PARAM));
		addParam(createParam<RoundMediumAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 185), module, Nap::DREAMING_PARAM));

		addInput(createInput<InPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 245), module, Nap::NAP_INPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Nap::NAP_OUTPUT));

		addChild(createLight<MediumLight<RedLight>>(Vec(3 * RACK_GRID_WIDTH*0.5-9.378*0.5, 65), module, Nap::HIGH_LIGHT));
		addChild(createLight<MediumLight<GreenLight>>(Vec(3 * RACK_GRID_WIDTH*0.5-9.378*0.5, 75), module, Nap::MID_LIGHT));
		addChild(createLight<MediumLight<BlueLight>>(Vec(3 * RACK_GRID_WIDTH*0.5-9.378*0.5, 85), module, Nap::LOW_LIGHT));
	}

	void appendContextMenu(Menu* menu) override {
		Nap* a = dynamic_cast<Nap*>(module);
		assert(a);
		
		menu->addChild(new MenuLabel());
		// process() resets the resamplers when it sees the change (see Nap::oversampleUsed).
		for (int os : {2, 4}) {
			menu->addChild(createCheckMenuItem(string::f("Oversample x%d", os), "",
				[=]() { return a->current_oversample == os; },
				[=]() { a->current_oversample = os; }));
		}
	}
};

Model *modelNap = createModel<Nap, NapWidget>("Distortion");