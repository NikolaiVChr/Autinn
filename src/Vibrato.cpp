#include "Autinn.hpp"
#include <atomic>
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

// Width constants (see Vibrato::WIDTH2_PARAM). In the file, not in the struct: Rack builds plugins as C++11, where a
// static member can't be worked out with std::log2 (gcc allows it, clang doesn't), and where a constexpr member that
// is passed by reference (as to std::min) also needs a definition outside the struct.
// The Width knob's range as log2 of the width in ms: 0.05 to 20 ms, 5 ms as default. Worked out once, when the
// plugin loads.
static const float WIDTH2_MIN = std::log2(0.05f);
static const float WIDTH2_MAX = std::log2(20.0f);
static const float WIDTH2_DEFAULT = std::log2(5.0f);
// v1 Width: the range of the linear knob it had, in seconds.
static const float WIDTH1_MIN = 0.001f;
static const float WIDTH1_MAX = 0.020f;

struct Vibrato : Module {
	enum ParamIds {
		FREQ_PARAM,
		// Width v1, in seconds (older patches have 1 to 20 ms, from the linear knob this was). No longer on the panel:
		// it is kept so older patches load their width, and it tells which width version a patch uses: above zero is
		// v1, zero is v2 (a new module, or Initialize, or v2 picked in the context menu). See WIDTH2_PARAM.
		WIDTH_PARAM,
		FLANGER_PARAM,
		CV_WIDTH_PARAM,
		CV_FREQ_PARAM,
		CV_FLANGER_PARAM,
		// The Width knob, as log2 of the width in ms (displayed as ms), 0.05 to 20 ms, so it turns evenly through
		// short and long widths. Used by both versions:
		//  - v1 (older patches): the CV adds to the width in seconds, as on the linear knob this was: 5 V spans
		//    1 to 20 ms, and it goes down to 1 ms (see modulatedWidthV1()). The first process() after loading an
		//    older patch puts its WIDTH_PARAM on this knob. After that, process() sets WIDTH_PARAM from this knob when
		//    the knob is moved, so the patch saves as v1 with its width. The audio uses WIDTH_PARAM, so an older patch
		//    sounds exactly as before until the knob is moved (going through log2 and back is not exact in float).
		//  - v2: the CV turns this knob: 5 V turns it all the way, down to 0.05 ms (see modulatedWidthV2()).
		// Added at the end, so the ids of the other params (and so older patches) are unchanged.
		WIDTH2_PARAM,
		NUM_PARAMS
	};
	enum InputIds {
		VIBRATO_INPUT,
		WIDTH_INPUT,
		FREQ_INPUT,
		FLANGER_INPUT,
		NUM_INPUTS
	};
	enum OutputIds {
		VIBRATO_OUTPUT,
		NUM_OUTPUTS
	};
	enum LightIds {
		NUM_LIGHTS
	};

	Vibrato() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(Vibrato::FREQ_PARAM, 1.0f, 20.0f, 5.0f, "Frequency", " Hz", 0.0f, 1.0f);
		// Min was 0.001 and default 0.005: now 0 and 0, so a new module is v2 (see WIDTH_PARAM). Older patches
		// saved 0.001 to 0.020, which load unchanged.
		configParam<Param3Digits>(Vibrato::WIDTH_PARAM, 0.0f, 0.020f, 0.0f, "Width v1 (older patches)", " ms", 0.0f, 1000.0f);
		// Randomize must not switch the version. Initialize does reset it, to v2 like a new module.
		paramQuantities[Vibrato::WIDTH_PARAM]->randomizeEnabled = false;
		// Displayed as 2^value ms. The default is 5 ms, as v1's.
		configParam<Param3Digits>(Vibrato::WIDTH2_PARAM, WIDTH2_MIN, WIDTH2_MAX, WIDTH2_DEFAULT, "Width", " ms", 2.0f, 1.0f);
		configParam<Param4Digits>(Vibrato::FLANGER_PARAM, 0.0f, 1.0f, 0.0f, "Flanger", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(Vibrato::CV_FREQ_PARAM, 0.0f, 0.2f, 0.0f, "Frequency CV", "%", 0.0f, 500.0f);
		configParam<Param4Digits>(Vibrato::CV_WIDTH_PARAM, 0.0f, 0.2f, 0.0f, "Width CV", "%", 0.0f, 500.0f);
		configParam<Param4Digits>(Vibrato::CV_FLANGER_PARAM, 0.0f, 0.2f, 0.0f, "Flanger CV", "%", 0.0f, 500.0f);
		configBypass(VIBRATO_INPUT, VIBRATO_OUTPUT);
		configInput(WIDTH_INPUT, "Width CV");
		configInput(FREQ_INPUT, "Frequency CV");
		configInput(FLANGER_INPUT, "Flanger CV");
		configInput(VIBRATO_INPUT, "Audio");
		configOutput(VIBRATO_OUTPUT, "Audio");
	}

	// 16 Channels, 16384 samples (Power of 2 for fast masking)
	static const int MAX_CHANNELS = 16;
	static const int BUFFER_SIZE = 16384;
	static const int BUFFER_MASK = BUFFER_SIZE - 1;

	float phase[MAX_CHANNELS] = {};
	float buffer[MAX_CHANNELS][BUFFER_SIZE] = {};
	int writeIndex[MAX_CHANNELS] = {};

	float smoothedWidth[MAX_CHANNELS] = {};

	// False until process() has put the WIDTH_PARAM of an older patch on WIDTH2_PARAM (see WIDTH2_PARAM). Set to
	// false again by fromJson(), as loading a preset into this module can bring another older width, and by the
	// context menu when switching to v1. Atomic as the context menu sets it (see setWidthV1()).
	std::atomic<bool> widthConverted = {false};
	// v1: the WIDTH2_PARAM value that WIDTH_PARAM was last set from (or converted to), so process() can tell when
	// the knob was moved. Only used by process().
	float widthKnobSynced = 0.0f;

	/// Whether this module uses width v1 (see WIDTH_PARAM).
	bool isWidthV1() {
		return params[WIDTH_PARAM].getValue() > 0.0f;
	}

	/// Seconds from the Width knob's value (log2 of the width in ms).
	static float widthSeconds(const float knob) {
		return 0.001f * std::exp2(knob);
	}

	/// v1: the width in seconds, from the knob in seconds, the CV and its attenuator. Used by process() and by the
	/// knob's arc, so both always agree.
	static float modulatedWidthV1(const float knobSeconds, const float cv, const float attenuator) {
		// As before: the CV adds in seconds (5 V spans 1 to 20 ms), and it goes down to 1 ms. The knob itself can now
		// go below 1 ms; then the floor follows it down, so the knob still works in an older patch.
		// With the attenuator fully clockwise (0.2) 5 V spans the 1 to 20 ms range, the Autinn standard
		// (manual/plugin.md). WIDTH1_MAX - WIDTH1_MIN is exactly 0.019f in float, the number this used before.
		return clamp(knobSeconds + attenuator * (WIDTH1_MAX - WIDTH1_MIN) * cv, std::min(WIDTH1_MIN, knobSeconds), WIDTH1_MAX);
	}

	/// v2: the width in seconds, from the knob (log2 of the width in ms), the CV and its attenuator. Used by
	/// process() and by the knob's arc, so both always agree.
	static float modulatedWidthV2(const float knob, const float cv, const float attenuator) {
		// The CV turns the knob, as the module's other CVs do: with the attenuator fully clockwise (0.2) 5 V turns it
		// all the way, the Autinn standard (manual/plugin.md). As the knob is log2, each volt multiplies the width
		// by the same factor (about 3.3 at full attenuator), so the flanger's notches and the vibrato's pitch swing
		// move evenly, not crowded at one end.
		return widthSeconds(clamp(knob + attenuator * (WIDTH2_MAX - WIDTH2_MIN) * cv, WIDTH2_MIN, WIDTH2_MAX));
	}

	/// From the context menu: switch to width v1 or v2. Keeps the knob, only the CV changes how it works.
	void setWidthV1(const bool v1) {
		if (v1) {
			// Above zero = v1. process() then converts it back to the knob as for an older patch, which moves the
			// knob by float rounding at most, and syncs from there.
			params[WIDTH_PARAM].setValue(widthSeconds(params[WIDTH2_PARAM].getValue()));
			widthConverted = false;
		}
		else {
			params[WIDTH_PARAM].setValue(0.0f);
		}
	}

	void fromJson(json_t* rootJ) override {
		// If this is an older patch (or preset), process() must put its width on the knob (see WIDTH2_PARAM).
		widthConverted = false;
		Module::fromJson(rootJ);
	}

	void process(const ProcessArgs &args) override;
	//float slew(float value);
	int sign(float x);
};

void Vibrato::process(const ProcessArgs &args) {
	// VCV Rack audio rate is +-5V
	// VCV Rack CV is +-5V or 0V-10V

	// Width v1 or v2 (see WIDTH2_PARAM). Done before the output check, so the knob is right even with no cable.
	const bool widthV1 = isWidthV1();
	if (widthV1) {
		if (!widthConverted) {
			// First run after loading an older patch: put its width on the knob.
			params[WIDTH2_PARAM].setValue(clamp(std::log2(params[WIDTH_PARAM].getValue() * 1000.0f), WIDTH2_MIN, WIDTH2_MAX));
			widthKnobSynced = params[WIDTH2_PARAM].getValue();
			widthConverted = true;
		}
		else if (params[WIDTH2_PARAM].getValue() != widthKnobSynced) {
			// The knob was moved: v1's width follows it, so the patch saves as v1, with the knob's width.
			widthKnobSynced = params[WIDTH2_PARAM].getValue();
			params[WIDTH_PARAM].setValue(widthSeconds(widthKnobSynced));
		}
	}

	if (!outputs[VIBRATO_OUTPUT].isConnected()) {
		return;
	}

	int channels = std::max(1, inputs[VIBRATO_INPUT].getChannels());
	outputs[VIBRATO_OUTPUT].setChannels(channels);

	float freqParam = params[FREQ_PARAM].getValue();
	// The knob: v1 in seconds (WIDTH_PARAM, see WIDTH2_PARAM), v2 as log2 of the width in ms.
	float widthKnob = widthV1 ? params[WIDTH_PARAM].getValue() : params[WIDTH2_PARAM].getValue();
	float flangerParam = params[FLANGER_PARAM].getValue();

	float cvFreqDepth = params[CV_FREQ_PARAM].getValue() * 19.0f;
	float cvWidthAttenuator = params[CV_WIDTH_PARAM].getValue();
	float cvFlangerDepth = params[CV_FLANGER_PARAM].getValue();

	float rate = args.sampleRate;
	if (rate == 0.0f) {
		for (int c = 0; c < channels; c++) {
			outputs[VIBRATO_OUTPUT].setVoltage(0.0f, c);
		}
		return;
	}

	float period = 2.0f*M_PI;

	for (int c = 0; c < channels; c++) {
		// If CV cable is Monophonic, apply it to all Polyphonic voices.
		float freqCV = (inputs[FREQ_INPUT].getChannels() == 1) ? inputs[FREQ_INPUT].getVoltage() : inputs[FREQ_INPUT].getPolyVoltage(c);
		float widthCV = (inputs[WIDTH_INPUT].getChannels() == 1) ? inputs[WIDTH_INPUT].getVoltage() : inputs[WIDTH_INPUT].getPolyVoltage(c);
		float flangerCV = (inputs[FLANGER_INPUT].getChannels() == 1) ? inputs[FLANGER_INPUT].getVoltage() : inputs[FLANGER_INPUT].getPolyVoltage(c);

		float in = inputs[VIBRATO_INPUT].getPolyVoltage(c);

		float freq = clamp(freqParam + cvFreqDepth * freqCV, 1.0f, 20.0f);
		float widthRaw = widthV1 ? modulatedWidthV1(widthKnob, widthCV, cvWidthAttenuator)
		                         : modulatedWidthV2(widthKnob, widthCV, cvWidthAttenuator);// seconds
		float flanger = clamp(flangerParam + cvFlangerDepth * flangerCV, 0.0f, 1.0f);

		// Initialize on first run to avoid starting at 0.0 width
		if (smoothedWidth[c] == 0.0f) smoothedWidth[c] = widthRaw;

		// Calculate smoothing coefficient (Lower Hz = Slower)
		// 5.0f Hz is fast enough to be responsive, but slow enough to kill zipper noise.
		float slew = 5.0f * args.sampleTime;

		// Apply the One-Pole Filter
		smoothedWidth[c] += (widthRaw - smoothedWidth[c]) * slew;

		float width_samples = smoothedWidth[c]*rate; // samples
		float delay_samples = width_samples; // samples

		float deltaPhase = freq * args.sampleTime * period;
		phase[c] += deltaPhase;
		//phase[c] = fmod(phase[c], period);
		if (phase[c] >= period) phase[c] -= period;//faster

		// Ring Buffer Write
		int wIdx = writeIndex[c];
		buffer[c][wIdx] = in;

		float modulationFactor = sin(phase[c]);
		float tapper = 4.0f+delay_samples+width_samples*modulationFactor;//1 changed to 4 to give room for spline.
		//int i = floor(tapper);
		int i = static_cast<int>(tapper);//since tapper is always positive, this is faster
		float portion=tapper-i;


		auto getSample = [&](int delay) -> float {
			return buffer[c][(wIdx - delay + BUFFER_SIZE) & BUFFER_MASK];
		};

		float line    = getSample(i);
		float line_m1 = getSample(i - 1);
		float line_m2 = getSample(i - 2);
		float line_m3 = getSample(i - 3);



		//Spline
		float p  = portion;
		float p1 = portion + 1.0f;
		float p2 = 2.0f - portion;
		float p11 = 1.0f - portion; // (1 - portion)

		// Pre-calculate cubes
		float p_3   = p * p * p;
		float p1_3  = p1 * p1 * p1;
		float p2_3  = p2 * p2 * p2;
		float p11_3 = p11 * p11 * p11;

		// B-Spline Interpolation (3rd Order)
		float out = (line * p_3
				   + line_m1 * (p1_3 - 4.0f * p_3)
				   + line_m2 * (p2_3 - 4.0f * p11_3)
				   + line_m3 * p11_3) / 6.0f;

		outputs[VIBRATO_OUTPUT].setVoltage(out+in*flanger, c);
		writeIndex[c] = (wIdx + 1) & BUFFER_MASK;
	}
}

int Vibrato::sign (float x) {
	if (x > 0.0f) return 1;
	if (x < 0.0f) return -1;
	return 0;
}

struct VibratoWidget : ModuleWidget {
	VibratoWidget(Vibrato *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/VibratoModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		//addParam(createParam<RoundMediumAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 75), module, Vibrato::FREQ_PARAM));
		auto frqKnob = createParam<AutinnArcMidKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 75), module, Vibrato::FREQ_PARAM);
		frqKnob->setModulation(Vibrato::FREQ_INPUT, [](float cv, float val, float att) {
					return clamp(val + cv*att*19.0f, 1.0f, 20.0f);
				}, Vibrato::CV_FREQ_PARAM);
		addParam(frqKnob);
		//addParam(createParam<RoundMediumAutinnKnob>(Vec(6 * RACK_GRID_WIDTH*0.75-HALF_KNOB_MED, 75), module, Vibrato::WIDTH_PARAM));
		// The knob is WIDTH2_PARAM in both width versions (see Vibrato::WIDTH2_PARAM). Its arc shows the width the
		// module uses, on the knob's scale.
		auto widthKnob = createParam<AutinnArcMidKnob>(Vec(6 * RACK_GRID_WIDTH*0.75-HALF_KNOB_MED, 75), module, Vibrato::WIDTH2_PARAM);
		widthKnob->setModulation(Vibrato::WIDTH_INPUT, [module](float cv, float val, float att) {
					if (module && module->isWidthV1()) {
						const float width = Vibrato::modulatedWidthV1(Vibrato::widthSeconds(val), cv, att);
						return clamp(std::log2(width * 1000.0f), WIDTH2_MIN, WIDTH2_MAX);
					}
					return clamp(std::log2(Vibrato::modulatedWidthV2(val, cv, att) * 1000.0f), WIDTH2_MIN, WIDTH2_MAX);
				}, Vibrato::CV_WIDTH_PARAM);
		addParam(widthKnob);
		//addParam(createParam<RoundMediumAutinnKnob>(Vec(9 * RACK_GRID_WIDTH*0.8333-HALF_KNOB_MED, 75), module, Vibrato::FLANGER_PARAM));
		auto qKnob = createParam<AutinnArcMidKnob>(Vec(9 * RACK_GRID_WIDTH*0.8333-HALF_KNOB_MED, 75), module, Vibrato::FLANGER_PARAM);
		qKnob->setModulation(Vibrato::FLANGER_INPUT, [](float cv, float val, float att) {
					return clamp(val + cv*att, 0.0f, 1.0f);
				}, Vibrato::CV_FLANGER_PARAM);
		addParam(qKnob);

		addInput(createInput<InPortAutinn>(Vec(6 * RACK_GRID_WIDTH*0.25-HALF_PORT, 140), module, Vibrato::FREQ_INPUT));
		addParam(createParam<RoundSmallAutinnKnob>(Vec(6 * RACK_GRID_WIDTH*0.25-HALF_KNOB_SMALL, 175), module, Vibrato::CV_FREQ_PARAM));

		addInput(createInput<InPortAutinn>(Vec(6 * RACK_GRID_WIDTH*0.75-HALF_PORT, 140), module, Vibrato::WIDTH_INPUT));
		addParam(createParam<RoundSmallAutinnKnob>(Vec(6 * RACK_GRID_WIDTH*0.75-HALF_KNOB_SMALL, 175), module, Vibrato::CV_WIDTH_PARAM));

		addInput(createInput<InPortAutinn>(Vec(9 * RACK_GRID_WIDTH*0.8333-HALF_PORT, 140), module, Vibrato::FLANGER_INPUT));
		addParam(createParam<RoundSmallAutinnKnob>(Vec(9 * RACK_GRID_WIDTH*0.8333-HALF_KNOB_SMALL, 175), module, Vibrato::CV_FLANGER_PARAM));

		addInput(createInput<InPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Vibrato::VIBRATO_INPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(7.5 * RACK_GRID_WIDTH-HALF_PORT, 300), module, Vibrato::VIBRATO_OUTPUT));
	}

	void appendContextMenu(Menu* menu) override {
		Vibrato* a = dynamic_cast<Vibrato*>(module);
		assert(a);

		menu->addChild(new MenuLabel());
		// The version is kept in WIDTH_PARAM (see Vibrato::WIDTH_PARAM), so this goes through setWidthV1().
		menu->addChild(createIndexSubmenuItem("Width CV", {"v1: down to 1 ms (older patches)", "v2: down to 0.05 ms"},
			[=]() { return size_t(a->isWidthV1() ? 0 : 1); },
			[=](size_t version) { a->setWidthV1(version == 0); }));
	}
};

Model *modelVibrato = createModel<Vibrato, VibratoWidget>("Vibrato");