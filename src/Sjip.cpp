#include "Autinn.hpp"
#include <cmath>

/*

    Autinn VCV Rack Plugin
    Copyright (C) 2021  Nikolai V. Chr.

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

struct Sjip : Module {
	enum ParamIds {
		PITCH_PARAM,
		NUM_PARAMS
	};
	enum InputIds {
		PITCH_INPUT,
		NUM_INPUTS
	};
	enum OutputIds {
		OSC_OUTPUT,
		NUM_OUTPUTS
	};
	enum LightIds {
		BLINK_LIGHT,
		NUM_LIGHTS
	};

	simd::float_4 phase[4] = {};
	simd::float_4 freq[4] = {};
	simd::float_4 freqPitch[4];   // the pitch freq was worked out for: std::exp2f is only called when it moves
	// How much is left of harmonics 3, 5 .. 15 (fade()), worked out with freq, and when the sample rate changes
	simd::float_4 fades[4][7];
	float fadeRate = 0.0f;   // the sample rate they were worked out for
	float blinkTime = 0.0f;

	Sjip() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(Sjip::PITCH_PARAM,  -4.0f, 4.0f, 0.0f, "Frequency"," Hz", 2.0f, dsp::FREQ_C4);
		configInput(PITCH_INPUT, "1V/Oct CV");
		configOutput(OSC_OUTPUT, "Audio");
		for (int k = 0; k < 4; k++) freqPitch[k] = -100.0f;   // no pitch: freq is worked out on the first sample
	}

	void process(const ProcessArgs &args) override;
};

void Sjip::process(const ProcessArgs &args) {
	// VCV Rack audio rate is +-5V
	// VCV Rack CV is +-5V or 0V-10V

	if (!outputs[OSC_OUTPUT].isConnected()) {
		return;
	}

	const float deltaTime = args.sampleTime;
	const int channels = std::max(1, inputs[PITCH_INPUT].getChannels());
	outputs[OSC_OUTPUT].setChannels(channels);

	const float period = 2.0f*M_PI;
	// when sweeping pitch, turning of a harmonics due to nyquist, can create zipper noise
	// So we fade out the harmonics over 2000Hz
	const float fadeBand = 2000.0f;
	const float invFade = 1.0f / fadeBand;
	const float nyquist = args.sampleRate*0.5f;
	// How much of a harmonic at mul x freq is left
	auto fade = [&](const simd::float_4& f, float mul) {
		const simd::float_4 hFreq = f * mul;
		return simd::ifelse(hFreq >= nyquist, 0.0f, simd::ifelse(hFreq > (nyquist - fadeBand), (nyquist - hFreq) * invFade, 1.0f));
	};
	const bool rateMoved = args.sampleRate != fadeRate;
	fadeRate = args.sampleRate;

	for (int c = 0; c < channels; c += 4) {
		const int k = c / 4;
		simd::float_4 pitch = params[PITCH_PARAM].getValue() + inputs[PITCH_INPUT].getPolyVoltageSimd<simd::float_4>(c);
		pitch = simd::clamp(pitch, -4.0f, 6.0f);
		// The frequency as with one voice: std::exp2f per voice (simd::exp2 is an approximation). Only when the pitch
		// moved; held notes cost nothing here.
		const bool pitchMoved = simd::movemask(pitch != freqPitch[k]);
		if (pitchMoved) {
			for (int i = 0; i < 4; i++) freq[k][i] = dsp::FREQ_C4 * std::exp2f(pitch[i]);
			freqPitch[k] = pitch;
		}
		if (pitchMoved || rateMoved) {
			if (simd::movemask(freq[k] * 15.0f > (nyquist - fadeBand))) {
				for (int n = 0; n < 7; n++) fades[k][n] = fade(freq[k], 3.0f + 2.0f * n);
			} else {
				for (int n = 0; n < 7; n++) fades[k][n] = 1.0f;   // the 15th is below the band, so are all
			}
		}

		phase[k] += freq[k] * deltaTime * period;
		if (simd::movemask(phase[k] >= period)) {
			for (int i = 0; i < 4; i++) phase[k][i] = std::fmod(phase[k][i], period);
		}

		const simd::float_4 b = fades[k][0], cc = fades[k][1], d = fades[k][2], e = fades[k][3], f = fades[k][4], g = fades[k][5], h = fades[k][6];

		// BesselJ[1, Pi/2] Sin[x] - (BesselJ[1, (3 Pi)/2] Sin[3 x])/ 3 + (BesselJ[1, (5 Pi)/2] Sin[5 x])/ 5 - (BesselJ[1, (7 Pi)/2] Sin[7 x])/ 7 + (BesselJ[1, (9 Pi)/2] Sin[9 x])/9
		// 0.566824088906  -0.281657908751/3  0.211263431004/5  -0.176096934095/7  0.154115070794/9  -0.138723869537/11  0.127177675472/13  -0.118103773801/15
		//
		// One sine, the harmonics from it: sin((n + 2)x) = 2 cos(2x) sin(nx) - sin((n - 2)x), with 2 cos(2x) = 2 - 4 sin²x.
		const simd::float_4 s1 = simd::sin(phase[k]);
		const simd::float_4 twoCos2x = 2.0f - 4.0f * s1 * s1;
		const simd::float_4 s3 = twoCos2x * s1 + s1;   // sin(-x) = -sin(x)
		const simd::float_4 s5 = twoCos2x * s3 - s1;
		const simd::float_4 s7 = twoCos2x * s5 - s3;
		const simd::float_4 s9 = twoCos2x * s7 - s5;
		const simd::float_4 s11 = twoCos2x * s9 - s7;
		const simd::float_4 s13 = twoCos2x * s11 - s9;
		const simd::float_4 s15 = twoCos2x * s13 - s11;
		const simd::float_4 y = 0.566824088906f*s1 + b*0.281657908751f*s3/3.0f + cc*0.211263431004f*s5/5.0f + d*0.176096934095f*s7/7.0f
				+ e*0.154115070794f*s9/9.0f + f*0.138723869537f*s11/11.0f + g*0.127177675472f*s13/13.0f + h*0.118103773801f*s15/15.0f;

		outputs[OSC_OUTPUT].setVoltageSimd(y*10.0f, c);//10V PP
	}

	// The light blinks with the first voice
	blinkTime += deltaTime;
	float blinkPeriod = 1.0f/(freq[0][0]*0.01f);
	blinkTime = std::fmod(blinkTime, blinkPeriod);
	lights[BLINK_LIGHT].value = (blinkTime < blinkPeriod*0.5f) ? 1.0 : 0.0;
}

struct SjipWidget : ModuleWidget {
	SjipWidget(Sjip *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/SjipModule.svg")));
		//box.size = Vec(5 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		addParam(createParam<RoundMediumAutinnKnob>(Vec(5 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 150), module, Sjip::PITCH_PARAM));

		addInput(createInput<InPortAutinn>(Vec(5 * RACK_GRID_WIDTH*0.5-HALF_PORT, 200), module, Sjip::PITCH_INPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(5 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Sjip::OSC_OUTPUT));

		addChild(createLight<MediumLight<GreenLight>>(Vec(5 * RACK_GRID_WIDTH*0.5-9.378*0.5, 75), module, Sjip::BLINK_LIGHT));
	}
};

Model *modelSjip = createModel<Sjip, SjipWidget>("Sjip");