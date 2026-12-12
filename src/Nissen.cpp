#include "Autinn.hpp"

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


#ifndef METAMODULE

#include "Autinn-figure.hpp"
#include <map>

namespace fig = autinn_figure;

struct Nissen : Module {
	enum ParamIds { NUM_PARAMS };
	enum InputIds { NUM_INPUTS };
	enum OutputIds { NUM_OUTPUTS };
	enum LightIds { NUM_LIGHTS };

	// Key of the character (fig::Character::key()), saved in patches. Set from the context menu, read by the UI.
	std::string character = "stickman";

	Nissen() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
	}

	void onReset(const ResetEvent& e) override {
		Module::onReset(e);
		character = "stickman";
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "character", json_string(character.c_str()));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* characterJ = json_object_get(rootJ, "character");
		const char* key = json_string_value(characterJ);   // null if missing or not text
		if (key) character = key;                           // an unknown key draws the first character
	}
};

/// fig::Pen drawing with NanoVG.
struct NvgPen : fig::Pen {
	NVGcontext* vg;
	explicit NvgPen(NVGcontext* vg_) : vg(vg_) { nvgLineCap(vg, NVG_ROUND); nvgLineJoin(vg, NVG_ROUND); }
	void beginPath() override { nvgBeginPath(vg); }
	void moveTo(fig::V2 p) override { nvgMoveTo(vg, p.x, p.y); }
	void lineTo(fig::V2 p) override { nvgLineTo(vg, p.x, p.y); }
	void quadTo(fig::V2 c, fig::V2 p) override { nvgQuadTo(vg, c.x, c.y, p.x, p.y); }
	void circle(fig::V2 c, float r) override { nvgCircle(vg, c.x, c.y, r); }
	void strokeColor(float r, float g, float b, float a) override { nvgStrokeColor(vg, nvgRGBAf(r, g, b, a)); }
	void strokeWidth(float w) override { nvgStrokeWidth(vg, w); }
	void stroke() override { nvgStroke(vg); }
	void fillColor(float r, float g, float b, float a) override { nvgFillColor(vg, nvgRGBAf(r, g, b, a)); }
	void fill() override { nvgFill(vg); }
};

/// The figure, living in the rack below the modules.
struct NissenOverlay : widget::Widget {
	Nissen* module = nullptr;
	ModuleWidget* home = nullptr;   // the Nissen's own panel: he starts near it
	fig::Figure figure;
	fig::World world;
	std::vector<Module*> mods;      // parallel to world.modules
	bool started = false;
	// What he hears, per module id: last frame's output voltages and a smoothed level 0..1
	struct Ear { std::vector<float> last; float level = 0.0f; };
	std::map<int64_t, Ear> ears;

	/// How busy module i's outputs are, 0..1: how much they changed since the last frame, smoothed.
	float activity(int i) {
		if (i < 0 || i >= (int) mods.size() || !mods[(size_t) i]) return 0.0f;
		Module* m = mods[(size_t) i];
		Ear& ear = ears[m->id];
		std::vector<float> now;
		for (Output& out : m->outputs) {
			if (!out.isConnected()) continue;
			const int n = std::max(1, out.getChannels());
			for (int c = 0; c < n; c++) now.push_back(out.getVoltage(c));
		}
		float change = 0.0f;
		if (now.size() == ear.last.size()) for (size_t k = 0; k < now.size(); k++) change = std::max(change, std::fabs(now[k] - ear.last[k]));
		ear.last = now;
		const float target = clamp(change / 2.0f, 0.0f, 1.0f);   // 2 V of change between frames counts as fully busy
		ear.level += (target - ear.level) * ((target > ear.level) ? 0.5f : 0.05f);
		return ear.level;
	}

	void step() override {
		Widget::step();
		if (!module || !APP->scene || !APP->scene->rack) return;
		world.modules.clear();
		mods.clear();
		for (ModuleWidget* mw : APP->scene->rack->getModules()) {
			world.modules.push_back(fig::Rect(mw->box.pos.x, mw->box.pos.y, mw->box.size.x, mw->box.size.y));
			mods.push_back(mw->module);
		}
		world.build();
		if (!started) {
			// Start just to the right of his own panel; the first pop up finds a free place near there
			figure.root = fig::V2(home->box.pos.x + home->box.size.x + 7.5f, home->box.pos.y + home->box.size.y);
			figure.rnd.seed((uint32_t) (module->id * 2654435761u) ^ 0x5bd1e995u);
			started = true;
		}
		const float dt = (float) APP->window->getLastFrameDuration();
		figure.update(world, dt, [this](int i) { return activity(i); });
		if (figure.visible) {
			float x0, y0, x1, y1;
			figure.rig.bounds(x0, y0, x1, y1);
			box = math::Rect(math::Vec(x0 - 2.0f, y0 - 2.0f), math::Vec(x1 - x0 + 4.0f, y1 - y0 + 4.0f));
		}
		else {
			box.size = math::Vec(0.0f, 0.0f);
		}
	}

	void draw(const DrawArgs& args) override {
		if (!module || !figure.visible) return;
		nvgSave(args.vg);
		nvgTranslate(args.vg, -box.pos.x, -box.pos.y);   // the figure works in rack coordinates
		NvgPen pen(args.vg);
		fig::characterByKey(module->character.c_str())->draw(pen, figure.rig);
		nvgRestore(args.vg);
	}
};

struct NissenWidget : ModuleWidget {
	NissenOverlay* overlay = nullptr;

	NissenWidget(Nissen* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/NissenModule.svg")));

		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Not in the module browser's preview (no module there)
		if (module && APP->scene && APP->scene->rack) {
			overlay = new NissenOverlay;
			overlay->module = module;
			overlay->home = this;
			APP->scene->rack->addChildBelow(overlay, APP->scene->rack->getModuleContainer());
		}
	}

	~NissenWidget() {
		if (overlay) {
			if (overlay->parent) overlay->parent->removeChild(overlay);
			delete overlay;
		}
	}

	void appendContextMenu(Menu* menu) override {
		Nissen* a = dynamic_cast<Nissen*>(module);
		assert(a);
		std::vector<std::string> labels;
		for (const fig::Character* c : fig::characters()) labels.push_back(c->label());
		menu->addChild(new MenuSeparator());
		menu->addChild(createIndexSubmenuItem("Character", labels,
			[=]() {
				const std::vector<const fig::Character*>& list = fig::characters();
				for (size_t i = 0; i < list.size(); i++) if (a->character == list[i]->key()) return i;
				return (size_t) 0;
			},
			[=](size_t i) { a->character = fig::characters()[i]->key(); }));
	}
};

Model *modelNissen = createModel<Nissen, NissenWidget>("Nissen");

#endif // METAMODULE
