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
#include <tag.hpp>   // tag::findId, for drum modules (rack.hpp leaves it out)
#include <map>
#include <set>
#include <atomic>

namespace fig = autinn_figure;

static const char* const JSON_CHARACTER = "character";   // keys in the module's saved data
static const char* const JSON_SKIN = "skin";
static const char* const JSON_SIZE = "size";
static const int SIZE_NORMAL = 1, SIZE_DOUBLE = 2;

struct Nissen : Module {
	enum ParamIds { NUM_PARAMS };
	enum InputIds { BEAT_INPUT, NUM_INPUTS };
	enum OutputIds { NUM_OUTPUTS };
	enum LightIds { NUM_LIGHTS };

	// Key of the character (fig::Character::key()) and of the skin colour (fig::skin::Tone::key), saved in patches.
	// Set from the context menu, read by the UI. Each new Nissen gets a random one of each; a patch that saved them
	// brings them back (dataFromJson comes after the constructor).
	std::string character = randomCharacter();
	std::string skin = randomSkin();

	static std::string randomCharacter() {
		const std::vector<const fig::Character*>& list = fig::characters();
		return list[random::u32() % list.size()]->key();
	}

	static std::string randomSkin() {
		const std::vector<fig::skin::Tone>& tones = fig::skin::tones();
		return tones[random::u32() % tones.size()].key;
	}

	// Initialize sends him home: counted here, and the UI (NissenOverlay::step) sends him when the count changes.
	std::atomic<uint32_t> homeRequests {0};

	// How big the figures are, SIZE_NORMAL or SIZE_DOUBLE. One size for the whole patch: the oldest Nissen in it has
	// the say (NissenOverlay::patchSize), and the UI copies it to the others every frame, so a Nissen added from the
	// browser, pasted or duplicated takes the size of those already there, and all save the same. Initialize and
	// Randomize leave it alone.
	std::atomic<int> size {SIZE_NORMAL};
	// When he was made, to find the oldest. Modules are made on the UI thread.
	static uint64_t& madeSoFar() { static uint64_t n = 0; return n; }
	const uint64_t made = madeSoFar()++;
	// Set once the UI has seen this Nissen. Data loaded after that (a preset, an undo) leaves the size alone: on the
	// oldest it would change every figure in the patch. Before it, the size is the saved one of a patch being opened,
	// or that of a pasted copy (which then takes the patch's, if the patch has others).
	std::atomic<bool> settled {false};

	/// A random character in a random skin: on Randomize, and on Initialize.
	void randomizeLook() {
		character = randomCharacter();
		skin = randomSkin();
	}

	// Beat detection runs here at audio rate, so a beat is caught to the sample whatever the frame rate; the UI reads
	// the result from these atomics.
	std::atomic<uint32_t> beatCount {0};     // beats so far
	std::atomic<float> beatPeriod {0.0f};   // seconds per beat, 0 until two beats came
	std::atomic<float> sinceBeat {1e9f};    // seconds since the last beat
	bool high = false;                      // the clock or gate is high
	uint32_t samplesSince = UINT32_MAX;     // since the last beat; counted in samples, since adding up a float
	                                        // sample time drifts 0.1 % over 2 s
	float intervals[5] = {};
	int intervalCount = 0, intervalNext = 0;

	Nissen() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configInput(BEAT_INPUT, "Beat (clock or gates)");
	}

	void process(const ProcessArgs& args) override {
		if (!inputs[BEAT_INPUT].isConnected()) {
			if (samplesSince != UINT32_MAX) { high = false; samplesSince = UINT32_MAX; intervalCount = 0; beatPeriod.store(0.0f); sinceBeat.store(1e9f); }
			return;
		}
		// A clock or gates: a beat on each rise past 1 V, ready again once it falls under 0.1 V (Rack's voltage
		// standards for trigger inputs). The patch sends the cv beat it wants danced to.
		const float x = inputs[BEAT_INPUT].getVoltage();
		if (samplesSince != UINT32_MAX) samplesSince++;
		const float since = (samplesSince == UINT32_MAX) ? 1e9f : samplesSince * args.sampleTime;
		if (!high && x >= 1.0f) {
			high = true;
			if (since < 3.0f) {
				intervals[intervalNext] = since;
				intervalNext = (intervalNext + 1) % 5;
				intervalCount = std::min(intervalCount + 1, 5);
				// Tempo is the median of the last intervals: one missed or extra hit does not throw it
				float sorted[5];
				std::copy(intervals, intervals + intervalCount, sorted);
				std::sort(sorted, sorted + intervalCount);
				beatPeriod.store(sorted[intervalCount / 2]);
			}
			else intervalCount = 0;   // a long pause: start counting again
			samplesSince = 0;
			beatCount.fetch_add(1);
		}
		else if (high && x <= 0.1f) high = false;
		sinceBeat.store(samplesSince == UINT32_MAX ? 1e9f : samplesSince * args.sampleTime, std::memory_order_relaxed);
	}

	void onReset(const ResetEvent& e) override {
		Module::onReset(e);
		randomizeLook();
		homeRequests.fetch_add(1);
	}

	void onRandomize(const RandomizeEvent& e) override {
		Module::onRandomize(e);
		randomizeLook();
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, JSON_CHARACTER, json_string(character.c_str()));
		json_object_set_new(rootJ, JSON_SKIN, json_string(skin.c_str()));
		json_object_set_new(rootJ, JSON_SIZE, json_integer(size.load()));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* characterJ = json_object_get(rootJ, JSON_CHARACTER);
		const char* key = json_string_value(characterJ);   // null if missing or not text
		if (key) character = key;                           // an unknown key draws the first character
		const char* skinKey = json_string_value(json_object_get(rootJ, JSON_SKIN));
		if (skinKey) skin = skinKey;                        // missing (older patches): keeps the random one
		json_t* sizeJ = json_object_get(rootJ, JSON_SIZE);
		if (json_is_integer(sizeJ) && !settled.load()) size = (json_integer_value(sizeJ) == SIZE_DOUBLE) ? SIZE_DOUBLE : SIZE_NORMAL;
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
	struct Ear { std::vector<float> last, lastIn; float level = 0.0f; float peak = 0.0f; float still = 0.0f; };
	float quietFor = 0.0f;   // seconds every module in the rack has been still
	std::map<int64_t, Ear> ears;
	std::map<int64_t, int> cablesOn;   // cables plugged into each module, by module id, last frame

	// All Nissens in the rack, so they can meet. Only touched from the UI thread. Never freed, so no overlay can
	// outlive it when Rack shuts down.
	static std::set<NissenOverlay*>& all() { static std::set<NissenOverlay*>* s = new std::set<NissenOverlay*>; return *s; }
	NissenOverlay() { all().insert(this); }
	~NissenOverlay() { all().erase(this); }

	// Double size: the figures live in the rack shrunk to half (module boxes, his panel, the mouse divided by the
	// size), so all of the figure code works as at normal size, and what they draw is scaled up on the way out. See
	// fig::rowPx.

	/// The patch's size: the oldest Nissen's.
	static int patchSize() {
		const Nissen* oldest = nullptr;
		for (NissenOverlay* o : all()) if (o->module && (!oldest || o->module->made < oldest->made)) oldest = o->module;
		return oldest ? oldest->size.load() : SIZE_NORMAL;
	}

	/// The size the figures live in now (fig::setSize). One for all, as fig::rowPx is.
	static int& sizeNow() { static int s = SIZE_NORMAL; return s; }

	/// The size changed: every figure in the patch hides and pops up again near where he was, in the new scale. All of
	/// them in the same frame, before any meets another: half of them in the old scale had met the others in the new.
	static void resize(int to) {
		const float k = (float) sizeNow() / (float) to;
		for (NissenOverlay* o : all()) if (o->started) o->figure.sendHome(o->figure.root * k);
		fig::setSize(to);
		sizeNow() = to;
	}

	float lastSince = -1.0f, stalled = 0.0f;
	uint32_t homeSeen = 0;   // the module's homeRequests already acted on

	/// The BEAT input as the dance hears it. Very fast or slow clocks are folded into 0.3..1.2 s per beat (50..200
	/// BPM): a 16th note clock dances on every fourth pulse, a whole note clock gets beats in between, a 96 PPQN clock
	/// (4.5 ms at 140 BPM) on every 64th.
	fig::Beat beat(float dt) {
		fig::Beat b;
		// A beat can land between the reads: read until the count is the same before and after
		uint32_t count = module->beatCount.load();
		float since = module->sinceBeat.load(), period = module->beatPeriod.load();
		for (int tries = 0; tries < 3; tries++) {
			const uint32_t again = module->beatCount.load();
			if (again == count) break;
			count = again; since = module->sinceBeat.load(); period = module->beatPeriod.load();
		}
		// Bypassed or the engine paused: process() stops and 'since' stands still. No beat then, or he would
		// freeze in the middle of a dance move.
		stalled = (since == lastSince) ? stalled + dt : 0.0f;
		lastSince = since;
		if (stalled > 0.25f) return b;
		if (period <= 0.0f || since > std::max(2.5f * period, 1.5f)) return b;   // stopped
		b.present = true;
		if (period < 0.3f) {
			uint32_t m = 1;
			while (period * m < 0.3f && m < 128) m *= 2;
			b.period = period * m;
			b.phase = ((count - 1) % m + std::min(since / period, 0.999f)) / m;
			b.count = (count - 1) / m;
		}
		else {
			uint32_t m = 1;
			while (period / m > 1.2f && m < 16) m *= 2;
			b.period = period / m;
			const float within = std::min(since / b.period, (float) m - 0.001f);   // beats in between, counted from the last pulse
			b.phase = within - std::floor(within);
			b.count = count * m + (uint32_t) within;
		}
		return b;
	}

	/// How busy module i's outputs are, 0..1: how much they changed since the last frame, smoothed.
	/// Listens to every module once per frame: how busy its outputs are (frame to frame change; 2 V counts as fully
	/// busy) and how high they peak (falling back over 0.5 s). Once per frame, because the change is measured
	/// against the last time: asking twice in a frame would hear no change the second time.
	/// Also how long each module has been still (world.stillFor, for naps in a quiet corner): nothing on its connected
	/// outputs or inputs moving 0.04 V from frame to frame, the same as counts as quiet for the whole rack; a cable
	/// plugged in or pulled out counts as a move. Inputs too: a module only taking a signal in (a scope, the audio
	/// out) is not a quiet corner.
	void hear(float dt) {
		float busiest = 0.0f;
		std::vector<float> now, nowIn;
		world.stillFor.assign(mods.size(), 1e9f);   // no module behind the panel: as still as can be
		for (size_t i = 0; i < mods.size(); i++) {
			Module* m = mods[i];
			if (!m) continue;
			Ear& ear = ears[m->id];
			now.clear();
			float top = 0.0f;
			for (Output& out : m->outputs) {
				if (!out.isConnected()) continue;
				const int n = std::max(1, out.getChannels());
				for (int c = 0; c < n; c++) { const float v = out.getVoltage(c); now.push_back(v); top = std::max(top, std::fabs(v)); }
			}
			float change = 0.0f;
			bool moved = now.size() != ear.last.size();
			if (!moved) for (size_t k = 0; k < now.size(); k++) change = std::max(change, std::fabs(now[k] - ear.last[k]));
			ear.last = now;
			nowIn.clear();
			for (Input& in : m->inputs) {
				if (!in.isConnected()) continue;
				const int n = std::max(1, in.getChannels());
				for (int c = 0; c < n; c++) nowIn.push_back(in.getVoltage(c));
			}
			if (nowIn.size() != ear.lastIn.size()) moved = true;
			else for (size_t k = 0; k < nowIn.size(); k++) if (std::fabs(nowIn[k] - ear.lastIn[k]) >= 0.04f) moved = true;
			ear.lastIn = nowIn;
			if (change >= 0.04f) moved = true;
			ear.still = moved ? 0.0f : ear.still + dt;
			world.stillFor[i] = ear.still;
			const float target = clamp(change / 2.0f, 0.0f, 1.0f);
			ear.level += (target - ear.level) * ((target > ear.level) ? 0.5f : 0.05f);
			ear.peak = std::max(top, ear.peak * std::exp(-dt / 0.5f));
			busiest = std::max(busiest, ear.level);
		}
		// Quiet: nothing in the rack moves more than 0.04 V a frame (a paused engine, or a bypassed patch, too)
		quietFor = (busiest < 0.02f) ? quietFor + dt : 0.0f;
		if (ears.size() > 2 * mods.size() + 16) {   // forget modules that are gone
			std::map<int64_t, Ear> kept;
			for (Module* m : mods) if (m && ears.count(m->id)) kept[m->id] = ears[m->id];
			ears.swap(kept);
		}
	}

	/// Which modules had a cable plugged in or pulled out since the last frame: their count of complete cables
	/// changed. A module seen for the first time (just added, or the patch just loaded) does not count.
	void cables() {
		std::map<int64_t, int> now;
		for (Module* m : mods) if (m) now[m->id] = 0;
		for (CableWidget* cw : APP->scene->rack->getCompleteCables()) {
			if (!cw->cable) continue;
			if (cw->cable->inputModule && now.count(cw->cable->inputModule->id)) now[cw->cable->inputModule->id]++;
			if (cw->cable->outputModule && now.count(cw->cable->outputModule->id)) now[cw->cable->outputModule->id]++;
		}
		world.plugged.assign(mods.size(), 0);
		for (size_t i = 0; i < mods.size(); i++) {
			if (!mods[i]) continue;
			const auto before = cablesOn.find(mods[i]->id);
			if (before != cablesOn.end() && before->second != now[mods[i]->id]) world.plugged[i] = 1;
		}
		cablesOn.swap(now);
	}

	/// A click on him: he reacts (see fig::Figure::poke), and the click goes no further. Elsewhere in his box it
	/// passes on to the rack (selecting, dragging).
	void onButton(const ButtonEvent& e) override {
		if (module && figure.visible && e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
			// e.pos is in his box, rack px; the figure is in his own px (rack px divided by the size)
			const float k = 1.0f / (float) sizeNow();
			const fig::V2 at((box.pos.x + e.pos.x) * k, (box.pos.y + e.pos.y) * k);
			if (figure.hit(at)) {
				figure.poke(world);
				e.consume(this);
				return;
			}
		}
		Widget::onButton(e);
	}

	float activity(int i) {
		if (i < 0 || i >= (int) mods.size() || !mods[(size_t) i]) return 0.0f;
		return ears[mods[(size_t) i]->id].level;
	}

	float loudness(int i) {
		if (i < 0 || i >= (int) mods.size() || !mods[(size_t) i]) return 0.0f;
		return ears[mods[(size_t) i]->id].peak;
	}

	void step() override {
		Widget::step();
		if (!module || !APP->scene || !APP->scene->rack) return;
		const int size = patchSize();
		module->size = size;   // a newcomer takes the patch's
		module->settled = true;
		if (size != sizeNow()) resize(size);
		const float k = 1.0f / (float) size;   // rack px to his
		world.modules.clear();
		world.kinds.clear();
		mods.clear();
		// Drum modules by Rack's own "Drum" tag, any brand; a Rad by its model
		static const int drumTag = tag::findId("Drum");
		for (ModuleWidget* mw : APP->scene->rack->getModules()) {
			world.modules.push_back(fig::Rect(mw->box.pos.x * k, mw->box.pos.y * k, mw->box.size.x * k, mw->box.size.y * k));
			uint8_t kind = fig::World::PLAIN;
			if (mw->model == modelGeiger) kind = fig::World::RAD;
			else if (drumTag >= 0 && mw->model) for (int t : mw->model->tagIds) if (t == drumTag) kind = fig::World::DRUM;
			world.kinds.push_back(kind);
			mods.push_back(mw->module);
		}
		world.build();
		cables();
		// Just to the right of his own panel: the middle of the next cell, on the rail
		const fig::V2 nextToHome((home->box.pos.x + home->box.size.x) * k + 0.5f * fig::HP, (home->box.pos.y + home->box.size.y) * k);
		if (!started) {
			// The first pop up finds a free place near there
			figure.root = nextToHome;
			figure.rnd.seed((uint32_t) (module->id * 2654435761u) ^ 0x5bd1e995u);
			figure.id = module->id;   // to know each other by, when dancing as a pair
			homeSeen = module->homeRequests.load();
			started = true;
		}
		const uint32_t requests = module->homeRequests.load();
		if (requests != homeSeen) {   // Initialize: back next to his own panel
			homeSeen = requests;
			figure.sendHome(nextToHome);
		}
		// Rack has no frame duration on its very first frame (NaN): a patch opened at startup is built then, and a NaN
		// here stopped the figure's clock for good, so he never popped up.
		float dt = (float) APP->window->getLastFrameDuration();
		if (!std::isfinite(dt) || dt < 0.0f) dt = 0.0f;
		hear(dt);
		figure.mouse = fig::V2(APP->scene->rack->getMousePos().x * k, APP->scene->rack->getMousePos().y * k);
		figure.mouseValid = true;
		// The others, so he does not pick a spot one of them stands on or is going to
		world.others.clear();
		for (NissenOverlay* other : all()) if (other != this && other->started) other->figure.claimed(world.others);
		figure.update(world, dt, [this](int i) { return activity(i); }, beat(dt), quietFor, [this](int i) { return loudness(i); });
		// Meet the others: greet when close, now and then walk over or join a dance. Each pair is tried from both
		// sides; the first try that starts something blocks the second.
		bool partnerHere = false, mateHere = false;
		for (NissenOverlay* other : all()) {
			if (other == this || !other->started) continue;
			fig::tryMeet(figure, other->figure, world);
			fig::tryJoinDance(figure, other->figure, world);
			fig::tryGreet(figure, other->figure, world);
			fig::dancePair(figure, other->figure);
			fig::tryCatch(figure, other->figure, world);
			fig::catchPair(figure, other->figure);
			if (other->figure.id == figure.partner) partnerHere = true;
			if (other->figure.id == figure.catchMate) mateHere = true;
		}
		if (!partnerHere) { figure.partner = -1; figure.leads = false; }   // his partner's module was removed
		if (!mateHere) figure.catchMate = -1;                               // the one he played catch with, too
		if (figure.visible) {
			float x0, y0, x1, y1;
			figure.rig.bounds(x0, y0, x1, y1);
			// Zs rise up to 25 px above his head and 13 px to the side when he sleeps; juggled balls 19 px over his
			// hands; a fishing line hangs 24 px from the rod's tip, and a fish let go falls 60 px
			const float props = (figure.rig.zzz >= 0.0f) ? 25.0f : figure.rig.rod ? 75.0f : (figure.rig.juggle >= 0.0f) ? 12.0f : 0.0f;
			const float m = 2.0f + fig::characterByKey(module->character.c_str())->margin() * figure.rig.scale + props;
			math::Rect around(math::Vec(x0 - m, y0 - m), math::Vec(x1 - x0 + 2.0f * m, y1 - y0 + 2.0f * m));
			if (figure.rig.catchBall) around = around.expand(math::Rect(math::Vec(figure.rig.catchAt.x - 3.0f, figure.rig.catchAt.y - 3.0f), math::Vec(6.0f, 6.0f)));   // the ball he plays catch with
			// His px to the rack's
			box = math::Rect(around.pos.mult((float) size), around.size.mult((float) size));
		}
		else {
			box.size = math::Vec(0.0f, 0.0f);
		}
	}

	void draw(const DrawArgs& args) override {
		if (!module || !figure.visible) return;
		nvgSave(args.vg);
		nvgTranslate(args.vg, -box.pos.x, -box.pos.y);   // to rack px
		const float size = (float) sizeNow();
		nvgScale(args.vg, size, size);                    // the figure works in rack px divided by the size
		NvgPen pen(args.vg);
		// The skin is the module's, not the figure's: set on a copy, so the figure keeps no state for it
		fig::Rig rig = figure.rig;
		const fig::skin::Tone& tone = fig::skin::byKey(module->skin.c_str());
		rig.skin[0] = tone.r; rig.skin[1] = tone.g; rig.skin[2] = tone.b;
		fig::characterByKey(module->character.c_str())->draw(pen, rig);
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

		addInput(createInput<InPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Nissen::BEAT_INPUT));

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
		std::vector<std::string> tones;
		for (const fig::skin::Tone& t : fig::skin::tones()) tones.push_back(t.label);
		menu->addChild(createIndexSubmenuItem("Skin", tones,
			[=]() {
				const std::vector<fig::skin::Tone>& list = fig::skin::tones();
				for (size_t i = 0; i < list.size(); i++) if (a->skin == list[i].key) return i;
				return (size_t) 0;
			},
			[=](size_t i) { a->skin = fig::skin::tones()[i].key; }));
		// For all of them: the patch has one size (Nissen::size)
		menu->addChild(createIndexSubmenuItem("Size (all Nissens)", {"Normal", "Double"},
			[=]() { return (size_t) ((NissenOverlay::patchSize() == SIZE_DOUBLE) ? 1 : 0); },
			[=](size_t i) {
				const int to = (i == 1) ? SIZE_DOUBLE : SIZE_NORMAL;
				a->size = to;
				for (NissenOverlay* o : NissenOverlay::all()) if (o->module) o->module->size = to;
			}));
	}
};

Model *modelNissen = createModel<Nissen, NissenWidget>("Nissen");

#endif // METAMODULE