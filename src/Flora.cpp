#include "Autinn.hpp"
#include "FloraModule.hpp"

/*
    Autinn VCV Rack Plugin
    Copyright (C) 2021  Nikolai V. Chr.

    Polyphonic + SIMD integration:
    Copyright (C) 2026 Vospi

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.
*/

struct AutoLevelMenuItem : MenuItem {
	Flora *module;

	AutoLevelMenuItem(Flora *module, const char *label) : module(module) {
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
	Flora *module;
	int mode;

	ChannelModeMenuItem(Flora *module, const char *label, int mode) : module(module), mode(mode) {
		this->text = label;
	}

	void onAction(const event::Action &e) override {
		module->channelMode = mode;
	}

	void step() override {
		rightText = module->channelMode == mode ? "вњ”" : "";
	}
};

struct FloraWidget : ModuleWidget {
	FloraWidget(Flora *module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/RetriModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		auto cutKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT - 275 - HALF_KNOB_MED), module, Flora::CUTOFF_PARAM);
		cutKnob->setModulation(Flora::CUTOFF_INPUT, [](float cv, float val, float att) {
			const float totalOctaves = std::log2f(florapoly::FREQ_MAX / florapoly::FREQ_MIN);
			float cvNormalized = (cv * att) / totalOctaves;
			return clamp(val + cvNormalized, 0.0f, 1.0f);
		}, Flora::CUTOFF_INFL_PARAM);
		addParam(cutKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT - 275 - HALF_KNOB_SMALL), module, Flora::CUTOFF_INFL_PARAM));

		auto qKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT - 205 - HALF_KNOB_MED), module, Flora::RESONANCE_PARAM);
		qKnob->setModulation(Flora::RESONANCE_INPUT, [](float cv, float val, float att) {
			return clamp(val + cv * att, 0.0f, florapoly::RESONANCE_MAX);
		}, Flora::RESONANCE_INFL_PARAM);
		addParam(qKnob);
		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT - 205 - HALF_KNOB_SMALL), module, Flora::RESONANCE_INFL_PARAM));

		addParam(createParam<RoundSmallAutinnKnob>(Vec(40, RACK_GRID_HEIGHT - 135 - HALF_KNOB_SMALL), module, Flora::DRIVE_INFL_PARAM));
		auto drvKnob = createParam<AutinnArcMidKnob>(Vec(75, RACK_GRID_HEIGHT - 135 - HALF_KNOB_MED), module, Flora::DRIVE_PARAM);
		drvKnob->setModulation(Flora::DRIVE_INPUT, [](float cv, float val, float att) {
			return clamp(val + cv * att, 0.0f, florapoly::DRIVE_MAX);
		}, Flora::DRIVE_INFL_PARAM);
		addParam(drvKnob);

		addInput(createInput<InPortAutinn>(Vec(10.f, RACK_GRID_HEIGHT - 275.f - HALF_PORT), module, Flora::CUTOFF_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10.f, RACK_GRID_HEIGHT - 205.f - HALF_PORT), module, Flora::RESONANCE_INPUT));
		addInput(createInput<InPortAutinn>(Vec(10.f, RACK_GRID_HEIGHT - 135.f - HALF_PORT), module, Flora::DRIVE_INPUT));

		addInput(createInput<InPortAutinn>(Vec(9.f * RACK_GRID_WIDTH * 0.15f - HALF_PORT, 300.f), module, Flora::FLORA_INPUT));
		addInput(createInput<InPortAutinn>(Vec(9.f * RACK_GRID_WIDTH * 0.35f - HALF_PORT, 300.f), module, Flora::FLORA_INPUT2));
		addOutput(createOutput<OutPortAutinn>(Vec(9.f * RACK_GRID_WIDTH * 0.60f - HALF_PORT, 300.f), module, Flora::FLORA_OUTPUT));
		addOutput(createOutput<OutPortAutinn>(Vec(9.f * RACK_GRID_WIDTH * 0.85f - HALF_PORT, 300.f), module, Flora::FLORA_OUTPUT2));
	}

	void appendContextMenu(Menu *menu) override {
		auto *a = dynamic_cast<Flora *>(module);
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

Model *modelFlora = createModel<Flora, FloraWidget>("Retri");

