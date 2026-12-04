#include "Autinn.hpp"
#include "FaunaModule.hpp"

/*
    Autinn VCV Rack Plugin
    Copyright (C) 2026  Nikolai V. Chr.

    Polyphonic + SIMD integration:
    Copyright (C) 2026 Vospi

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.
*/

struct AutoLevelMenuItem : MenuItem {
	Fauna *module;

	AutoLevelMenuItem(Fauna *module, const char *label) : module(module) {
		this->text = label;
	}

	void onAction(const event::Action &e) override {
		module->autoLevel = !module->autoLevel;
	}

	void step() override {
		rightText = module->autoLevel ? "вњ”" : "";
	}
};

struct ChannelModeMenuItem : MenuItem {
	Fauna *module;
	int mode;

	ChannelModeMenuItem(Fauna *module, const char *label, int mode) : module(module), mode(mode) {
		this->text = label;
	}

	void onAction(const event::Action &e) override {
		module->channelMode = mode;
	}

	void step() override {
		rightText = module->channelMode == mode ? "вњ”" : "";
	}
};

struct FaunaWidget : ModuleWidget {
	FaunaWidget(Fauna *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/FaunaModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		auto cutKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT - 275 - HALF_KNOB_MED), module, Fauna::CUTOFF_PARAM);
		cutKnob->setModulation(Fauna::CUTOFF_INPUT, [](float cv, float val, float att) {
			const float totalOctaves = std::log2f(faunapoly::FREQ_MAX / faunapoly::FREQ_MIN);
			float cvNormalized = (cv * att) / totalOctaves;
			return clamp(val + cvNormalized, 0.0f, 1.0f);
		}, Fauna::CUTOFF_INFL_PARAM);
		addParam(cutKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT - 275 - HALF_KNOB_SMALL), module, Fauna::CUTOFF_INFL_PARAM));

		auto qKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT - 205 - HALF_KNOB_MED), module, Fauna::RESONANCE_PARAM);
		qKnob->setModulation(Fauna::RESONANCE_INPUT, [](float cv, float val, float att) {
			return clamp(val + cv * att, 0.0f, faunapoly::RESONANCE_MAX);
		}, Fauna::RESONANCE_INFL_PARAM);
		addParam(qKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT - 205 - HALF_KNOB_SMALL), module, Fauna::RESONANCE_INFL_PARAM));

		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT - 135 - HALF_KNOB_SMALL), module, Fauna::DRIVE_INFL_PARAM));
		auto drvKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT - 135 - HALF_KNOB_MED), module, Fauna::DRIVE_PARAM);
		drvKnob->setModulation(Fauna::DRIVE_INPUT, [](float cv, float val, float att) {
			return clamp(val + cv * att, 0.0f, faunapoly::DRIVE_MAX);
		}, Fauna::DRIVE_INFL_PARAM);
		addParam(drvKnob);

		addInput(createInput<InPortAutinn>(Vec(10, RACK_GRID_HEIGHT - 275 - HALF_PORT), module, Fauna::CUTOFF_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10, RACK_GRID_HEIGHT - 205 - HALF_PORT), module, Fauna::RESONANCE_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10, RACK_GRID_HEIGHT - 135 - HALF_PORT), module, Fauna::DRIVE_INPUT));

		addInput(createInput<InPortAutinn>(Vec(9 * RACK_GRID_WIDTH * 0.15 - HALF_PORT, 300), module, Fauna::FAUNA_INPUT));
		addInput(createInput<InPortAutinn>(Vec(9 * RACK_GRID_WIDTH * 0.35 - HALF_PORT, 300), module, Fauna::FAUNA_INPUT2));
		addOutput(createOutput<OutPortAutinn>(Vec(9 * RACK_GRID_WIDTH * 0.60 - HALF_PORT, 300), module, Fauna::FAUNA_OUTPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(9 * RACK_GRID_WIDTH * 0.85 - HALF_PORT, 300), module, Fauna::FAUNA_OUTPUT2));
	}

	void appendContextMenu(Menu *menu) override {
		auto *a = dynamic_cast<Fauna *>(module);
		assert(a);

		menu->addChild(new MenuLabel());
		menu->addChild(new AutoLevelMenuItem(a, "Auto level"));
		menu->addChild(new MenuLabel());

		auto *label = new MenuLabel();
		label->text = "Output channels from";
		menu->addChild(label);
		menu->addChild(new ChannelModeMenuItem(a, "Max input voices", florapoly::CHANNEL_MODE_AUDIO));
		menu->addChild(new ChannelModeMenuItem(a, "Max CV voices", florapoly::CHANNEL_MODE_CV));
	}
};

Model *modelFauna = createModel<Fauna, FaunaWidget>("Fauna");

