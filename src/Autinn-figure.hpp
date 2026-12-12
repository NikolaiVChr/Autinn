#pragma once
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <queue>
#include <functional>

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


namespace autinn_figure {

static const float PI_F = 3.14159265f;
static const float HP = 15.0f;     // Rack: one HP in px
static const float ROW = 380.0f;   // Rack: one row in px

struct V2 {
	float x = 0.0f, y = 0.0f;
	V2() {}
	V2(float x_, float y_) : x(x_), y(y_) {}
	V2 operator+(const V2& o) const { return V2(x + o.x, y + o.y); }
	V2 operator-(const V2& o) const { return V2(x - o.x, y - o.y); }
	V2 operator*(float s) const { return V2(x * s, y * s); }
};

/// A tiny vector drawing interface. Rack: NanoVG. Tests: SVG.
struct Pen {
	virtual ~Pen() {}
	virtual void beginPath() = 0;
	virtual void moveTo(V2 p) = 0;
	virtual void lineTo(V2 p) = 0;
	virtual void quadTo(V2 control, V2 p) = 0;
	virtual void circle(V2 centre, float radius) = 0;
	virtual void strokeColor(float r, float g, float b, float a) = 0;
	virtual void strokeWidth(float w) = 0;
	virtual void stroke() = 0;
	virtual void fillColor(float r, float g, float b, float a) = 0;
	virtual void fill() = 0;
};

enum View { VIEW_SIDE, VIEW_FRONT };

/// Joint angles. Limbs: 0 = hanging straight down. Side view: + is forward (towards facing). Front view: + is outward
/// (limb 0 to the left on screen, limb 1 to the right). Index 0 = near limb (side view) or left limb (front view).
struct Pose {
	View view = VIEW_FRONT;
	float facing = 1.0f;   // side view: +1 faces right, -1 faces left
	float lean = 0.0f;     // torso tilt from upright: + forward (side) or to the right (front)
	float head = 0.0f;     // head tilt from the torso, same sign as lean
	float upperArm[2] = {0.0f, 0.0f};
	float elbow[2] = {0.0f, 0.0f};   // forearm bend from the upper arm: + bends the hand forward/up (side) or in (front)
	float thigh[2] = {0.0f, 0.0f};
	float knee[2] = {0.0f, 0.0f};    // shin bend from the thigh: + bends backward (side) or in (front)
	float shrug = 0.0f;    // shoulders raised, px
	float scale = 1.0f;    // whole figure, for popping up
	bool stethoscope = false;
};

/// Lengths in px. About 45 px tall standing.
struct Dims {
	float headR = 4.5f;
	float neck = 2.0f;
	float torso = 13.0f;
	float upperArm = 7.5f;
	float foreArm = 6.5f;
	float thigh = 9.5f;
	float shin = 9.5f;
	float hipHalf = 1.8f;      // front view: hips this far from the middle
	float shoulderHalf = 3.0f; // front view: shoulders this far from the middle
};

/// The points of a solved Pose, in the same coordinates as the root it was solved at (y grows downward).
struct Rig {
	View view = VIEW_FRONT;
	float facing = 1.0f;
	float scale = 1.0f;
	V2 pelvis, neck, headCentre;
	float headR = 4.5f;
	V2 shoulder[2], elbow[2], hand[2], hip[2], knee[2], foot[2];
	bool stethoscope = false;
	float lineHalf = 1.3f;    // half the drawn line width, for size checks

	/// Box of the torso and head only. Hands and feet may slip behind a module's edge (he is drawn behind the modules,
	/// so that just looks like they went behind it); he only counts as covered when this box is.
	void core(float& x0, float& y0, float& x1, float& y1) const {
		x0 = std::min(std::min(pelvis.x, neck.x), headCentre.x - headR); x1 = std::max(std::max(pelvis.x, neck.x), headCentre.x + headR);
		y0 = headCentre.y - headR; y1 = pelvis.y;
	}

	/// How far the drawn figure reaches in front of x0 in the facing direction (side view), with line width.
	float frontReach(float x0) const {
		float a, b, c, d; bounds(a, b, c, d);
		return (facing > 0.0f) ? c - x0 : x0 - a;
	}

	/// Bounding box of everything drawn, with line width.
	void bounds(float& x0, float& y0, float& x1, float& y1) const {
		x0 = y0 = 1e9f; x1 = y1 = -1e9f;
		auto add = [&](V2 p, float r) { x0 = std::min(x0, p.x - r); y0 = std::min(y0, p.y - r); x1 = std::max(x1, p.x + r); y1 = std::max(y1, p.y + r); };
		const float l = lineHalf * scale;
		add(pelvis, l); add(neck, l); add(headCentre, headR + l);
		for (int i = 0; i < 2; i++) { add(shoulder[i], l); add(elbow[i], l); add(hand[i], l + (stethoscope && i == 0 ? 1.6f * scale : 0.0f)); add(hip[i], l); add(knee[i], l); add(foot[i], l); }
	}
};

/// Direction of a limb at angle a (0 = down) for limb i, in the pose's view.
static inline V2 limbDir(const Pose& p, int i, float a) {
	if (p.view == VIEW_SIDE) return V2(p.facing * std::sin(a), std::cos(a));
	const float side = (i == 0) ? -1.0f : 1.0f;
	return V2(side * std::sin(a), std::cos(a));
}

/// Pose to points. root is where the lowest foot touches: the figure is placed so its lowest foot is at root.y.
static inline Rig solve(const Pose& p, V2 root, const Dims& d = Dims()) {
	Rig r;
	r.view = p.view; r.facing = p.facing; r.scale = p.scale; r.stethoscope = p.stethoscope;
	const float s = p.scale;
	// Legs from a pelvis at (0, 0) first, then shift so the lowest foot is at root.
	V2 pelvis(0.0f, 0.0f);
	for (int i = 0; i < 2; i++) {
		const float hipX = (p.view == VIEW_FRONT) ? ((i == 0) ? -d.hipHalf : d.hipHalf) : 0.0f;
		r.hip[i] = pelvis + V2(hipX * s, 0.0f);
		r.knee[i] = r.hip[i] + limbDir(p, i, p.thigh[i]) * (d.thigh * s);
		const float shinAngle = (p.view == VIEW_SIDE) ? p.thigh[i] - p.knee[i] : p.thigh[i] - p.knee[i];
		r.foot[i] = r.knee[i] + limbDir(p, i, shinAngle) * (d.shin * s);
	}
	const float lowest = std::max(r.foot[0].y, r.foot[1].y);
	const V2 shift = V2(root.x, root.y - lowest);
	r.pelvis = pelvis + shift;
	for (int i = 0; i < 2; i++) { r.hip[i] = r.hip[i] + shift; r.knee[i] = r.knee[i] + shift; r.foot[i] = r.foot[i] + shift; }
	// Torso and head
	const V2 up = (p.view == VIEW_SIDE) ? V2(p.facing * std::sin(p.lean), -std::cos(p.lean)) : V2(std::sin(p.lean), -std::cos(p.lean));
	r.neck = r.pelvis + up * (d.torso * s);
	const float ha = p.lean + p.head;
	const V2 headUp = (p.view == VIEW_SIDE) ? V2(p.facing * std::sin(ha), -std::cos(ha)) : V2(std::sin(ha), -std::cos(ha));
	r.headR = d.headR * s;
	r.headCentre = r.neck + headUp * ((d.neck + d.headR) * s);
	// Arms hang from the shoulders, just below the neck
	const V2 shoulderBase = r.neck + up * (-1.0f * s) + V2(0.0f, -p.shrug * s);
	for (int i = 0; i < 2; i++) {
		const float shX = (p.view == VIEW_FRONT) ? ((i == 0) ? -d.shoulderHalf : d.shoulderHalf) : 0.0f;
		r.shoulder[i] = shoulderBase + V2(shX * s, 0.0f);
		// Arms are measured from hanging down, in the world, not from the torso: simpler for the clips.
		r.elbow[i] = r.shoulder[i] + limbDir(p, i, p.upperArm[i]) * (d.upperArm * s);
		r.hand[i] = r.elbow[i] + limbDir(p, i, p.upperArm[i] + p.elbow[i]) * (d.foreArm * s);
	}
	return r;
}

// ---------------------------------------------------------------------------------------------------------------------
// Characters
// ---------------------------------------------------------------------------------------------------------------------

/// How a figure looks. Draws over a Rig; never changes the motion.
struct Character {
	virtual ~Character() {}
	virtual const char* key() const = 0;   // saved in patches, never change it
	virtual const char* label() const = 0; // shown in the menu
	virtual void draw(Pen& pen, const Rig& r) const = 0;
};

/// A plain stick man: dark outline under a light line, so he shows on dark and light backgrounds alike.
struct StickMan : Character {
	const char* key() const override { return "stickman"; }
	const char* label() const override { return "Stick man"; }

	static void limb(Pen& pen, V2 a, V2 b, V2 c) { pen.beginPath(); pen.moveTo(a); pen.lineTo(b); pen.lineTo(c); pen.stroke(); }

	void strokes(Pen& pen, const Rig& r, int limbs) const {
		// limbs: 1 = far limbs only, 2 = body and near limbs
		const int far = 1;
		if (limbs == 1) {
			limb(pen, r.hip[far], r.knee[far], r.foot[far]);
			limb(pen, r.shoulder[far], r.elbow[far], r.hand[far]);
			return;
		}
		pen.beginPath(); pen.moveTo(r.pelvis); pen.lineTo(r.neck); pen.stroke();
		limb(pen, r.hip[0], r.knee[0], r.foot[0]);
		limb(pen, r.shoulder[0], r.elbow[0], r.hand[0]);
		if (r.view == VIEW_FRONT) {
			// In front both sides are equally near: the right side too.
			limb(pen, r.hip[1], r.knee[1], r.foot[1]);
			limb(pen, r.shoulder[1], r.elbow[1], r.hand[1]);
			pen.beginPath(); pen.moveTo(r.shoulder[0]); pen.lineTo(r.shoulder[1]); pen.stroke();
		}
		pen.beginPath(); pen.circle(r.headCentre, r.headR); pen.stroke();
	}

	void draw(Pen& pen, const Rig& r) const override {
		const float s = r.scale;
		const float outline = 2.6f * s, line = 1.4f * s;
		if (r.view == VIEW_SIDE) {
			// Far limbs first and a little darker, so the near ones read as in front
			pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(outline); strokes(pen, r, 1);
			pen.strokeColor(0.62f, 0.62f, 0.62f, 1.0f); pen.strokeWidth(line); strokes(pen, r, 1);
		}
		pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(outline); strokes(pen, r, 2);
		pen.strokeColor(0.92f, 0.92f, 0.92f, 1.0f); pen.strokeWidth(line); strokes(pen, r, 2);
		// Stethoscope before the head fill, so its tube goes behind the head instead of across the face
		if (r.stethoscope) drawStethoscope(pen, r);
		// Head filled, so the background does not show through the face
		pen.beginPath(); pen.circle(r.headCentre, r.headR - 0.6f * s); pen.fillColor(0.92f, 0.92f, 0.92f, 1.0f); pen.fill();
	}

	/// Shared prop: tubes from the ears to the chest piece in the near hand. Other characters can call it too.
	static void drawStethoscope(Pen& pen, const Rig& r) {
		const float s = r.scale;
		const V2 ear = r.headCentre + V2(0.0f, r.headR * 0.4f);
		const V2 chest = r.neck + V2(0.0f, 3.0f * s);
		pen.strokeColor(0.15f, 0.15f, 0.15f, 1.0f); pen.strokeWidth(0.9f * s);
		pen.beginPath(); pen.moveTo(ear); pen.quadTo(chest, r.hand[0]); pen.stroke();
		pen.beginPath(); pen.circle(r.hand[0], 1.5f * s); pen.fillColor(0.75f, 0.75f, 0.78f, 1.0f); pen.fill();
		pen.strokeColor(0.15f, 0.15f, 0.15f, 1.0f); pen.strokeWidth(0.6f * s); pen.stroke();
	}
};

/// All characters, in menu order. Add new ones at the end.
static inline const std::vector<const Character*>& characters() {
	static StickMan stickMan;
	static std::vector<const Character*> list = {&stickMan};
	return list;
}

static inline const Character* characterByKey(const char* key) {
	for (const Character* c : characters()) {
		const char* a = c->key(); const char* b = key;
		while (*a && *a == *b) { a++; b++; }
		if (*a == *b) return c;
	}
	return characters()[0];
}

// ---------------------------------------------------------------------------------------------------------------------
// Animation clips: they only make Poses
// ---------------------------------------------------------------------------------------------------------------------

namespace clip {

static inline float wave01(float t) { return 0.5f - 0.5f * std::cos(2.0f * PI_F * t); }

/// Standing, breathing. Front view.
static inline Pose idle(float t) {
	Pose p; p.view = VIEW_FRONT;
	p.upperArm[0] = p.upperArm[1] = 0.15f + 0.03f * std::sin(2.0f * PI_F * 0.3f * t);
	p.thigh[0] = p.thigh[1] = 0.07f;
	p.shrug = 0.3f * std::sin(2.0f * PI_F * 0.3f * t);
	return p;
}

/// Walking, side view. phase 0..1 is one full stride (two steps).
static inline Pose walk(float phase, float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	const float w = 2.0f * PI_F * phase;
	const float a = 0.26f;   // stride and arm swing kept small: 15 px wide at most from the side
	p.thigh[0] = a * std::sin(w);
	p.thigh[1] = -a * std::sin(w);
	// The swinging leg bends at the knee
	p.knee[0] = 0.55f * std::max(0.0f, std::cos(w));
	p.knee[1] = 0.55f * std::max(0.0f, -std::cos(w));
	p.upperArm[0] = -0.22f * std::sin(w);
	p.upperArm[1] = 0.22f * std::sin(w);
	p.elbow[0] = p.elbow[1] = 0.3f;
	p.lean = 0.05f;
	return p;
}

/// Climbing a wall in front of him, side view (facing the wall). Body upright and close to the wall, hands reaching up
/// it in turn, knees lifting in turn. phase 0..1 is one cycle of both hands.
static inline Pose climb(float phase, float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	const float w = 2.0f * PI_F * phase;
	p.lean = 0.04f;
	p.head = -0.2f;   // looks up
	p.upperArm[0] = 2.75f + 0.25f * std::sin(w);
	p.upperArm[1] = 2.75f - 0.25f * std::sin(w);
	p.elbow[0] = 0.15f - 0.2f * std::sin(w);
	p.elbow[1] = 0.15f + 0.2f * std::sin(w);
	p.thigh[0] = 0.35f - 0.35f * std::sin(w);
	p.thigh[1] = 0.35f + 0.35f * std::sin(w);
	p.knee[0] = 1.0f - 0.5f * std::sin(w);   // the lifted knee bends, so the foot comes back under him
	p.knee[1] = 1.0f + 0.5f * std::sin(w);
	return p;
}

/// Listening at a module's side, side view. activity 0..1 (how busy the module's outputs are); silent shakes the head.
static inline Pose listen(float t, float facing, float activity) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing; p.stethoscope = true;
	// Compact, so it fits a 1 HP gap: right at the module, elbow bent, chest piece against its side at chest height
	p.lean = 0.15f;
	p.thigh[0] = 0.1f; p.thigh[1] = 0.0f;
	p.knee[0] = 0.12f; p.knee[1] = 0.0f;
	p.upperArm[0] = 0.6f;
	p.elbow[0] = 1.9f;
	p.upperArm[1] = 0.15f;          // far arm relaxed
	p.elbow[1] = 0.3f;
	if (activity > 0.02f) {
		p.head = 0.25f + 0.12f * activity * std::sin(2.0f * PI_F * 2.0f * t); // head to the module, nodding along
	}
	else {
		p.head = 0.2f + 0.08f * std::sin(2.0f * PI_F * 1.3f * t);             // hmm...
	}
	return p;
}

/// Shrug, front view, t 0..1 once.
static inline Pose shrug(float t) {
	Pose p = idle(0.0f);
	const float k = std::sin(PI_F * std::min(1.0f, std::max(0.0f, t)));
	p.shrug = 3.0f * k;
	p.upperArm[0] = p.upperArm[1] = 0.5f + 0.5f * k;
	p.elbow[0] = p.elbow[1] = -1.6f * k;     // palms up
	return p;
}

/// Standing on a module tapping a foot, hands on hips. Front view.
static inline Pose tap(float t) {
	Pose p; p.view = VIEW_FRONT;
	p.upperArm[0] = p.upperArm[1] = 0.75f;
	p.elbow[0] = p.elbow[1] = -2.1f;         // hands back to the hips
	p.thigh[0] = 0.06f;
	const float k = std::max(0.0f, std::sin(2.0f * PI_F * 2.2f * t));
	p.thigh[1] = 0.06f + 0.25f * k;
	p.knee[1] = 0.35f * k;                   // the tapping foot lifts
	return p;
}

/// Standing under a module, waving up at it. Front view.
static inline Pose wave(float t) {
	Pose p; p.view = VIEW_FRONT;
	const float w = std::sin(2.0f * PI_F * 1.6f * t);
	p.upperArm[0] = 2.55f + 0.25f * w;
	p.upperArm[1] = 2.55f - 0.25f * w;
	p.elbow[0] = 0.25f * w;
	p.elbow[1] = -0.25f * w;
	p.thigh[0] = p.thigh[1] = 0.09f;
	p.shrug = 0.8f;
	return p;
}

/// Popping up, t 0..1: grows with a little overshoot, arms up at the end. Front view.
static inline Pose pop(float t) {
	Pose p = idle(0.0f);
	t = std::min(1.0f, std::max(0.0f, t));
	const float c = 1.70158f, u = t - 1.0f;
	p.scale = std::max(0.01f, 1.0f + (c + 1.0f) * u * u * u + c * u * u);  // ease out with overshoot
	// Arms rise while he is still small and stay up in a V ("ta-da"): lowering them sideways at full size would
	// pass horizontal, wider than 2 HP.
	const float arms = std::min(1.0f, t / 0.25f);
	p.upperArm[0] = p.upperArm[1] = 0.15f + 2.3f * arms;
	return p;
}

} // namespace clip

// ---------------------------------------------------------------------------------------------------------------------
// The rack as a grid, and paths through its empty space
// ---------------------------------------------------------------------------------------------------------------------

struct Rect {
	float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
	Rect() {}
	Rect(float x_, float y_, float w_, float h_) : x(x_), y(y_), w(w_), h(h_) {}
	bool overlaps(float x0, float y0, float x1, float y1) const { return x0 < x + w && x1 > x && y0 < y + h && y1 > y; }
};

struct World {
	std::vector<Rect> modules;      // module boxes, rack px
	int c0 = 0, c1 = 0, r0 = 0, r1 = 0;   // grid bounds (inclusive), a margin around the modules
	std::vector<int> owner;         // per cell: index of the module in it, or -1

	void build() {
		if (modules.empty()) { c0 = c1 = r0 = r1 = 0; owner.assign(1, -1); return; }
		float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
		for (const Rect& m : modules) { x0 = std::min(x0, m.x); y0 = std::min(y0, m.y); x1 = std::max(x1, m.x + m.w); y1 = std::max(y1, m.y + m.h); }
		c0 = (int) std::floor(x0 / HP) - 3; c1 = (int) std::ceil(x1 / HP) + 2;
		r0 = (int) std::floor(y0 / ROW) - 1; r1 = (int) std::ceil(y1 / ROW);
		owner.assign((size_t) ((c1 - c0 + 1) * (r1 - r0 + 1)), -1);
		for (size_t i = 0; i < modules.size(); i++) {
			const Rect& m = modules[i];
			const int ca = (int) std::floor(m.x / HP + 0.01f), cb = (int) std::ceil((m.x + m.w) / HP - 0.01f) - 1;
			const int ra = (int) std::floor(m.y / ROW + 0.01f), rb = (int) std::ceil((m.y + m.h) / ROW - 0.01f) - 1;
			for (int r = ra; r <= rb; r++) for (int c = ca; c <= cb; c++) if (inside(c, r)) owner[index(c, r)] = (int) i;
		}
	}
	bool inside(int c, int r) const { return c >= c0 && c <= c1 && r >= r0 && r <= r1; }
	size_t index(int c, int r) const { return (size_t) ((r - r0) * (c1 - c0 + 1) + (c - c0)); }
	int moduleAt(int c, int r) const { return inside(c, r) ? owner[index(c, r)] : -1; }
	bool occupied(int c, int r) const { return moduleAt(c, r) >= 0; }
	/// Empty cell: he can stand there, on the rail at its bottom (or on the module below, if there is one).
	bool floor(int c, int r) const { return inside(c, r) && !occupied(c, r); }
	/// Empty cell with a module below: standing on top of that module.
	bool onModule(int c, int r) const { return floor(c, r) && occupied(c, r + 1); }
	/// Feet position when standing on floor cell (c, r): middle of the cell, on the row boundary.
	static V2 feet(int c, int r) { return V2((c + 0.5f) * HP, (r + 1) * ROW); }
	/// Is this box behind a module by more than 3 px? A head edge slipping a pixel or two behind a module's side (in a
	/// 1 HP gap, turning around) just looks like peeking; a module moved over him hides far more than 3 px.
	bool covered(float x0, float y0, float x1, float y1) const {
		const float m3 = 3.0f;
		for (const Rect& m : modules) if (m.overlaps(x0 + m3, y0 + m3, x1 - m3, y1 - m3)) return true;
		return false;
	}
};

/// One leg of a path: walk along a floor, or climb along a module's side.
struct Leg {
	enum Kind { WALK, CLIMB_UP, CLIMB_DOWN } kind = WALK;
	int toC = 0, toR = 0;     // floor cell reached
	float wallX = 0.0f;       // climbs: x of the module side climbed
	float side = 1.0f;        // climbs: +1 the wall is to his right, -1 to his left
	float fromY = 0.0f, toY = 0.0f;   // climbs: feet y at start and end
};

struct Node { int c, r; };

/// Moves from cell (c, r) to other cells. See WHERE HE CAN BE at the top.
static inline void moves(const World& w, int c, int r, std::vector<Leg>& out) {
	out.clear();
	for (int d = -1; d <= 1; d += 2) {
		const float wallX = (d > 0) ? (c + 1) * HP : c * HP;   // the boundary between his column and the next
		// walk
		if (w.floor(c + d, r)) { Leg l; l.kind = Leg::WALK; l.toC = c + d; l.toR = r; out.push_back(l); }
		// up the side of a module beside him: onto its top, or onto the rail above in his own column
		if (w.occupied(c + d, r) && w.floor(c, r - 1)) {
			Leg l; l.kind = Leg::CLIMB_UP; l.wallX = wallX; l.side = (float) d; l.fromY = (r + 1) * ROW; l.toY = r * ROW;
			if (w.floor(c + d, r - 1)) { l.toC = c + d; l.toR = r - 1; out.push_back(l); }
			l.toC = c; l.toR = r - 1; out.push_back(l);
		}
		// down the side of the module he stands on, into the empty column beside it
		if (w.occupied(c, r + 1) && w.floor(c + d, r) && w.floor(c + d, r + 1)) {
			Leg l; l.kind = Leg::CLIMB_DOWN; l.wallX = wallX; l.side = (float) -d; l.fromY = (r + 1) * ROW; l.toY = (r + 2) * ROW;
			l.toC = c + d; l.toR = r + 1; out.push_back(l);
		}
		// down the side of a module beside him in the row below, staying in his column
		if (w.floor(c, r + 1) && w.occupied(c + d, r + 1)) {
			Leg l; l.kind = Leg::CLIMB_DOWN; l.wallX = wallX; l.side = (float) d; l.fromY = (r + 1) * ROW; l.toY = (r + 2) * ROW;
			l.toC = c; l.toR = r + 1; out.push_back(l);
		}
	}
}

/// Shortest path (in px travelled) from floor (c, r) to every reachable floor. Fills dist and the leg used to arrive.
struct PathMap {
	std::vector<float> dist;
	std::vector<Leg> via;
	std::vector<int> from;    // index of the previous cell, -1 at the start
};

static inline float legCost(const Leg& l, int fromC) {
	if (l.kind == Leg::WALK) return HP;
	return std::fabs(l.toY - l.fromY) * 2.0f + HP * std::abs(l.toC - fromC);  // climbing is slower than walking
}

static inline void paths(const World& w, int sc, int sr, PathMap& pm) {
	const size_t n = w.owner.size();
	pm.dist.assign(n, 1e30f); pm.via.assign(n, Leg()); pm.from.assign(n, -1);
	if (!w.floor(sc, sr)) return;
	// Dijkstra with a priority queue: big patches have a few thousand cells
	typedef std::pair<float, size_t> Item;
	std::priority_queue<Item, std::vector<Item>, std::greater<Item> > queue;
	std::vector<char> done(n, 0);
	pm.dist[w.index(sc, sr)] = 0.0f;
	queue.push(Item(0.0f, w.index(sc, sr)));
	std::vector<Leg> legs;
	while (!queue.empty()) {
		const size_t best = queue.top().second; const float bd = queue.top().first;
		queue.pop();
		if (done[best]) continue;
		done[best] = 1;
		const int c = (int) (best % (size_t) (w.c1 - w.c0 + 1)) + w.c0, r = (int) (best / (size_t) (w.c1 - w.c0 + 1)) + w.r0;
		moves(w, c, r, legs);
		for (const Leg& l : legs) {
			const size_t j = w.index(l.toC, l.toR);
			const float nd = bd + legCost(l, c);
			if (nd < pm.dist[j]) { pm.dist[j] = nd; pm.via[j] = l; pm.from[j] = (int) best; queue.push(Item(nd, j)); }
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The figure's behaviour
// ---------------------------------------------------------------------------------------------------------------------

/// Small random generator, so each figure has its own and tests can repeat.
struct Random {
	uint32_t s = 0x9e3779b9u;
	void seed(uint32_t v) { s = v ? v : 0x9e3779b9u; }
	float uniform() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) * (1.0f / 16777216.0f); }
};

struct Figure {
	enum State { HIDDEN, POP, IDLE, MOVING, LISTEN, SHRUG, TAP, WAVE };
	State state = HIDDEN;
	float stateTime = 0.0f, stateLength = 0.6f;
	int c = 0, r = 0;            // floor cell he stands on (when not moving)
	V2 root;                     // where his lowest foot is
	float facing = 1.0f;
	float walkPhase = 0.0f, climbPhase = 0.0f;
	std::vector<Leg> path;       // legs still to go
	size_t legIndex = 0;
	float legProgress = 0.0f;    // px done of the current leg
	int stage = 0;               // climbs: 0 = to the wall, 1 = up/down, 2 = step off
	enum Goal { G_IDLE = 0, G_LISTEN = 1, G_TAP = 2, G_WAVE = 3 } goal = G_IDLE;
	int listenModule = -1;       // index into World::modules while listening
	float listenFacing = 1.0f;
	float heard = 0.0f;          // the most activity heard during this listen
	Random rnd;
	Pose pose;
	Rig rig;
	bool visible = false;
	bool leaveFar = false;       // the next pop up is to leave a small pocket

	// speeds, px per second
	float walkSpeed = 30.0f;
	float climbSpeed = 90.0f;     // a 380 px row in about 4 s

	/// activity(i) gives 0..1 for how busy module i's outputs are (the Rack side measures it).
	template <typename Activity>
	void update(const World& w, float dt, Activity activity) {
		dt = std::min(std::max(dt, 0.0f), 0.1f);
		stateTime += dt;
		switch (state) {
			case HIDDEN:
				visible = false;
				if (stateTime >= stateLength) { popSomewhere(w, leaveFar); leaveFar = false; }
				break;
			case POP:
				pose = clip::pop(stateTime / stateLength);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case IDLE:
				pose = clip::idle(stateTime);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case TAP:
				pose = clip::tap(stateTime);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case WAVE:
				pose = clip::wave(stateTime);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case LISTEN: {
				const int target = w.moduleAt(c + (int) listenFacing, r);
				if (!standingValid(w, false) || target < 0) { hide(); break; }
				const float a = activity(target);
				heard = std::max(heard, a);
				pose = clip::listen(stateTime, listenFacing, a);
				// Stand so the chest piece touches the module's side
				placeForListen();
				if (stateTime >= stateLength) {
					V2 spot;
					if (heard <= 0.02f && frontSpot(w, spot)) { root = spot; setState(SHRUG, 1.0f); }
					else chooseGoal(w);
				}
			} break;
			case SHRUG:
				pose = clip::shrug(stateTime / stateLength);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case MOVING:
				move(w, dt);
				break;
		}
		if (state != HIDDEN) {
			rig = solve(pose, root);
			float x0, y0, x1, y1;
			rig.core(x0, y0, x1, y1);
			visible = true;
			if (w.covered(x0, y0, x1, y1)) hide();
		}
	}

	void setState(State s, float length) { state = s; stateTime = 0.0f; stateLength = length; }
	void hide() { setState(HIDDEN, 0.6f); visible = false; path.clear(); }

	/// Front-view activities need two floor cells side by side (he is 2 HP wide from the front); he stands on their
	/// shared edge, root.x. Side-view needs the one he stands in.
	bool standingValid(const World& w, bool front) const {
		if (!front) return w.floor(c, r);
		const int left = (int) std::floor(root.x / HP + 0.5f) - 1;
		return w.floor(left, r) && w.floor(left + 1, r);
	}

	/// Where to stand facing us after being at cell (c, r): on its right edge if the cell to the right is a floor too,
	/// else its left edge. Returns false if neither.
	bool frontSpot(const World& w, V2& out) const {
		if (w.floor(c + 1, r)) { out = World::feet(c, r) + V2(HP * 0.5f, 0.0f); return true; }
		if (w.floor(c - 1, r)) { out = World::feet(c, r) - V2(HP * 0.5f, 0.0f); return true; }
		return false;
	}

	void placeForListen() {
		// The chest piece in his hand is his frontmost point: place him so it just touches the module's side
		const Rig test = solve(pose, V2(0.0f, 0.0f));
		const float reach = test.frontReach(0.0f);
		const float wallX = (listenFacing > 0.0f) ? (c + 1) * HP : c * HP;
		root = V2(wallX - listenFacing * (reach + 0.3f), (r + 1) * ROW);
	}

	/// How many cells he can reach from (c, r).
	static int regionSize(const World& w, int cc, int rr) {
		PathMap pm; paths(w, cc, rr, pm);
		int n = 0;
		for (float d : pm.dist) if (d < 1e29f) n++;
		return n;
	}

	/// Pops up near where he was, at a place where he can stand facing us (two empty cells side by side), preferring
	/// a place with room to roam. far: rather somewhere else entirely (leaving a small pocket).
	void popSomewhere(const World& w, bool far = false) {
		const int sc = (int) std::floor(root.x / HP), sr = (int) std::floor((root.y - 1.0f) / ROW);
		struct Spot { int c, r; float d; };
		std::vector<Spot> spots;
		for (int rr = w.r0; rr <= w.r1; rr++) for (int cc = w.c0; cc < w.c1; cc++) {
			if (!w.floor(cc, rr) || !w.floor(cc + 1, rr)) continue;
			const float dx = (cc - sc) * HP, dy = (rr - sr) * ROW * 0.3f;   // rather a near row than far along
			float d = dx * dx + dy * dy + rnd.uniform() * 400.0f;
			if (far) d = rnd.uniform();                                   // anywhere
			spots.push_back({cc, rr, d});
		}
		if (spots.empty()) { setState(HIDDEN, 1.0f); return; }  // nowhere to stand: try again later
		std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.d < b.d; });
		size_t chosen = 0;
		for (size_t i = 0; i < spots.size() && i < 10; i++) {
			if (far && spots[i].c == c && spots[i].r == r) continue;
			if (regionSize(w, spots[i].c, spots[i].r) >= 12) { chosen = i; break; }
		}
		c = spots[chosen].c; r = spots[chosen].r;
		root = World::feet(c, r) + V2(HP * 0.5f, 0.0f);
		setState(POP, 0.6f);
		pose = clip::pop(0.0f);
	}

	/// Picks something to do somewhere reachable: first the kind, then the place, nearer places more often.
	void chooseGoal(const World& w) {
		PathMap pm;
		paths(w, c, r, pm);
		struct Cand { int c, r; float cost; float facing; };
		std::vector<Cand> byKind[4];   // G_IDLE, G_LISTEN, G_TAP, G_WAVE
		for (int rr = w.r0; rr <= w.r1; rr++) for (int cc = w.c0; cc <= w.c1; cc++) {
			if (!w.floor(cc, rr)) continue;
			const float d = pm.dist[w.index(cc, rr)];
			if (d >= 1e29f) continue;
			for (int side = -1; side <= 1; side += 2) if (w.occupied(cc + side, rr)) byKind[G_LISTEN].push_back({cc, rr, d, (float) side});
			if (w.floor(cc + 1, rr)) {
				byKind[G_IDLE].push_back({cc, rr, d, 1.0f});
				if (w.onModule(cc, rr) && w.onModule(cc + 1, rr)) byKind[G_TAP].push_back({cc, rr, d, 1.0f});
				if (w.occupied(cc, rr - 1) || w.occupied(cc + 1, rr - 1)) byKind[G_WAVE].push_back({cc, rr, d, 1.0f});
			}
		}
		// A small pocket: now and then leave it by popping up somewhere bigger
		int reachable = 0;
		for (float d : pm.dist) if (d < 1e29f) reachable++;
		if (reachable < 12 && rnd.uniform() < 0.3f) { hide(); leaveFar = true; return; }
		const float kindShare[4] = {0.15f, 0.40f, 0.25f, 0.20f};
		float total = 0.0f;
		for (int k = 0; k < 4; k++) if (!byKind[k].empty()) total += kindShare[k];
		if (total <= 0.0f) { setState(IDLE, 2.0f); return; }
		float pick = rnd.uniform() * total;
		int kind = 0;
		for (int k = 0; k < 4; k++) { if (byKind[k].empty()) continue; kind = k; pick -= kindShare[k]; if (pick <= 0.0f) break; }
		const std::vector<Cand>& cands = byKind[kind];
		float wsum = 0.0f;
		std::vector<float> weight(cands.size());
		for (size_t i = 0; i < cands.size(); i++) { weight[i] = 1.0f / (1.0f + cands[i].cost / 150.0f); wsum += weight[i]; }
		float p = rnd.uniform() * wsum;
		size_t chosen = cands.size() - 1;
		for (size_t i = 0; i < cands.size(); i++) { p -= weight[i]; if (p <= 0.0f) { chosen = i; break; } }
		const Cand& t = cands[chosen];
		goal = (Goal) kind; listenFacing = t.facing;
		// Build the path back from the target
		path.clear();
		int at = (int) w.index(t.c, t.r);
		const int start = (int) w.index(c, r);
		while (at != start && at >= 0) { path.push_back(pm.via[(size_t) at]); at = pm.from[(size_t) at]; }
		std::reverse(path.begin(), path.end());
		legIndex = 0; legProgress = 0.0f; stage = 0;
		if (path.empty()) arrive(w); else setState(MOVING, 1e9f);
	}

	void arrive(const World& w) {
		switch (goal) {
			case G_LISTEN:
				heard = 0.0f;
				listenModule = w.moduleAt(c + (int) listenFacing, r);
				setState(LISTEN, 3.0f + 3.0f * rnd.uniform());
				break;
			case G_TAP: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(TAP, 2.0f + 2.0f * rnd.uniform()); break;
			case G_WAVE: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(WAVE, 2.0f + 1.5f * rnd.uniform()); break;
			default: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(IDLE, 1.5f + 2.0f * rnd.uniform()); break;
		}
	}

	/// Follows the path, leg by leg. Checks each leg against the world as it is now; if the rack changed under him, he
	/// replans from where he stands, or hides if he is mid-climb.
	void move(const World& w, float dt) {
		if (legIndex >= path.size()) { arrive(w); return; }
		const Leg& l = path[legIndex];
		if (!w.floor(l.toC, l.toR)) {
			if (stage == 0 && w.floor(c, r)) chooseGoal(w); else hide();
			return;
		}
		if (l.kind == Leg::WALK) {
			const float targetX = World::feet(l.toC, l.toR).x;
			facing = (targetX > root.x) ? 1.0f : -1.0f;
			const float step = walkSpeed * dt;
			walkPhase += step / 22.0f;   // one stride per 22 px
			walkPhase -= std::floor(walkPhase);
			if (std::fabs(targetX - root.x) <= step) { root.x = targetX; c = l.toC; r = l.toR; nextLeg(); }
			else root.x += facing * step;
			root.y = (r + 1) * ROW;
			pose = clip::walk(walkPhase, facing);
			return;
		}
		// Climbs: 0 = walk to the wall, 1 = climb, 2 = step onto the floor reached
		// Root this far from the wall while climbing: his frontmost point (hands, knees) reaches it at most
		static const float bodyOff = climbReach() + 0.3f;
		if (stage == 0) {
			const float targetX = l.wallX - l.side * bodyOff;
			facing = l.side;
			const float step = walkSpeed * dt;
			walkPhase += step / 22.0f; walkPhase -= std::floor(walkPhase);
			if (std::fabs(targetX - root.x) <= step) { root.x = targetX; stage = 1; }
			else root.x += ((targetX > root.x) ? 1.0f : -1.0f) * step;
			pose = clip::walk(walkPhase, (targetX >= root.x) ? 1.0f : -1.0f);
			return;
		}
		if (stage == 1) {
			facing = l.side;
			const float dir = (l.toY < l.fromY) ? -1.0f : 1.0f;
			const float step = climbSpeed * dt;
			climbPhase += step / 18.0f; climbPhase -= std::floor(climbPhase);
			root.x = l.wallX - l.side * bodyOff;
			root.y += dir * step;
			if ((dir < 0.0f && root.y <= l.toY) || (dir > 0.0f && root.y >= l.toY)) { root.y = l.toY; stage = 2; }
			pose = clip::climb(climbPhase, facing);
			return;
		}
		// stage 2: step from the wall onto the middle of the floor cell reached
		const float targetX = World::feet(l.toC, l.toR).x;
		facing = (targetX > root.x) ? 1.0f : -1.0f;
		const float step = walkSpeed * dt;
		walkPhase += step / 22.0f; walkPhase -= std::floor(walkPhase);
		root.y = (l.toR + 1) * ROW;
		if (std::fabs(targetX - root.x) <= step) { root.x = targetX; c = l.toC; r = l.toR; nextLeg(); }
		else root.x += facing * step;
		pose = clip::walk(walkPhase, facing);
	}

	void nextLeg() { legIndex++; legProgress = 0.0f; stage = 0; }

	/// The furthest his drawing reaches forward over a whole climb cycle.
	static float climbReach() {
		float m = 0.0f;
		for (int i = 0; i < 64; i++) m = std::max(m, solve(clip::climb(i / 64.0f, 1.0f), V2(0.0f, 0.0f)).frontReach(0.0f));
		return m;
	}
};

} // namespace autinn_figure
