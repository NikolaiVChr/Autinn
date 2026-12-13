#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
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
// The grid the figures live on, in their own px. At normal size that is the rack itself: a cell is 1 HP (15 px) and a
// row Rack's 380 px. At double size they live in the rack shrunk to half (Nissen.cpp builds the World from module
// boxes halved): a cell is then 2 HP of the rack, a row 190 px, and what they draw is scaled up 2 x on its way to the
// screen. So all the figure code stays in cells of HP px either way; only the row height changes.
static const float HP = 15.0f;          // a cell's width
static const float RACK_ROW = 380.0f;   // Rack: one row in px
// A row in the figures' px. Not a constant: setSize sets it. One value for all figures, as all Nissens in a patch
// share the size.
static float rowPx = RACK_ROW;
static inline void setSize(int size) { rowPx = RACK_ROW / (float) std::max(1, size); }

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
	float lift = 0.0f;     // px off the rail: jumping on the spot (pogo, the lasso hops)
	float shift = 0.0f;    // px sideways, + to the right: his weight going over (the Cossack, away from the kick)
	float scale = 1.0f;    // whole figure, for popping up
	bool stethoscope = false;
	bool baton = false;    // conducting: a baton in his right hand (arm 0)
	float batonAngle = 0.0f;   // its direction from straight up, + towards screen right
	bool sticks = false;   // air drumming: a drumstick in each hand
	float stickAngle[2] = {0.0f, 0.0f};   // front view, from straight down, + outwards for that arm
	float glow = 0.0f;     // 0..1: glowing green after a Rad
	// Juggling: throws so far (one per throw, hands taking turns), -1 when not; no throws from juggleStop on, and the
	// ball thrown just before it is missed (it drops to the rail)
	float juggle = -1.0f, juggleStop = 1e9f;
	// Fishing, side view: a rod in the near hand at rodAngle (from straight up, + forward), its line hanging line px
	// from the tip with a float, or a fish on it (fish >= 0: its wriggle clock); fishFall >= 0: a fish let go, px fallen
	bool rod = false;
	float rodAngle = 0.0f, line = 0.0f, fish = -1.0f, fishFall = -1.0f;
	// The missed juggling ball: once it has stopped, where it lies, from his root; then in hand ballGrab (-1: not)
	bool ballDown = false;
	V2 ballRest;
	int ballGrab = -1;
	// Reading, sitting: a book in his hands, book = seconds since a page began to turn (-1: no book)
	float book = -1.0f;
	// Selfie: a phone in his raised hand (screen right), its flash 0..1
	bool phone = false;
	float flash = 0.0f;
	// Playing catch: the ball where it is, in rack px (the leader of the two draws it)
	bool catchBall = false;
	V2 catchAt;
	float zzz = -1.0f;     // asleep: seconds since he fell asleep, for the Zs rising from his head; < 0 awake
	// Going up to the rail above: his ladder, from the middle of its foot to the middle of its top, in rack px
	bool ladder = false;
	V2 ladderFoot, ladderTop;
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
	bool baton = false;
	float batonAngle = 0.0f;
	float zzz = -1.0f;
	bool sticks = false;
	float stickAngle[2] = {0.0f, 0.0f};
	float glow = 0.0f;
	float juggle = -1.0f, juggleStop = 1e9f;
	bool rod = false;
	float rodAngle = 0.0f, line = 0.0f, fish = -1.0f, fishFall = -1.0f;
	bool ballDown = false;
	V2 ballRest;
	int ballGrab = -1;
	float book = -1.0f;
	bool phone = false;
	float flash = 0.0f;
	bool catchBall = false;
	V2 catchAt;
	bool ladder = false;
	V2 ladderFoot, ladderTop;
	float skin[3] = {0.92f, 0.92f, 0.92f};   // skin colour (skin::tones()); the Rack side sets it on a copy to draw
	float lineHalf = 1.3f;    // half the drawn line width, for size checks
	// Follow-through, for characters that want it (set by Figure from how the body moves): hair swings behind the
	// head (radians, + towards screen right) and a skirt flares (0..1).
	float hairSwing = 0.0f;
	float skirtFlare = 0.0f;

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
/// The baton's tip: 7 px from his right hand, in the direction the pose gives (the baton does the beating; his arms
/// stay up and nearly still).
static inline V2 batonTip(const Rig& r) {
	return r.hand[0] + V2(std::sin(r.batonAngle), -std::cos(r.batonAngle)) * (7.0f * r.scale);
}

/// A drumstick's tip: 6 px on from the hand, along the forearm tipped down a little (towards the drum).
static inline V2 stickTip(const Rig& r, int i) {
	// Its own angle, turning at the wrist: following the forearm, the raised stick crossed his face
	const float out = (r.shoulder[i].x < r.neck.x) ? -1.0f : 1.0f;
	return r.hand[i] + V2(out * std::sin(r.stickAngle[i]), std::cos(r.stickAngle[i])) * (6.0f * r.scale);
}

static inline Rig solve(const Pose& p, V2 root, const Dims& d = Dims()) {
	Rig r;
	r.view = p.view; r.facing = p.facing; r.scale = p.scale; r.stethoscope = p.stethoscope; r.baton = p.baton; r.batonAngle = p.batonAngle; r.zzz = p.zzz; r.sticks = p.sticks; r.glow = p.glow; r.stickAngle[0] = p.stickAngle[0]; r.stickAngle[1] = p.stickAngle[1];
	r.juggle = p.juggle; r.juggleStop = p.juggleStop;
	r.rod = p.rod; r.rodAngle = p.rodAngle; r.line = p.line; r.fish = p.fish; r.fishFall = p.fishFall;
	r.ballDown = p.ballDown; r.ballRest = p.ballRest; r.ballGrab = p.ballGrab;
	r.book = p.book; r.phone = p.phone; r.flash = p.flash; r.catchBall = p.catchBall; r.catchAt = p.catchAt;
	r.ladder = p.ladder; r.ladderFoot = p.ladderFoot; r.ladderTop = p.ladderTop;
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
	const V2 shift = V2(root.x + p.shift * s, root.y - lowest - p.lift * s);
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
/// Character keys, saved in patches: never change the text. Named once here, so a typo is a compile error.
namespace keys {
static const char* const STICKMAN = "stickman";
static const char* const DANCER = "dancer";
static const char* const DISCO = "disco";
static const char* const LABCOAT = "labcoat";
static const char* const NISSE = "nisse";
static const char* const GOTH = "goth";
}

/// Skin colours, chosen per module in the menu.
/// The keys are saved in patches: never change one.
namespace skin {
struct Tone { const char* key; const char* label; float r, g, b; };
static const char* const WHITE = "white";
static inline const std::vector<Tone>& tones() {
	static const std::vector<Tone> list = {
		{WHITE, "Chalk white", 0.92f, 0.92f, 0.92f},
		{"light", "Light", 0.98f, 0.85f, 0.74f},
		{"medium_light", "Medium light", 0.90f, 0.72f, 0.56f},
		{"medium", "Medium", 0.78f, 0.57f, 0.40f},
		{"medium_dark", "Medium dark", 0.60f, 0.41f, 0.27f},
		{"dark", "Dark", 0.45f, 0.30f, 0.20f},
	};
	return list;
}
/// The tone with this key; chalk white for an unknown one.
static inline const Tone& byKey(const char* key) {
	for (const Tone& t : tones()) if (std::strcmp(t.key, key) == 0) return t;
	return tones()[0];
}
}

struct Character {
	virtual ~Character() {}
	virtual const char* key() const = 0;   // saved in patches, never change it
	virtual const char* label() const = 0; // shown in the menu
	virtual void draw(Pen& pen, const Rig& r) const = 0;
	/// How far the drawing can reach outside Rig::bounds (hair, clothes), px at scale 1.
	virtual float margin() const { return 0.0f; }
};

/// A conductor's baton in his right hand (arm 0): gold with a dark outline and a white tip. Cream and thin (0.7 px),
/// it was hard to see on a dark rack, and vanished where it crossed his white head.
static inline void drawBaton(Pen& pen, const Rig& r) {
	const float s = r.scale;
	const V2 tip = batonTip(r);
	pen.beginPath(); pen.moveTo(r.hand[0]); pen.lineTo(tip);
	pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(2.2f * s); pen.stroke();
	pen.strokeColor(1.0f, 0.85f, 0.25f, 1.0f); pen.strokeWidth(1.2f * s); pen.stroke();
	pen.beginPath(); pen.circle(tip, 0.8f * s); pen.fillColor(1.0f, 1.0f, 1.0f, 1.0f); pen.fill();
}

/// Drumsticks in both hands: wood coloured with a dark outline.
static inline void drawSticks(Pen& pen, const Rig& r) {
	const float s = r.scale;
	for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 2; i++) {
		pen.beginPath(); pen.moveTo(r.hand[i]); pen.lineTo(stickTip(r, i));
		if (pass == 0) { pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(1.8f * s); }
		else { pen.strokeColor(0.85f, 0.68f, 0.42f, 1.0f); pen.strokeWidth(0.8f * s); }
		pen.stroke();
	}
}

// ---- Juggling balls ----
static const int CATCH_MOST = 10;         // tosses in a game at most
static const float CATCH_TOSS = 1.4f;     // seconds per toss when playing catch: wind up 0.45, flight 0.7, settle
static const float JUGGLE_FLIGHT = 2.2f;   // throws a ball is in the air (of the 3 between its own throws)
static const float JUGGLE_HEIGHT = 19.0f;  // px above the hands at the top: over his head (at 13 they hid his face)
/// Where ball k is (0..2), from the throw count: ball k is thrown at throws k, k + 3, ... from hand (throw % 2) to the
/// other one, and waits in that hand from landing until its next throw. Hands are the rig's, so the balls follow them.
static inline V2 ballAt(const Rig& r, int k) {
	const float u = std::min(r.juggle, std::max(0.0f, r.juggleStop - 1.0f) + JUGGLE_FLIGHT + 5.0f);
	const float lastAllowed = std::min(u, r.juggleStop - 1.0f);
	const V2 up(0.0f, -1.3f * r.scale);   // resting on the hand
	if (lastAllowed < (float) k) return r.hand[k % 2] + up;   // not thrown yet
	const int n = k + 3 * (int) std::floor((lastAllowed - (float) k) / 3.0f);   // its last throw
	const V2 from = r.hand[n % 2] + up, to = r.hand[1 - n % 2] + up;
	const float s = (u - (float) n) / JUGGLE_FLIGHT;
	const float H = JUGGLE_HEIGHT * r.scale;
	auto arc = [&](float q) { return V2(from.x + (to.x - from.x) * q, from.y + (to.y - from.y) * q - 4.0f * H * q * (1.0f - q)); };
	const bool dropped = (float) n + 1.0f >= r.juggleStop;
	if (dropped && r.ballGrab >= 0) return r.hand[r.ballGrab] + V2(0.0f, 1.2f * r.scale);   // picked up: held from above
	if (dropped && r.ballDown) return V2(r.pelvis.x, std::max(r.foot[0].y, r.foot[1].y)) + r.ballRest;   // lying still
	if (s <= 1.0f) return arc(s);
	if (!dropped) return to;
	// Missed: it goes on down past his hand to the rail (the lowest foot), and bounces once
	const float floorY = std::max(r.foot[0].y, r.foot[1].y) - 1.3f * r.scale;
	const float A = 4.0f * H, B = (to.y - from.y) - 4.0f * H, C = from.y - floorY;
	const float hit = (-B + std::sqrt(std::max(0.0f, B * B - 4.0f * A * C))) / (2.0f * A);
	if (s < hit) return arc(s);
	const V2 at = arc(hit);
	const float b = (s - hit) / 0.6f;
	const float drift = (to.x - from.x) * 0.15f * std::min(1.0f, b);
	return V2(at.x + drift, at.y - ((b < 1.0f) ? 3.0f * r.scale * 4.0f * b * (1.0f - b) : 0.0f));
}
static inline void drawBalls(Pen& pen, const Rig& r) {
	static const float COLOURS[3][3] = {{0.95f, 0.25f, 0.20f}, {1.0f, 0.85f, 0.20f}, {0.25f, 0.55f, 1.0f}};
	for (int k = 0; k < 3; k++) {
		pen.beginPath(); pen.circle(ballAt(r, k), 1.3f * r.scale);
		pen.fillColor(COLOURS[k][0], COLOURS[k][1], COLOURS[k][2], 1.0f); pen.fill();
		pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(0.6f * r.scale); pen.stroke();
	}
}

// ---- Fishing ----
static const float ROD_LENGTH = 10.0f;
static inline V2 rodTip(const Rig& r) {
	return r.hand[0] + V2(r.facing * std::sin(r.rodAngle), -std::cos(r.rodAngle)) * (ROD_LENGTH * r.scale);
}
/// A small fish, nose up on the line or tumbling as it falls: an orange body and a tail that flaps.
static inline void drawFish(Pen& pen, V2 nose, float wriggle, float alpha, float s) {
	const float a = 0.5f * std::sin(14.0f * wriggle);   // swings side to side
	const V2 d(std::sin(a), std::cos(a));               // nose to tail
	const V2 n(d.y, -d.x);
	const V2 tail = nose + d * (4.0f * s);
	pen.beginPath(); pen.moveTo(nose); pen.quadTo(nose + d * (2.0f * s) + n * (1.4f * s), tail); pen.quadTo(nose + d * (2.0f * s) - n * (1.4f * s), nose);
	pen.fillColor(1.0f, 0.55f, 0.15f, alpha); pen.fill();
	pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f * alpha); pen.strokeWidth(0.5f * s); pen.stroke();
	pen.beginPath(); pen.moveTo(tail); pen.lineTo(tail + d * (1.6f * s) + n * (1.2f * s)); pen.lineTo(tail + d * (1.6f * s) - n * (1.2f * s)); pen.lineTo(tail);
	pen.fillColor(1.0f, 0.55f, 0.15f, alpha); pen.fill();
	pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f * alpha); pen.strokeWidth(0.5f * s); pen.stroke();
}
static inline void drawRod(Pen& pen, const Rig& r) {
	const float s = r.scale;
	const V2 tip = rodTip(r), end = tip + V2(0.0f, r.line);
	for (int pass = 0; pass < 2; pass++) {   // rod: dark outline, brown
		pen.beginPath(); pen.moveTo(r.hand[0]); pen.lineTo(tip);
		if (pass == 0) { pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(1.6f * s); }
		else { pen.strokeColor(0.62f, 0.42f, 0.22f, 1.0f); pen.strokeWidth(0.7f * s); }
		pen.stroke();
	}
	if (r.line > 0.3f) {   // line: thin and light, as on the dark rack it must show
		pen.beginPath(); pen.moveTo(tip); pen.lineTo(end);
		pen.strokeColor(0.85f, 0.85f, 0.85f, 0.8f); pen.strokeWidth(0.35f * s); pen.stroke();
		if (r.fish >= 0.0f) drawFish(pen, end, r.fish, 1.0f, s);
		else {   // the float: red over white
			pen.beginPath(); pen.circle(end, 1.1f * s); pen.fillColor(0.95f, 0.95f, 0.95f, 1.0f); pen.fill();
			pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(0.5f * s); pen.stroke();
			pen.beginPath(); pen.moveTo(end + V2(-1.1f * s, 0.0f)); pen.quadTo(end + V2(0.0f, -1.9f * s), end + V2(1.1f * s, 0.0f)); pen.lineTo(end + V2(-1.1f * s, 0.0f));
			pen.fillColor(0.9f, 0.15f, 0.15f, 1.0f); pen.fill();
		}
	}
	if (r.fishFall >= 0.0f) drawFish(pen, tip + V2(0.0f, 7.0f * s + r.fishFall), r.fishFall * 0.05f, std::max(0.0f, 1.0f - r.fishFall / 60.0f), s);
}

/// After a Rad his white turns radioactive green (glow 0..1). A tint rather than a halo: a halo 0.7 px outside the
/// outline made the dancer's walk 15.8 px wide from the side.
static inline void glowTint(float glow, float& r, float& g, float& b) {
	const float k = 0.8f * std::max(0.0f, std::min(1.0f, glow));
	r += (0.50f - r) * k; g += (1.00f - g) * k; b += (0.35f - b) * k;
}

/// Asleep: three Zs rising from his head, one after another, growing and fading. Each takes 3 s to rise 16 px.
static inline void drawZzz(Pen& pen, const Rig& r) {
	const float s = r.scale;
	for (int i = 0; i < 3; i++) {
		const float k = std::fmod(r.zzz / 3.0f + i / 3.0f, 1.0f);   // 0..1 along its way up
		const float size = (1.2f + 1.3f * k) * s;
		const float alpha = std::sin(PI_F * k);
		const V2 c = r.headCentre + V2((5.0f + 6.0f * k) * s, (-6.0f - 16.0f * k) * s);
		for (int pass = 0; pass < 2; pass++) {
			pen.beginPath();
			pen.moveTo(c + V2(-size, -size)); pen.lineTo(c + V2(size, -size)); pen.lineTo(c + V2(-size, size)); pen.lineTo(c + V2(size, size));
			if (pass == 0) { pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f * alpha); pen.strokeWidth(1.6f * s); }
			else { pen.strokeColor(0.92f, 0.92f, 0.92f, alpha); pen.strokeWidth(0.7f * s); }
			pen.stroke();
		}
	}
}

// ---- Book, phone, a ball to play catch with ----
/// An open book held in both hands, facing him (we see its cover's back and the page edges); a page turning over
/// for the first 0.5 s of r.book.
static inline void drawBook(Pen& pen, const Rig& r) {
	const float s = r.scale;
	const V2 m = (r.hand[0] + r.hand[1]) * 0.5f + V2(0.0f, -1.2f * s);   // the spine, between his hands
	const V2 L = m + V2(-3.4f * s, -0.9f * s), R = m + V2(3.4f * s, -0.9f * s), dn(0.0f, 3.6f * s);
	pen.beginPath(); pen.moveTo(m); pen.lineTo(L); pen.lineTo(L + dn); pen.lineTo(m + dn); pen.lineTo(R + dn); pen.lineTo(R); pen.lineTo(m);
	pen.fillColor(0.20f, 0.35f, 0.75f, 1.0f); pen.fill();   // blue covers
	pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(0.6f * s); pen.stroke();
	pen.beginPath(); pen.moveTo(m + V2(0.0f, -0.4f * s)); pen.lineTo(L + V2(0.6f * s, -0.4f * s)); pen.moveTo(m + V2(0.0f, -0.4f * s)); pen.lineTo(R + V2(-0.6f * s, -0.4f * s));
	pen.strokeColor(0.97f, 0.95f, 0.88f, 1.0f); pen.strokeWidth(0.7f * s); pen.stroke();   // page edges
	if (r.book >= 0.0f && r.book < 0.5f) {   // a page lifts on the right, over the top, down on the left
		const float a = PI_F * r.book / 0.5f;
		const V2 tip = m + V2(3.0f * s * std::cos(a), -0.4f * s - 3.0f * s * std::sin(a));
		pen.beginPath(); pen.moveTo(m + V2(0.0f, -0.4f * s)); pen.lineTo(tip);
		pen.strokeColor(0.97f, 0.95f, 0.88f, 1.0f); pen.strokeWidth(0.8f * s); pen.stroke();
	}
}
/// A phone in hand 1, screen towards him, a flash when he takes a picture.
static inline void drawPhone(Pen& pen, const Rig& r) {
	const float s = r.scale;
	const V2 c = r.hand[1] + V2(0.0f, -1.4f * s);
	pen.beginPath(); pen.moveTo(c + V2(-1.0f * s, -1.6f * s)); pen.lineTo(c + V2(1.0f * s, -1.6f * s)); pen.lineTo(c + V2(1.0f * s, 1.6f * s)); pen.lineTo(c + V2(-1.0f * s, 1.6f * s)); pen.lineTo(c + V2(-1.0f * s, -1.6f * s));
	pen.fillColor(0.12f, 0.12f, 0.14f, 1.0f); pen.fill();
	pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(0.5f * s); pen.stroke();
	if (r.flash > 0.0f) {
		pen.beginPath(); pen.circle(c, (1.5f + 4.0f * r.flash) * s); pen.fillColor(1.0f, 1.0f, 0.95f, 0.75f * r.flash); pen.fill();
	}
}
static inline void drawCatchBall(Pen& pen, const Rig& r) {
	pen.beginPath(); pen.circle(r.catchAt, 1.5f * r.scale);
	pen.fillColor(0.95f, 0.25f, 0.20f, 1.0f); pen.fill();
	pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(0.6f * r.scale); pen.stroke();
}

/// The ladder: two rails LADDER_HALF px either side of its middle, a rung every LADDER_RUNG px from the foot up.
/// Light metal with a dark outline, to show on dark and light panels and backgrounds.
static const float LADDER_HALF = 2.2f, LADDER_RUNG = 6.5f;
static inline void drawLadder(Pen& pen, const Rig& r) {
	const V2 a = r.ladderFoot, b = r.ladderTop;
	const float len = std::max(0.0f, a.y - b.y), s = r.scale;
	for (int pass = 0; pass < 2; pass++) {
		pen.beginPath();
		for (int side = -1; side <= 1; side += 2) { pen.moveTo(a + V2(side * LADDER_HALF, 0.0f)); pen.lineTo(b + V2(side * LADDER_HALF, 0.0f)); }
		for (float y = 2.0f; y < len - 0.5f; y += LADDER_RUNG) { pen.moveTo(V2(a.x - LADDER_HALF, a.y - y)); pen.lineTo(V2(a.x + LADDER_HALF, a.y - y)); }
		if (pass == 0) { pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(1.7f * s); }
		else { pen.strokeColor(0.80f, 0.82f, 0.86f, 1.0f); pen.strokeWidth(0.8f * s); }
		pen.stroke();
	}
}

/// The props any character can hold, drawn over him: sticks, baton, balls, rod, ladder; and the Zs when asleep.
static inline void drawProps(Pen& pen, const Rig& r) {
	if (r.ladder) drawLadder(pen, r);
	if (r.sticks) drawSticks(pen, r);
	if (r.baton) drawBaton(pen, r);
	if (r.juggle >= 0.0f) drawBalls(pen, r);
	if (r.rod) drawRod(pen, r);
	if (r.book >= 0.0f) drawBook(pen, r);
	if (r.phone) drawPhone(pen, r);
	if (r.catchBall) drawCatchBall(pen, r);
	if (r.zzz >= 0.0f) drawZzz(pen, r);
}

/// Skin for this frame: near limbs and far ones (from the side, darker, so the near ones read as in front), turned green
/// when glowing after a Rad.
static inline void skinColours(const Rig& r, float front[3], float back[3]) {
	for (int i = 0; i < 3; i++) { front[i] = r.skin[i]; back[i] = 0.674f * r.skin[i]; }   // white: 0.92 and 0.62, as always
	glowTint(r.glow, front[0], front[1], front[2]);
	glowTint(0.75f * r.glow, back[0], back[1], back[2]);
}

/// A plain stick man: dark outline under a light line, so he shows on dark and light backgrounds alike.
struct StickMan : Character {
	const char* key() const override { return keys::STICKMAN; }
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
		float skinNear[3], skinFar[3];
		skinColours(r, skinNear, skinFar);
		if (r.view == VIEW_SIDE) {
			// Far limbs first
			pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(outline); strokes(pen, r, 1);
			pen.strokeColor(skinFar[0], skinFar[1], skinFar[2], 1.0f); pen.strokeWidth(line); strokes(pen, r, 1);
		}
		pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(outline); strokes(pen, r, 2);
		pen.strokeColor(skinNear[0], skinNear[1], skinNear[2], 1.0f); pen.strokeWidth(line); strokes(pen, r, 2);
		// Stethoscope before the head fill, so its tube goes behind the head instead of across the face
		if (r.stethoscope) drawStethoscope(pen, r);
		// Head filled, so the background does not show through the face
		pen.beginPath(); pen.circle(r.headCentre, r.headR - 0.6f * s); pen.fillColor(skinNear[0], skinNear[1], skinNear[2], 1.0f); pen.fill();
		drawProps(pen, r);
	}

	/// Shared prop: tubes from the ears to the chest piece in the near hand. Other characters can call it too.
	static void drawStethoscope(Pen& pen, const Rig& r) {
		const float s = r.scale;
		const V2 ear = r.headCentre + V2(0.0f, r.headR * 0.4f);
		const V2 chest = r.neck + V2(0.0f, 3.0f * s);
		// Light tube with a dark outline, like every other line: a dark tube vanished on the dark rack
		pen.beginPath(); pen.moveTo(ear); pen.quadTo(chest, r.hand[0]);
		pen.strokeColor(0.05f, 0.05f, 0.05f, 0.9f); pen.strokeWidth(1.8f * s); pen.stroke();
		pen.strokeColor(0.72f, 0.72f, 0.76f, 1.0f); pen.strokeWidth(0.8f * s); pen.stroke();
		pen.beginPath(); pen.circle(r.hand[0], 1.5f * s); pen.fillColor(0.75f, 0.75f, 0.78f, 1.0f); pen.fill();
		pen.strokeColor(0.15f, 0.15f, 0.15f, 1.0f); pen.strokeWidth(0.6f * s); pen.stroke();
	}
};

/// The dancer's look. At namespace scope, where const has internal linkage: as static constexpr class members, C++11
/// needs a definition outside the class for each one passed by reference or used in ?: (a link error at -O0).
namespace dancer_look {
struct Colour { float r, g, b, a; };
const Colour INK = {0.05f, 0.05f, 0.05f, 0.9f};   // as the stick man's outlines
const Colour DRESS = {0.80f, 0.16f, 0.20f, 1.0f};
const Colour HAIR = {0.82f, 0.45f, 0.18f, 1.0f};  // copper
// Dress, half widths in px at scale 1, front / side
const float TOP_F = 3.4f, TOP_S = 2.0f;      // under the shoulders
const float WAIST_F = 2.7f, WAIST_S = 1.9f;
const float HIP_F = 3.6f, HIP_S = 2.4f;      // the hips are 1.8 px from the middle: always covered
const float HEM_F = 8.0f, HEM_S = 2.6f;      // at rest. From the side the skirt hangs straight: 3.3 poked out behind her listening
const float FLARE_F = 1.3f, FLARE_S = 0.0f;  // added at full flare (1.5 made the floaty dance 30.3 px wide)
const float HEM_DOWN = 8.0f;                 // hem this far below the hips: mid thigh
}

/// A dancer: the stick man's skeleton and moves, in a dress with a bell skirt that flares, and copper hair with a
/// ponytail that swings.
struct Dancer : StickMan {
	const char* key() const override { return keys::DANCER; }
	const char* label() const override { return "Dancer"; }
	float margin() const override { return 7.0f; }   // measured: the skirt 6.6 px past the rig, in the disco point with the right arm across her
	typedef dancer_look::Colour Colour;

	static void fillWith(Pen& pen, Colour c) { pen.fillColor(c.r, c.g, c.b, c.a); pen.fill(); }
	static void strokeWith(Pen& pen, Colour c, float w) { pen.strokeColor(c.r, c.g, c.b, c.a); pen.strokeWidth(w); pen.stroke(); }
	/// Limbs in two passes, all outlines then all lines, so they join without seams (as the stick man draws).
	static void limbs(Pen& pen, const Rig& r, const V2* const* chains, int n, Colour c) {
		for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) {
			pen.beginPath(); pen.moveTo(chains[i][0]); pen.lineTo(chains[i][1]); pen.lineTo(chains[i][2]);
			strokeWith(pen, pass ? c : dancer_look::INK, (pass ? 1.4f : 2.6f) * r.scale);
		}
	}

	void draw(Pen& pen, const Rig& r) const override {
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		const int near = 0, far = 1;
		const V2 legN[3] = {r.hip[near], r.knee[near], r.foot[near]}, legF[3] = {r.hip[far], r.knee[far], r.foot[far]};
		const V2 armN[3] = {r.shoulder[near], r.elbow[near], r.hand[near]}, armF[3] = {r.shoulder[far], r.elbow[far], r.hand[far]};
		float skinNear[3], skinFar[3];
		skinColours(r, skinNear, skinFar);
		const Colour skin = {skinNear[0], skinNear[1], skinNear[2], 1.0f}, farSkin = {skinFar[0], skinFar[1], skinFar[2], 1.0f};
		// Legs under the dress, arms over it (a bodice under the shoulders hid the arms hanging down)
		if (side) { const V2* back[2] = {legF, armF}; limbs(pen, r, back, 2, farSkin); }
		{ const V2* legs[2] = {legN, legF}; limbs(pen, r, legs, side ? 1 : 2, skin); }
		dress(pen, r);
		{ const V2* arms[2] = {armN, armF}; limbs(pen, r, arms, side ? 1 : 2, skin); }
		if (side) ponytail(pen, r);   // before the head, so it starts behind it
		// Head ring as the stick man draws it, dark then white on top: a 0.6 px dark edge (the dark pass alone left 1.9 px)
		pen.beginPath(); pen.circle(r.headCentre, r.headR); strokeWith(pen, dancer_look::INK, 2.6f * s); strokeWith(pen, skin, 1.4f * s);
		if (r.stethoscope) drawStethoscope(pen, r);
		pen.beginPath(); pen.circle(r.headCentre, r.headR - 0.6f * s); fillWith(pen, skin);
		if (!side) flick(pen, r);
		hairCap(pen, r);
		drawProps(pen, r);
	}

	static float clampf(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }

	/// One shape from under the shoulders to mid thigh: fitted down to the hips, then a bell skirt. The bodice follows
	/// the torso; the skirt follows the thighs, with its hem across them, so standing it hangs level and sitting it
	/// lies along the lap. It trails the movement. (A hem square to the torso poked out behind her when she leaned in
	/// to listen.)
	static void dress(Pen& pen, const Rig& r) {
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		V2 down = r.pelvis - r.neck;
		const float len = std::sqrt(down.x * down.x + down.y * down.y);
		V2 thighs = (r.knee[0] - r.hip[0]) + (r.knee[1] - r.hip[1]);
		const float tl = std::sqrt(thighs.x * thighs.x + thighs.y * thighs.y);
		if (len < 1e-3f || tl < 1e-3f) return;
		down = down * (1.0f / len);
		thighs = thighs * (1.0f / tl);
		const V2 across(down.y, -down.x);      // to screen right when upright
		const V2 hemAcross(thighs.y, -thighs.x);   // along the hem: across the thighs
		const float trail = -1.2f * s * clampf(r.hairSwing, -1.0f, 1.0f);
		const float topH = (side ? dancer_look::TOP_S : dancer_look::TOP_F) * s, waistH = (side ? dancer_look::WAIST_S : dancer_look::WAIST_F) * s, hipH = (side ? dancer_look::HIP_S : dancer_look::HIP_F) * s;
		const float hemH = (side ? dancer_look::HEM_S + dancer_look::FLARE_S * r.skirtFlare : dancer_look::HEM_F + dancer_look::FLARE_F * r.skirtFlare) * s;
		const V2 top = r.neck + down * (1.6f * s), waist = r.pelvis - down * (4.0f * s);
		const V2 hips = r.pelvis + V2(0.4f * trail, 0.0f);
		V2 hem = r.pelvis + thighs * (dancer_look::HEM_DOWN * s) + V2(trail, 0.0f);
		// Never below her feet: sitting cross-legged on a module it went 3.5 px into it
		hem.y = std::min(hem.y, std::max(r.foot[0].y, r.foot[1].y) - 0.5f * s);
		pen.beginPath();
		pen.moveTo(top - across * topH);
		pen.lineTo(waist - across * waistH);
		pen.lineTo(hips - hemAcross * hipH);
		pen.quadTo(hem - hemAcross * (0.85f * hemH) - thighs * (3.5f * s), hem - hemAcross * hemH);   // the bell
		pen.quadTo(hem + thighs * (1.5f * s), hem + hemAcross * hemH);                               // hem curves out a little in the middle
		pen.quadTo(hem + hemAcross * (0.85f * hemH) - thighs * (3.5f * s), hips + hemAcross * hipH);
		pen.lineTo(waist + across * waistH);
		pen.lineTo(top + across * topH);
		pen.quadTo(r.neck + down * (0.6f * s), top - across * topH);              // scooped neckline
		fillWith(pen, dancer_look::DRESS);
		strokeWith(pen, dancer_look::INK, 0.9f * s);
	}

	/// Side view: tapered, from high on the back of the head, out backwards and down her back, with a hair tie.
	static void ponytail(Pen& pen, const Rig& r) {
		const float s = r.scale, R = r.headR, back = -r.facing;
		const float swing = clampf(r.hairSwing, -0.7f, 0.7f);
		const V2 c = r.headCentre;
		const V2 root = c + V2(back * 0.55f * R, -0.75f * R);
		const V2 bend = c + V2(back * (R + 1.6f * s), -0.3f * R);
		const V2 tip = c + V2(back * (R + 0.1f * s) + 1.5f * s * swing, R + 3.5f * s);
		const V2 d = tip - root;
		const float l = std::sqrt(d.x * d.x + d.y * d.y);
		const V2 n = V2(-d.y, d.x) * (1.6f * s / l);   // half the width at the root
		pen.beginPath();
		pen.moveTo(root + n); pen.quadTo(bend + n * 1.1f, tip); pen.quadTo(bend - n * 1.1f, root - n); pen.lineTo(root + n);
		fillWith(pen, dancer_look::HAIR);
		strokeWith(pen, dancer_look::INK, 0.8f * s);
		pen.beginPath(); pen.circle(root, 1.1f * s); fillWith(pen, dancer_look::DRESS);
	}

	/// Front view: the ponytail is behind her head, and flicks out from the side of the hair when she moves. It is
	/// joined to the hair along a wide base: a lone tip peeking out beside the face looked like a nose.
	static void flick(Pen& pen, const Rig& r) {
		const float swing = clampf(r.hairSwing, -0.7f, 0.7f);
		if (std::fabs(swing) < 0.12f) return;
		const float side = (swing > 0.0f) ? 1.0f : -1.0f;
		const float k = std::min(1.0f, (std::fabs(swing) - 0.12f) / 0.4f);
		const float s = r.scale, R = r.headR;
		const V2 c = r.headCentre;
		const V2 rootA = c + V2(side * 0.25f * R, -R), rootB = c + V2(side * 0.95f * R, -0.3f * R);
		const V2 tip = c + V2(side * (R + (1.5f + 3.5f * k) * s), (1.5f + 2.5f * k) * s);
		pen.beginPath();
		pen.moveTo(rootA);
		pen.quadTo(c + V2(side * (R + 2.5f * k * s), -1.1f * R), tip);
		pen.quadTo(c + V2(side * (R + 0.3f * s), 0.1f * R), rootB);
		pen.lineTo(rootA);
		fillWith(pen, dancer_look::HAIR);
		strokeWith(pen, dancer_look::INK, 0.8f * s);
	}

	/// Hair on the head: over the top with a fringe from the front; over the top and down the back from the side.
	static void hairCap(Pen& pen, const Rig& r) {
		// Out to the edge of the head ring's white, so no white shows between hair and outline
		const float s = r.scale, R = r.headR + 0.7f * s;
		const V2 c = r.headCentre;
		const float f = (r.view == VIEW_SIDE) ? r.facing : 1.0f;
		// A point on the rim, at deg degrees counter-clockwise from the way she faces
		auto rim = [&](float deg) { const float a = deg * PI_F / 180.0f; return c + V2(f * std::cos(a) * R, -std::sin(a) * R); };
		pen.beginPath();
		if (r.view == VIEW_SIDE) {
			pen.moveTo(rim(35.0f));
			for (int deg = 50; deg <= 230; deg += 15) pen.lineTo(rim((float) deg));
			pen.quadTo(c + V2(-f * 0.6f * R, -0.1f * R), c + V2(f * 0.2f * R, -0.35f * R));
			pen.quadTo(c + V2(f * 0.6f * R, -0.2f * R), rim(35.0f));
		}
		else {
			pen.moveTo(rim(195.0f));
			for (int deg = 180; deg >= 0; deg -= 15) pen.lineTo(rim((float) deg));
			pen.lineTo(rim(-15.0f));
			pen.quadTo(c + V2(0.45f * R, -0.25f * R), c + V2(0.0f, -0.35f * R));   // fringe
			pen.quadTo(c + V2(-0.45f * R, -0.25f * R), rim(195.0f));
		}
		fillWith(pen, dancer_look::HAIR);
		strokeWith(pen, dancer_look::INK, 0.8f * s);
	}
};

/// The disco man's look (mock-up B): gold sequin shirt with a big white collar, turquoise flares on platform soles,
/// slicked black hair with a pink headband, sunglasses, a gold chain.
namespace disco_look {
typedef dancer_look::Colour Colour;
const Colour INK = dancer_look::INK;
const Colour SHIRT = {0.95f, 0.78f, 0.22f, 1.0f};    // gold
const Colour FLARES = {0.10f, 0.75f, 0.80f, 1.0f};   // turquoise
const Colour HAIR = {0.10f, 0.10f, 0.12f, 1.0f};
const Colour BAND = {1.00f, 0.30f, 0.65f, 1.0f};     // pink
const Colour COLLAR = {0.98f, 0.98f, 0.95f, 1.0f};
const Colour SOLE = {0.95f, 0.95f, 0.95f, 1.0f};
const Colour GLASSES = {0.08f, 0.08f, 0.10f, 1.0f};
const Colour GOLD = {1.00f, 0.80f, 0.20f, 1.0f};
const float FAR = 0.72f;                 // far sleeve and trouser leg, from the side: this much of the colour
const float SLEEVE = 1.6f, LEG = 1.9f;   // line widths, px at scale 1 (the outline adds 1.2)
// Flares: half width of the bell at the foot, front / side. From the side 1.35 keeps the walk at 15.2 px.
const float BELL_F = 2.2f, BELL_S = 1.35f;
}

struct Disco : StickMan {
	const char* key() const override { return keys::DISCO; }
	const char* label() const override { return "Disco dude"; }
	float margin() const override { return 4.5f; }   // measured: 2.8 px to the side (the baton), 2.9 up or down (the quiff)
	typedef disco_look::Colour Colour;

	static void fillWith(Pen& pen, Colour c) { pen.fillColor(c.r, c.g, c.b, c.a); pen.fill(); }
	static void strokeWith(Pen& pen, Colour c, float w) { pen.strokeColor(c.r, c.g, c.b, c.a); pen.strokeWidth(w); pen.stroke(); }
	static Colour shade(Colour c, float k) { return {c.r * k, c.g * k, c.b * k, c.a}; }

	/// A limb with joints, outline first, in a colour of its own
	static void sleeve(Pen& pen, V2 a, V2 b, V2 c, Colour col, float w, float s) {
		for (int pass = 0; pass < 2; pass++) {
			pen.beginPath(); pen.moveTo(a); pen.lineTo(b); pen.lineTo(c);
			strokeWith(pen, pass ? col : disco_look::INK, (pass ? w : w + 1.2f) * s);
		}
	}

	/// Trouser leg: thigh and shin, the shin opening into a bell from half way down, a white platform sole in it
	static void leg(Pen& pen, const Rig& r, int i, Colour col) {
		const float s = r.scale;
		sleeve(pen, r.hip[i], r.knee[i], r.foot[i], col, disco_look::LEG, s);
		V2 d = r.foot[i] - r.knee[i];
		const float l = std::sqrt(d.x * d.x + d.y * d.y);
		if (l < 1e-3f) return;
		d = d * (1.0f / l);
		const V2 n(-d.y, d.x);
		const V2 a = r.knee[i] + d * (0.45f * l), b = r.foot[i];
		const float wa = 1.0f * s, wb = ((r.view == VIEW_SIDE) ? disco_look::BELL_S : disco_look::BELL_F) * s;
		pen.beginPath(); pen.moveTo(a + n * wa); pen.lineTo(b + n * wb); pen.lineTo(b - n * wb); pen.lineTo(a - n * wa); pen.lineTo(a + n * wa);
		fillWith(pen, col);
		strokeWith(pen, disco_look::INK, 0.7f * s);
		pen.beginPath(); pen.moveTo(b + n * (wb - 0.3f * s) - d * (0.5f * s)); pen.lineTo(b - n * (wb - 0.3f * s) - d * (0.5f * s));
		strokeWith(pen, disco_look::SOLE, 1.0f * s);
	}

	/// Sleeve in the shirt's colour, and a hand in skin
	static void arm(Pen& pen, const Rig& r, int i, Colour col, Colour skin) {
		const float s = r.scale;
		sleeve(pen, r.shoulder[i], r.elbow[i], r.hand[i], col, disco_look::SLEEVE, s);
		pen.beginPath(); pen.circle(r.hand[i], 0.9f * s); fillWith(pen, skin); strokeWith(pen, disco_look::INK, 0.5f * s);
	}

	/// Shirt from the neck to just below the hips, sequins twinkling as he moves; from the front an open neck with the
	/// gold chain, under a big collar
	static void shirt(Pen& pen, const Rig& r, Colour skin) {
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		V2 down = r.pelvis - r.neck;
		const float len = std::sqrt(down.x * down.x + down.y * down.y);
		if (len < 1e-3f) return;
		down = down * (1.0f / len);
		const V2 across(down.y, -down.x);
		const float top = (side ? 1.9f : 3.3f) * s, bottom = (side ? 1.7f : 2.6f) * s;
		const V2 t = r.neck + down * (0.8f * s), b = r.pelvis + down * (0.6f * s);
		pen.beginPath(); pen.moveTo(t - across * top); pen.lineTo(b - across * bottom); pen.lineTo(b + across * bottom); pen.lineTo(t + across * top); pen.lineTo(t - across * top);
		fillWith(pen, disco_look::SHIRT);
		strokeWith(pen, disco_look::INK, 0.8f * s);
		// Sequins: where on the shirt (across, down), each brightening and dimming with where he is, so they glint
		// when he moves and are still when he is
		static const float SEQUINS[6][2] = {{-0.5f, 0.35f}, {0.45f, 0.5f}, {-0.2f, 0.7f}, {0.3f, 0.85f}, {-0.55f, 0.95f}, {0.1f, 0.3f}};
		for (int i = 0; i < 6; i++) {
			if (side && std::fabs(SEQUINS[i][0]) > 0.4f) continue;
			const float glint = 0.5f + 0.5f * std::sin(1.7f * i + 0.9f * r.pelvis.x + 0.7f * r.pelvis.y);
			pen.beginPath(); pen.circle(r.neck + down * (SEQUINS[i][1] * len) + across * (SEQUINS[i][0] * top), (0.25f + 0.15f * glint) * s);
			pen.fillColor(1.0f, 1.0f, 0.95f, 0.55f + 0.45f * glint); pen.fill();
		}
		if (side) {
			const float f = r.facing;
			pen.beginPath(); pen.moveTo(t + V2(f * 0.2f * s, 0.0f)); pen.lineTo(t + V2(f * 2.4f * s, 0.9f * s)); pen.lineTo(t + V2(f * 0.6f * s, 2.2f * s)); pen.lineTo(t + V2(f * 0.2f * s, 0.0f));
			fillWith(pen, disco_look::COLLAR); strokeWith(pen, disco_look::INK, 0.5f * s);
			return;
		}
		pen.beginPath(); pen.moveTo(t - across * (1.3f * s)); pen.lineTo(r.neck + down * (4.2f * s)); pen.lineTo(t + across * (1.3f * s)); pen.lineTo(t - across * (1.3f * s));
		fillWith(pen, skin);
		pen.beginPath(); pen.moveTo(t - across * (1.0f * s)); pen.quadTo(r.neck + down * (3.4f * s), t + across * (1.0f * s));
		strokeWith(pen, disco_look::GOLD, 0.5f * s);
		pen.beginPath(); pen.circle(r.neck + down * (2.6f * s), 0.55f * s); fillWith(pen, disco_look::GOLD);
		for (float side2 = -1.0f; side2 <= 1.0f; side2 += 2.0f) {
			pen.beginPath(); pen.moveTo(t + across * (side2 * 0.9f * s)); pen.lineTo(t + across * (side2 * 3.4f * s) + down * (0.2f * s)); pen.lineTo(t + across * (side2 * 1.5f * s) + down * (2.4f * s)); pen.lineTo(t + across * (side2 * 0.9f * s));
			fillWith(pen, disco_look::COLLAR); strokeWith(pen, disco_look::INK, 0.5f * s);
		}
	}

	/// Slicked back black hair with a small quiff, a pink headband across it, and sunglasses
	static void head(Pen& pen, const Rig& r) {
		const float s = r.scale, R = r.headR + 0.7f * s;   // out to the edge of the head ring, as the dancer's hair
		const V2 c = r.headCentre;
		const bool side = r.view == VIEW_SIDE;
		const float f = side ? r.facing : 1.0f;
		// A point at deg degrees counter-clockwise from the way he faces, rr from the middle of the head
		auto rim = [&](float deg, float rr) { const float a = deg * PI_F / 180.0f; return c + V2(f * std::cos(a) * rr, -std::sin(a) * rr); };
		pen.beginPath();
		if (side) {
			pen.moveTo(rim(40.0f, R));
			for (int deg = 55; deg <= 220; deg += 15) pen.lineTo(rim((float) deg, R));
			pen.quadTo(c + V2(-f * 0.3f * R, -0.2f * R), c + V2(f * 0.3f * R, -0.45f * R));
			pen.quadTo(rim(25.0f, R + 1.6f * s), rim(40.0f, R));   // the quiff, over the forehead
		}
		else {
			pen.moveTo(rim(190.0f, R));
			for (int deg = 175; deg >= 5; deg -= 15) pen.lineTo(rim((float) deg, R));
			pen.lineTo(rim(-10.0f, R));
			pen.quadTo(c + V2(0.6f * R, -0.9f * R - 1.4f * s), c + V2(-0.2f * R, -0.5f * R));   // the quiff
			pen.quadTo(c + V2(-0.6f * R, -0.4f * R), rim(190.0f, R));
		}
		fillWith(pen, disco_look::HAIR);
		strokeWith(pen, disco_look::INK, 0.7f * s);
		const V2 bandA = rim(side ? 25.0f : 168.0f, R - 0.3f * s), bandB = rim(side ? 195.0f : 12.0f, R - 0.3f * s);
		for (int pass = 0; pass < 2; pass++) {
			pen.beginPath(); pen.moveTo(bandA); pen.quadTo(c + V2(0.0f, -0.6f * R), bandB);
			strokeWith(pen, pass ? disco_look::BAND : disco_look::INK, (pass ? 1.1f : 1.9f) * s);
		}
		const float y = 0.05f * R;
		if (side) {
			pen.beginPath(); pen.circle(c + V2(f * 0.62f * R, y), 1.05f * s); fillWith(pen, disco_look::GLASSES);
			pen.beginPath(); pen.moveTo(c + V2(f * 0.6f * R, y - 0.3f * s)); pen.lineTo(c + V2(-f * 0.2f * R, y - 0.6f * s));
			strokeWith(pen, disco_look::INK, 0.5f * s);
		}
		else {
			for (float side2 = -1.0f; side2 <= 1.0f; side2 += 2.0f) { pen.beginPath(); pen.circle(c + V2(side2 * 0.36f * R, y), 1.15f * s); fillWith(pen, disco_look::GLASSES); }
			pen.beginPath(); pen.moveTo(c + V2(-0.2f * R, y - 0.2f * s)); pen.lineTo(c + V2(0.2f * R, y - 0.2f * s));
			strokeWith(pen, disco_look::GLASSES, 0.5f * s);
		}
	}

	void draw(Pen& pen, const Rig& r) const override {
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		float skinNear[3], skinFar[3];
		skinColours(r, skinNear, skinFar);
		const Colour skin = {skinNear[0], skinNear[1], skinNear[2], 1.0f}, farSkin = {skinFar[0], skinFar[1], skinFar[2], 1.0f};
		if (side) {
			arm(pen, r, 1, shade(disco_look::SHIRT, disco_look::FAR), farSkin);
			leg(pen, r, 1, shade(disco_look::FLARES, disco_look::FAR));
		}
		leg(pen, r, 0, disco_look::FLARES);
		if (!side) leg(pen, r, 1, disco_look::FLARES);
		shirt(pen, r, skin);
		arm(pen, r, 0, disco_look::SHIRT, skin);
		if (!side) arm(pen, r, 1, disco_look::SHIRT, skin);
		// Head ring as the others: dark, then skin on top, then filled
		pen.beginPath(); pen.circle(r.headCentre, r.headR); strokeWith(pen, disco_look::INK, 2.6f * s); strokeWith(pen, skin, 1.4f * s);
		if (r.stethoscope) drawStethoscope(pen, r);
		pen.beginPath(); pen.circle(r.headCentre, r.headR - 0.6f * s); fillWith(pen, skin);
		head(pen, r);
		drawProps(pen, r);
	}
};

/// Drawing helpers for the dressed characters below: a limb in its own colour over a dark outline, a hand in skin.
namespace dressed {
typedef dancer_look::Colour Colour;
const Colour INK = dancer_look::INK;
static inline void fillWith(Pen& pen, Colour c) { pen.fillColor(c.r, c.g, c.b, c.a); pen.fill(); }
static inline void strokeWith(Pen& pen, Colour c, float w) { pen.strokeColor(c.r, c.g, c.b, c.a); pen.strokeWidth(w); pen.stroke(); }
static inline Colour shade(Colour c, float k) { return {c.r * k, c.g * k, c.b * k, c.a}; }
static inline void limb(Pen& pen, V2 a, V2 b, V2 c, Colour col, float w, float s) {
	for (int pass = 0; pass < 2; pass++) {
		pen.beginPath(); pen.moveTo(a); pen.lineTo(b); pen.lineTo(c);
		strokeWith(pen, pass ? col : INK, (pass ? w : w + 1.2f) * s);
	}
}
static inline void hand(Pen& pen, V2 h, Colour skin, float s) {
	pen.beginPath(); pen.circle(h, 0.9f * s); fillWith(pen, skin); strokeWith(pen, INK, 0.5f * s);
}
/// The head as the others draw it: dark ring, skin ring on top, filled with skin.
static inline void head(Pen& pen, const Rig& r, Colour skin) {
	const float s = r.scale;
	pen.beginPath(); pen.circle(r.headCentre, r.headR); strokeWith(pen, INK, 2.6f * s); strokeWith(pen, skin, 1.4f * s);
	pen.beginPath(); pen.circle(r.headCentre, r.headR - 0.6f * s); fillWith(pen, skin);
}
/// A small shoe or boot along the rail at the foot: halfLength each way, up high, from the side forward by toe.
static inline void shoe(Pen& pen, const Rig& r, int i, Colour col, float up, float halfLength, float toeForward) {
	const float s = r.scale, toe = (r.view == VIEW_SIDE) ? r.facing * toeForward * s : 0.0f;
	const V2 a = r.foot[i] + V2(-halfLength * s + toe, -up * s), b = r.foot[i] + V2(halfLength * s + toe, -up * s);
	pen.beginPath(); pen.moveTo(a); pen.lineTo(b); strokeWith(pen, INK, (2.0f * up + 0.9f) * s);
	pen.beginPath(); pen.moveTo(a); pen.lineTo(b); strokeWith(pen, col, (2.0f * up - 0.1f) * s);
}
/// The torso's frame: unit down (neck to pelvis), across (to screen right when upright), the thighs' mean direction
/// and across them (as the dancer's dress hem). ok false when degenerate.
struct Frame {
	V2 down, across, thighs, hemAcross; float len = 0.0f; bool ok = false;
	explicit Frame(const Rig& r) {
		V2 d = r.pelvis - r.neck; len = std::sqrt(d.x * d.x + d.y * d.y);
		V2 t = (r.knee[0] - r.hip[0]) + (r.knee[1] - r.hip[1]); const float tl = std::sqrt(t.x * t.x + t.y * t.y);
		ok = len > 1e-3f && tl > 1e-3f;
		if (!ok) return;
		down = d * (1.0f / len); across = V2(down.y, -down.x); thighs = t * (1.0f / tl); hemAcross = V2(thighs.y, -thighs.x);
	}
};
}

/// The lab coat's look (mock-up A): a white coat to just above the knees, open over a teal top, a pen in the breast
/// pocket and a name badge; navy trousers; dark hair in a bun; round glasses.
namespace lab_look {
typedef dancer_look::Colour Colour;
const Colour COAT = {0.96f, 0.97f, 0.98f, 1.0f};
const Colour TOP = {0.10f, 0.60f, 0.60f, 1.0f};
const Colour TROUSERS = {0.15f, 0.20f, 0.35f, 1.0f};
const Colour SHOES = {0.15f, 0.15f, 0.15f, 1.0f};
const Colour HAIR = {0.12f, 0.10f, 0.10f, 1.0f};
const Colour GLASSES = {0.10f, 0.10f, 0.12f, 1.0f};
const Colour PEN = {0.20f, 0.35f, 0.90f, 1.0f};
const Colour BADGE = {0.20f, 0.50f, 0.85f, 1.0f};
const float FAR = 0.75f;          // far sleeve and trouser leg, from the side
const float HEM_DOWN = 11.0f;     // hem below the hips, along the thighs: just above the knees
// Coat half widths, front / side
// (From the side 1.9 and 2.2 at the waist and hips stuck out behind her squatting, getting up: 15.5 px.)
const float TOP_F = 3.4f, TOP_S = 2.0f, WAIST_F = 3.0f, WAIST_S = 1.7f, HIP_F = 3.5f, HIP_S = 1.9f, HEM_F = 5.0f, HEM_S = 2.4f, FLARE_F = 1.0f;
const float BUN = 1.6f;           // bun radius: 1.8 made her 15.3 px wide startled, from the side
}

struct LabCoat : StickMan {
	const char* key() const override { return keys::LABCOAT; }
	const char* label() const override { return "Lab technician"; }
	float margin() const override { return 6.5f; }   // measured: 3.1 px to the side, the coat 6.4 down
	typedef dancer_look::Colour Colour;

	static void leg(Pen& pen, const Rig& r, int i, float k) {
		dressed::limb(pen, r.hip[i], r.knee[i], r.foot[i], dressed::shade(lab_look::TROUSERS, k), 1.9f, r.scale);
		dressed::shoe(pen, r, i, dressed::shade(lab_look::SHOES, k), 0.5f, 0.6f, 0.3f);
	}

	/// The coat, shoulders to just above the knees, the hem across the thighs; from the front open over her top, with
	/// lapels, pockets, a pen and a badge.
	static void coat(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		const Frame f(r);
		if (!f.ok) return;
		const float trail = -1.0f * s * std::max(-1.0f, std::min(1.0f, r.hairSwing));
		const float topH = (side ? lab_look::TOP_S : lab_look::TOP_F) * s, waistH = (side ? lab_look::WAIST_S : lab_look::WAIST_F) * s;
		const float hipH = (side ? lab_look::HIP_S : lab_look::HIP_F) * s;
		const float hemH = (side ? lab_look::HEM_S : lab_look::HEM_F + lab_look::FLARE_F * r.skirtFlare) * s;
		const V2 top = r.neck + f.down * (0.8f * s), waist = r.pelvis - f.down * (4.0f * s);
		// Down the thighs to just short of the knees, the rest hanging straight down: all along the thighs, squatting
		// to get up, it stuck out 3.4 px past her knees (15.3 px wide)
		const V2 thighA = r.knee[0] - r.hip[0], thighB = r.knee[1] - r.hip[1];
		const float thighLen = 0.5f * (std::sqrt(thighA.x * thighA.x + thighA.y * thighA.y) + std::sqrt(thighB.x * thighB.x + thighB.y * thighB.y));
		const float along = std::min(lab_look::HEM_DOWN * s, 0.95f * thighLen);
		V2 hem = r.pelvis + f.thighs * along + V2(trail, lab_look::HEM_DOWN * s - along);
		// Never below her feet: sitting cross-legged on a module it went 6.5 px into it
		hem.y = std::min(hem.y, std::max(r.foot[0].y, r.foot[1].y) - 0.5f * s);
		const V2 hips = r.pelvis + V2(0.4f * trail, 0.0f);
		if (side) {
			pen.beginPath();
			pen.moveTo(top - f.across * topH); pen.lineTo(waist - f.across * waistH); pen.lineTo(hips - f.hemAcross * hipH); pen.lineTo(hem - f.hemAcross * hemH);
			pen.lineTo(hem + f.hemAcross * hemH); pen.lineTo(hips + f.hemAcross * hipH); pen.lineTo(waist + f.across * waistH); pen.lineTo(top + f.across * topH); pen.lineTo(top - f.across * topH);
			fillWith(pen, lab_look::COAT); strokeWith(pen, INK, 0.8f * s);
			return;
		}
		// Her top, in the opening
		pen.beginPath(); pen.moveTo(top - f.across * (1.6f * s)); pen.lineTo(top + f.across * (1.6f * s)); pen.lineTo(waist + f.across * (1.4f * s)); pen.lineTo(waist - f.across * (1.4f * s)); pen.lineTo(top - f.across * (1.6f * s));
		fillWith(pen, lab_look::TOP);
		const Colour seam = shade(lab_look::COAT, 0.6f);
		for (float side2 = -1.0f; side2 <= 1.0f; side2 += 2.0f) {   // two panels, open between them
			const V2 inTop = top + f.across * (side2 * 0.6f * s), inWaist = waist + f.across * (side2 * 0.5f * s), inHem = hem + f.hemAcross * (side2 * 0.4f * s);
			pen.beginPath();
			pen.moveTo(inTop); pen.lineTo(top + f.across * (side2 * topH)); pen.lineTo(waist + f.across * (side2 * waistH)); pen.lineTo(hips + f.hemAcross * (side2 * hipH));
			pen.lineTo(hem + f.hemAcross * (side2 * hemH)); pen.lineTo(inHem); pen.lineTo(inWaist); pen.lineTo(inTop);
			fillWith(pen, lab_look::COAT); strokeWith(pen, INK, 0.8f * s);
			pen.beginPath(); pen.moveTo(top + f.across * (side2 * 0.6f * s)); pen.lineTo(top + f.across * (side2 * 2.4f * s) + f.down * (1.2f * s)); pen.lineTo(top + f.across * (side2 * 1.0f * s) + f.down * (3.6f * s));
			strokeWith(pen, seam, 0.5f * s);   // lapel
			pen.beginPath(); pen.moveTo(hips + f.hemAcross * (side2 * 1.4f * s) + f.thighs * (2.5f * s)); pen.lineTo(hips + f.hemAcross * (side2 * 3.2f * s) + f.thighs * (2.5f * s));
			strokeWith(pen, seam, 0.5f * s);   // pocket
		}
		const V2 pocket = top + f.across * (-2.2f * s) + f.down * (2.8f * s);
		pen.beginPath(); pen.moveTo(pocket); pen.lineTo(pocket - f.down * (1.4f * s)); strokeWith(pen, lab_look::PEN, 0.6f * s);
		const V2 badge = top + f.across * (2.2f * s) + f.down * (2.6f * s);
		pen.beginPath(); pen.moveTo(badge - f.across * (0.8f * s)); pen.lineTo(badge + f.across * (0.8f * s)); strokeWith(pen, lab_look::BADGE, 1.0f * s);
	}

	/// The bun: high on the back of her head from the side, on top from the front.
	static void bun(Pen& pen, const Rig& r) {
		const float s = r.scale, R = r.headR;
		const V2 c = (r.view == VIEW_SIDE) ? r.headCentre + V2(-r.facing * (R - 0.7f * s), -0.75f * R) : r.headCentre + V2(0.0f, -R - 0.8f * s);
		pen.beginPath(); pen.circle(c, lab_look::BUN * s); dressed::fillWith(pen, lab_look::HAIR); dressed::strokeWith(pen, dressed::INK, 0.7f * s);
	}

	/// Hair over the top of her head, parted in the middle from the front; round glasses.
	static void hairAndGlasses(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale, R = r.headR + 0.7f * s;   // out to the edge of the head ring
		const V2 c = r.headCentre;
		const bool side = r.view == VIEW_SIDE;
		const float f = side ? r.facing : 1.0f;
		auto rim = [&](float deg) { const float a = deg * PI_F / 180.0f; return c + V2(f * std::cos(a) * R, -std::sin(a) * R); };
		pen.beginPath();
		if (side) {
			pen.moveTo(rim(45.0f));
			for (int deg = 60; deg <= 230; deg += 15) pen.lineTo(rim((float) deg));
			pen.quadTo(c + V2(-f * 0.2f * R, -0.1f * R), c + V2(f * 0.35f * R, -0.45f * R)); pen.lineTo(rim(45.0f));
		}
		else {
			pen.moveTo(rim(185.0f));
			for (int deg = 180; deg >= 0; deg -= 15) pen.lineTo(rim((float) deg));
			pen.lineTo(rim(-5.0f));
			pen.quadTo(c + V2(0.4f * R, -0.3f * R), c + V2(0.05f * R, -0.5f * R)); pen.quadTo(c + V2(-0.4f * R, -0.3f * R), rim(185.0f));
		}
		fillWith(pen, lab_look::HAIR); strokeWith(pen, INK, 0.7f * s);
		const float y = 0.1f * r.headR;
		if (side) { pen.beginPath(); pen.circle(c + V2(f * 0.62f * r.headR, y), 1.05f * s); strokeWith(pen, lab_look::GLASSES, 0.45f * s); return; }
		for (float side2 = -1.0f; side2 <= 1.0f; side2 += 2.0f) { pen.beginPath(); pen.circle(c + V2(side2 * 0.38f * r.headR, y), 1.05f * s); strokeWith(pen, lab_look::GLASSES, 0.45f * s); }
		pen.beginPath(); pen.moveTo(c + V2(-0.1f * r.headR, y)); pen.lineTo(c + V2(0.1f * r.headR, y)); strokeWith(pen, lab_look::GLASSES, 0.4f * s);
	}

	void draw(Pen& pen, const Rig& r) const override {
		using namespace dressed;
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		float skinNear[3], skinFar[3];
		skinColours(r, skinNear, skinFar);
		const Colour skin = {skinNear[0], skinNear[1], skinNear[2], 1.0f}, farSkin = {skinFar[0], skinFar[1], skinFar[2], 1.0f};
		bun(pen, r);
		if (side) {
			dressed::limb(pen, r.shoulder[1], r.elbow[1], r.hand[1], shade(lab_look::COAT, lab_look::FAR), 1.6f, s); hand(pen, r.hand[1], farSkin, s);
			leg(pen, r, 1, lab_look::FAR);
		}
		leg(pen, r, 0, 1.0f);
		if (!side) leg(pen, r, 1, 1.0f);
		coat(pen, r);
		dressed::limb(pen, r.shoulder[0], r.elbow[0], r.hand[0], lab_look::COAT, 1.6f, s); hand(pen, r.hand[0], skin, s);
		if (!side) { dressed::limb(pen, r.shoulder[1], r.elbow[1], r.hand[1], lab_look::COAT, 1.6f, s); hand(pen, r.hand[1], skin, s); }
		head(pen, r, skin);
		if (r.stethoscope) drawStethoscope(pen, r);
		hairAndGlasses(pen, r);
		drawProps(pen, r);
	}
};

/// The nisse's look (mock-up B): a red jacket with a black belt and gold buckle, dark trousers and boots, a long red
/// hat with a white trim and a pompom on its tip, a white beard and a round nose.
namespace nisse_look {
typedef dancer_look::Colour Colour;
const Colour RED = {0.85f, 0.13f, 0.13f, 1.0f};
const Colour WHITE = {0.97f, 0.97f, 0.97f, 1.0f};
const Colour BELT = {0.08f, 0.08f, 0.08f, 1.0f};
const Colour BUCKLE = {1.00f, 0.80f, 0.20f, 1.0f};
const Colour TROUSERS = {0.20f, 0.20f, 0.22f, 1.0f};
const Colour BOOTS = {0.10f, 0.10f, 0.10f, 1.0f};
const float FAR = 0.72f;
}

struct Nisse : StickMan {
	const char* key() const override { return keys::NISSE; }
	const char* label() const override { return "Nisse"; }
	float margin() const override { return 9.0f; }   // the hat stands 8.4 px over his head
	typedef dancer_look::Colour Colour;

	static void leg(Pen& pen, const Rig& r, int i, float k) {
		dressed::limb(pen, r.hip[i], r.knee[i], r.foot[i], dressed::shade(nisse_look::TROUSERS, k), 1.7f, r.scale);   // 2.0: 15.3 px walking
		dressed::shoe(pen, r, i, dressed::shade(nisse_look::BOOTS, k), 0.5f, 0.4f, 0.0f);   // longer, higher or toe forward: 15.3 px walking
	}

	/// The jacket, neck to below the hips, with the belt and (from the front) its buckle.
	static void jacket(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		const Frame f(r);
		if (!f.ok) return;
		const float topH = (side ? 2.0f : 3.3f) * s, botH = (side ? 2.3f : 3.8f) * s;
		const V2 top = r.neck + f.down * (0.6f * s), bottom = r.pelvis + f.thighs * (3.0f * s);
		pen.beginPath();
		pen.moveTo(top - f.across * topH); pen.lineTo(r.pelvis - f.hemAcross * (0.95f * botH)); pen.lineTo(bottom - f.hemAcross * botH);
		pen.lineTo(bottom + f.hemAcross * botH); pen.lineTo(r.pelvis + f.hemAcross * (0.95f * botH)); pen.lineTo(top + f.across * topH); pen.lineTo(top - f.across * topH);
		fillWith(pen, nisse_look::RED); strokeWith(pen, INK, 0.8f * s);
		const V2 belt = r.pelvis - f.down * (2.0f * s);
		const float bw = (side ? 2.1f : 3.4f) * s;
		for (int pass = 0; pass < 2; pass++) {
			pen.beginPath(); pen.moveTo(belt - f.across * bw); pen.lineTo(belt + f.across * bw);
			strokeWith(pen, pass ? nisse_look::BELT : INK, (pass ? 1.0f : 1.8f) * s);
		}
		if (!side) { pen.beginPath(); pen.circle(belt, 0.8f * s); fillWith(pen, nisse_look::BUCKLE); strokeWith(pen, INK, 0.4f * s); }
	}

	/// The beard, from his cheeks over the chin to a soft point, his nose (his skin, redder) and his mouth.
	static void beard(Pen& pen, const Rig& r, Colour skin) {
		using namespace dressed;
		const float s = r.scale, R = r.headR;
		const V2 c = r.headCentre;
		const bool side = r.view == VIEW_SIDE;
		const float f = side ? r.facing : 1.0f;
		pen.beginPath();
		if (side) {
			pen.moveTo(c + V2(-f * 0.2f * R, 0.15f * R));
			pen.quadTo(c + V2(f * 1.15f * R, 0.0f), c + V2(f * 0.7f * R, R + 2.6f * s));
			pen.quadTo(c + V2(0.0f, R + 1.0f * s), c + V2(-f * 0.2f * R, 0.15f * R));
		}
		else {
			pen.moveTo(c + V2(-0.95f * R, 0.0f));
			pen.quadTo(c + V2(-0.95f * R, R + 1.5f * s), c + V2(0.0f, R + 3.2f * s));
			pen.quadTo(c + V2(0.95f * R, R + 1.5f * s), c + V2(0.95f * R, 0.0f));
			pen.quadTo(c + V2(0.0f, 0.45f * R), c + V2(-0.95f * R, 0.0f));
		}
		fillWith(pen, nisse_look::WHITE); strokeWith(pen, INK, 0.6f * s);
		pen.beginPath(); pen.circle(side ? c + V2(f * 0.85f * R, 0.0f) : c + V2(0.0f, 0.05f * R), 1.0f * s);
		const Colour nose = {std::min(1.0f, 1.05f * skin.r + 0.1f), 0.75f * skin.g, 0.72f * skin.b, 1.0f};
		fillWith(pen, nose); strokeWith(pen, INK, 0.4f * s);
		// His mouth: a short line in the beard under the nose
		pen.beginPath();
		if (side) { pen.moveTo(c + V2(f * 0.45f * R, 0.5f * R)); pen.lineTo(c + V2(f * 0.8f * R, 0.5f * R)); }
		else { pen.moveTo(c + V2(-0.28f * R, 0.5f * R)); pen.lineTo(c + V2(0.28f * R, 0.5f * R)); }
		strokeWith(pen, INK, 0.5f * s);
	}

	/// The hat: a cone from a white trim over his brows, its tip flopping over to one side (from the side: back, close
	/// to his head, so he stays 15 px wide), swinging with his moves, a pompom on the tip.
	static void hat(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale, R = r.headR + 0.7f * s;
		const V2 c = r.headCentre;
		const bool side = r.view == VIEW_SIDE;
		const float f = side ? r.facing : 1.0f;
		const float swing = std::max(-0.7f, std::min(0.7f, r.hairSwing));
		auto rim = [&](float deg) { const float a = deg * PI_F / 180.0f; return c + V2(f * std::cos(a) * R, -std::sin(a) * R); };
		V2 a, b, peak, tip;
		if (side) { a = rim(20.0f); b = rim(200.0f); peak = c + V2(-f * 0.4f * R, -R - 7.0f * s); tip = c + V2(-f * (R - 1.6f * s) + 0.8f * s * swing, -0.35f * R); }
		else { a = rim(185.0f); b = rim(-5.0f); peak = c + V2(1.5f * s, -R - 7.5f * s); tip = c + V2(R + 1.3f * s + 0.8f * s * swing, -0.3f * R); }   // further out, 30.9 px picking up a ball
		pen.beginPath();
		pen.moveTo(a); pen.quadTo(c + V2(0.0f, -1.5f * R), peak); pen.quadTo(peak + (tip - peak) * 0.3f + V2(0.0f, -1.0f * s), tip);
		pen.quadTo((peak + b) * 0.5f + V2(0.0f, -0.6f * s), b); pen.quadTo(c + V2(0.0f, -0.35f * R), a);
		fillWith(pen, nisse_look::RED); strokeWith(pen, INK, 0.7f * s);
		for (int pass = 0; pass < 2; pass++) {
			pen.beginPath(); pen.moveTo(a); pen.quadTo(c + V2(0.0f, -0.25f * R), b);
			strokeWith(pen, pass ? nisse_look::WHITE : INK, (pass ? 1.2f : 2.0f) * s);
		}
		pen.beginPath(); pen.circle(tip, 1.2f * s); fillWith(pen, nisse_look::WHITE); strokeWith(pen, INK, 0.5f * s);
	}

	void draw(Pen& pen, const Rig& r) const override {
		using namespace dressed;
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		float skinNear[3], skinFar[3];
		skinColours(r, skinNear, skinFar);
		const Colour skin = {skinNear[0], skinNear[1], skinNear[2], 1.0f}, farSkin = {skinFar[0], skinFar[1], skinFar[2], 1.0f};
		if (side) {
			dressed::limb(pen, r.shoulder[1], r.elbow[1], r.hand[1], shade(nisse_look::RED, nisse_look::FAR), 1.7f, s); hand(pen, r.hand[1], farSkin, s);
			leg(pen, r, 1, nisse_look::FAR);
		}
		leg(pen, r, 0, 1.0f);
		if (!side) leg(pen, r, 1, 1.0f);
		jacket(pen, r);
		dressed::limb(pen, r.shoulder[0], r.elbow[0], r.hand[0], nisse_look::RED, 1.7f, s); hand(pen, r.hand[0], skin, s);
		if (!side) { dressed::limb(pen, r.shoulder[1], r.elbow[1], r.hand[1], nisse_look::RED, 1.7f, s); hand(pen, r.hand[1], skin, s); }
		head(pen, r, skin);
		if (r.stethoscope) drawStethoscope(pen, r);
		beard(pen, r, skin);
		hat(pen, r);
		drawProps(pen, r);
	}
};

/// The goth girl's look (mock-up I): a black band tee with a grey print to the hips, dark grey sleeves, dark blue-grey
/// skinny jeans, chunky black boots; black chin-length hair with a side fringe over her right eye, dark eyes and
/// lips. The dark clothes and hair have a light purple-grey edge inside the usual dark one, so she shows on a dark rack.
namespace goth_look {
typedef dancer_look::Colour Colour;
const Colour TEE = {0.08f, 0.07f, 0.09f, 1.0f};
const Colour PRINT = {0.62f, 0.62f, 0.65f, 1.0f};
const Colour SLEEVES = {0.18f, 0.18f, 0.20f, 1.0f};
const Colour JEANS = {0.14f, 0.14f, 0.20f, 1.0f};
const Colour BOOTS = {0.08f, 0.07f, 0.09f, 1.0f};
const Colour HAIR = {0.08f, 0.07f, 0.09f, 1.0f};
const Colour EDGE = {0.42f, 0.36f, 0.48f, 1.0f};
const Colour EYES = {0.05f, 0.05f, 0.05f, 1.0f};
const Colour LIPS = {0.35f, 0.05f, 0.25f, 1.0f};
const float FAR = 0.72f;
}

struct Goth : StickMan {
	const char* key() const override { return keys::GOTH; }
	const char* label() const override { return "Goth girl"; }
	float margin() const override { return 4.5f; }   // measured: 2.8 px to the side (the baton), 2.9 up or down
	typedef dancer_look::Colour Colour;

	/// A limb in black with the light edge: dark outline, edge, colour.
	static void edgedLimb(Pen& pen, V2 a, V2 b, V2 c, Colour col, float w, float s) {
		using namespace dressed;
		const float widths[3] = {w + 1.4f, w + 0.7f, w};
		const Colour cols[3] = {INK, goth_look::EDGE, col};
		for (int pass = 0; pass < 3; pass++) { pen.beginPath(); pen.moveTo(a); pen.lineTo(b); pen.lineTo(c); strokeWith(pen, cols[pass], widths[pass] * s); }
	}

	static void leg(Pen& pen, const Rig& r, int i, float k) {
		edgedLimb(pen, r.hip[i], r.knee[i], r.foot[i], dressed::shade(goth_look::JEANS, k), 1.5f, r.scale);
		dressed::shoe(pen, r, i, dressed::shade(goth_look::BOOTS, k), 0.7f, 0.5f, 0.1f);
	}

	/// The band tee, from the neck to over the hips, its print across the chest (from the front).
	static void tee(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		const Frame f(r);
		if (!f.ok) return;
		const float topH = (side ? 2.0f : 3.0f) * s, botH = (side ? 1.9f : 2.8f) * s;
		const V2 top = r.neck + f.down * (0.8f * s), bottom = r.pelvis + f.thighs * (1.0f * s);
		pen.beginPath();
		pen.moveTo(top - f.across * topH); pen.lineTo(bottom - f.across * botH); pen.lineTo(bottom + f.across * botH); pen.lineTo(top + f.across * topH); pen.lineTo(top - f.across * topH);
		fillWith(pen, goth_look::TEE); strokeWith(pen, goth_look::EDGE, 0.7f * s);
		if (side) return;
		const V2 m = top + (bottom - top) * 0.45f;
		pen.beginPath(); pen.moveTo(m - f.across * (1.3f * s)); pen.lineTo(m + f.across * (1.3f * s)); strokeWith(pen, goth_look::PRINT, 0.9f * s);
	}

	/// Hair: chin length behind her head, a side fringe swept down over her right eye; dark eyes (one from the front)
	/// and dark lips.
	static void hairBack(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale, R = r.headR;
		const V2 c = r.headCentre;
		const bool side = r.view == VIEW_SIDE;
		const float back = side ? -r.facing : 0.0f;
		const float swing = std::max(-0.7f, std::min(0.7f, r.hairSwing));
		pen.beginPath();
		if (side) {
			pen.moveTo(c + V2(back * 0.1f * R, -R - 0.6f * s));
			pen.quadTo(c + V2(back * (R + 0.9f * s), -0.2f * R), c + V2(back * (R + 0.1f * s) + 0.5f * s * swing, R + 1.0f * s));
			pen.lineTo(c + V2(-back * 0.1f * R, R + 0.6f * s));
		}
		else {
			pen.moveTo(c + V2(-R - 0.9f * s, -0.4f * R)); pen.lineTo(c + V2(-R - 1.0f * s + 0.5f * s * swing, R + 1.2f * s));
			pen.lineTo(c + V2(R + 1.0f * s + 0.5f * s * swing, R + 1.2f * s)); pen.lineTo(c + V2(R + 0.9f * s, -0.4f * R));
		}
		fillWith(pen, goth_look::HAIR); strokeWith(pen, goth_look::EDGE, 0.7f * s);
	}

	static void hairFront(Pen& pen, const Rig& r) {
		using namespace dressed;
		const float s = r.scale, R = r.headR + 0.7f * s;   // out to the edge of the head ring
		const V2 c = r.headCentre;
		const bool side = r.view == VIEW_SIDE;
		const float f = side ? r.facing : 1.0f;
		auto rim = [&](float deg) { const float a = deg * PI_F / 180.0f; return c + V2(f * std::cos(a) * R, -std::sin(a) * R); };
		pen.beginPath();
		if (side) {
			pen.moveTo(rim(10.0f));
			for (int deg = 25; deg <= 235; deg += 15) pen.lineTo(rim((float) deg));
			pen.lineTo(c + V2(-f * 0.1f * R, 0.1f * R)); pen.lineTo(c + V2(f * 0.95f * R, 0.25f * R)); pen.lineTo(rim(10.0f));
		}
		else {
			pen.moveTo(rim(195.0f));
			for (int deg = 180; deg >= 0; deg -= 15) pen.lineTo(rim((float) deg));
			pen.lineTo(rim(-20.0f)); pen.lineTo(c + V2(0.1f * R, 0.35f * R)); pen.lineTo(c + V2(-0.6f * R, -0.35f * R)); pen.lineTo(rim(195.0f));
		}
		fillWith(pen, goth_look::HAIR); strokeWith(pen, goth_look::EDGE, 0.7f * s);
		const float hr = r.headR, y = 0.12f * hr;
		if (side) {
			pen.beginPath(); pen.circle(c + V2(f * 0.55f * hr, 0.32f * hr), 0.55f * s); fillWith(pen, goth_look::EYES);   // under the fringe's edge
			pen.beginPath(); pen.moveTo(c + V2(f * 0.55f * hr, 0.62f * hr)); pen.lineTo(c + V2(f * 0.85f * hr, 0.62f * hr)); strokeWith(pen, goth_look::LIPS, 0.7f * s);
			return;
		}
		pen.beginPath(); pen.circle(c + V2(-0.36f * hr, y), 0.55f * s); fillWith(pen, goth_look::EYES);   // the other is under the fringe
		pen.beginPath(); pen.moveTo(c + V2(-0.22f * hr, 0.6f * hr)); pen.lineTo(c + V2(0.22f * hr, 0.6f * hr)); strokeWith(pen, goth_look::LIPS, 0.8f * s);
	}

	void draw(Pen& pen, const Rig& r) const override {
		using namespace dressed;
		const float s = r.scale;
		const bool side = r.view == VIEW_SIDE;
		float skinNear[3], skinFar[3];
		skinColours(r, skinNear, skinFar);
		const Colour skin = {skinNear[0], skinNear[1], skinNear[2], 1.0f}, farSkin = {skinFar[0], skinFar[1], skinFar[2], 1.0f};
		hairBack(pen, r);
		if (side) {
			edgedLimb(pen, r.shoulder[1], r.elbow[1], r.hand[1], shade(goth_look::SLEEVES, goth_look::FAR), 1.4f, s); hand(pen, r.hand[1], farSkin, s);
			leg(pen, r, 1, goth_look::FAR);
		}
		leg(pen, r, 0, 1.0f);
		if (!side) leg(pen, r, 1, 1.0f);
		tee(pen, r);
		edgedLimb(pen, r.shoulder[0], r.elbow[0], r.hand[0], goth_look::SLEEVES, 1.4f, s); hand(pen, r.hand[0], skin, s);
		if (!side) { edgedLimb(pen, r.shoulder[1], r.elbow[1], r.hand[1], goth_look::SLEEVES, 1.4f, s); hand(pen, r.hand[1], skin, s); }
		head(pen, r, skin);
		if (r.stethoscope) drawStethoscope(pen, r);
		hairFront(pen, r);
		drawProps(pen, r);
	}
};

/// All characters, in menu order. Add new ones at the end.
static inline const std::vector<const Character*>& characters() {
	static StickMan stickMan;
	static Dancer dancer;
	static Disco disco;
	static LabCoat labCoat;
	static Nisse nisse;
	static Goth goth;
	static std::vector<const Character*> list = {&stickMan, &dancer, &disco, &labCoat, &nisse, &goth};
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
static const float MOON_LEGS[4] = {0.25f, -0.12f, 0.7f, 0.12f};   // bent leg's thigh, straight leg's thigh (slid back), bent knee, straight leg's thigh before it slides
static const float EARS_U0 = 2.58f, EARS_E0 = 2.07f, EARS_U1 = 2.5f, EARS_E1 = 2.15f;   // hands on the head (fitted to 0.03 px)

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

/// Standing on a module tapping a foot, hands on hips. Front view. beat 0..1: the foot comes down on 0 (the beat).
static inline Pose tap(float beat) {
	Pose p; p.view = VIEW_FRONT;
	p.upperArm[0] = p.upperArm[1] = 0.75f;
	p.elbow[0] = p.elbow[1] = -2.1f;         // hands back to the hips
	p.thigh[0] = 0.06f;
	const float k = std::max(0.0f, -std::sin(2.0f * PI_F * beat));   // rests, lifts in the second half, lands on the beat
	p.thigh[1] = 0.06f + 0.25f * k;
	p.knee[1] = 0.35f * k;                   // the tapping foot lifts
	return p;
}

/// A sharp pulse on the beat that fades over it: 1 at beat 0, about 0.05 at the end.
static inline float onBeat(float beat) { return std::exp(-3.0f * beat); }

/// For an arm moving from (ua, ea) to (ub, eb), front view: eb, or eb plus or minus a full turn, whichever keeps the
/// hand nearest the body on the way. The three look the same at the end, but the forearm turns a different way
/// round to get there: round the outside a stretched arm reaches 17 px out (34 px for both, more than 2 HP); round
/// the inside a rising hand comes up in front of the chest and a falling one down in front of the face.
static inline float inwardElbow(float ua, float ea, float ub, float eb) {
	const Dims d;
	float best = eb, bestReach = 1e9f;
	for (int k = -1; k <= 1; k++) {
		const float e = eb + 2.0f * PI_F * k;
		float reach = -1e9f;
		for (int i = 0; i <= 16; i++) {
			const float t = i / 16.0f, u = ua + (ub - ua) * t, f = u + ea + (e - ea) * t;
			reach = std::max(reach, d.upperArm * std::sin(u) + d.foreArm * std::sin(f));   // hand, outwards
		}
		if (reach < bestReach) { bestReach = reach; best = e; }
	}
	return best;
}

/// Rhythmic dance, front view: knees bounce on every beat, a four-move arm pattern (one move per beat), hips sway.
/// beat 0..1 within the beat, count = which beat.
static inline Pose danceRhythmic(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float k = onBeat(beat);
	p.thigh[0] = p.thigh[1] = 0.1f + 0.14f * k;
	p.knee[0] = p.knee[1] = 0.45f * k;       // knees give on the beat
	const float side = (count % 2 == 0) ? 1.0f : -1.0f;
	p.lean = 0.08f * side * (1.0f - beat * 0.5f);
	// Arm moves: right punch up, left punch up, elbows in, both up. Each is hit on its beat and held a moment, then
	// the arms move all through the rest of the beat into the next one. Moving in the first third and then holding
	// looked like a jump between poses.
	struct Arms { float u0, e0, u1, e1; };
	static const Arms moves[4] = {{0.5f, -1.5f, 2.75f, 0.1f}, {2.75f, 0.1f, 0.5f, -1.5f}, {0.8f, -2.0f, 0.8f, -2.0f}, {2.45f, 0.25f, 2.45f, 0.25f}};
	const Arms& a = moves[count % 4];
	const Arms& b = moves[(count + 1) % 4];   // the move on the next beat
	const float HOLD = 0.2f;
	const float e = std::max(0.0f, (beat - HOLD) / (1.0f - HOLD));
	const float t = e * e * (3.0f - 2.0f * e);
	// The forearms turn round the inside (see inwardElbow). Folding them in by whether the arm was above or below
	// the shoulder flipped a forearm as its arm passed the shoulder, a jerk in the middle of the move.
	const float e0 = inwardElbow(a.u0, a.e0, b.u0, b.e0), e1 = inwardElbow(a.u1, a.e1, b.u1, b.e1);
	p.upperArm[0] = a.u0 + (b.u0 - a.u0) * t; p.elbow[0] = a.e0 + (e0 - a.e0) * t;
	p.upperArm[1] = a.u1 + (b.u1 - a.u1) * t; p.elbow[1] = a.e1 + (e1 - a.e1) * t;
	return p;
}

// Floaty dance: shoulders and upper arms level, out to the sides; the forearms tilt up and down FLOAT_TILT rad, the
// right one FLOAT_LAG behind the left, a wave passing from hand to hand. He reaches 18.7 px each way: only where a
// cell either side of his two is free.
static const float FLOAT_TILT = 0.65f, FLOAT_LAG = 0.9f;
/// Floaty dance, front view. (Before, one arm rose as the other sank: the arms floated up and down.) phase 0..1 is
/// one full sway (there and back).
static inline Pose danceFloaty(float phase) {
	Pose p; p.view = VIEW_FRONT;
	const float w = 2.0f * PI_F * phase;
	const float s = std::sin(w);
	p.lean = 0.04f * s;
	p.head = -0.10f * std::sin(w - 0.5f * FLOAT_LAG);
	p.upperArm[0] = p.upperArm[1] = 0.5f * PI_F;   // level, out to the sides (measured in the world)
	p.elbow[0] = FLOAT_TILT * std::sin(w);              // left: + turns the forearm up
	p.elbow[1] = -FLOAT_TILT * std::sin(w - FLOAT_LAG);  // right: - turns it down
	p.thigh[0] = 0.06f + 0.1f * std::max(0.0f, s);
	p.thigh[1] = 0.06f + 0.1f * std::max(0.0f, -s);
	p.knee[0] = 0.25f * std::max(0.0f, s);
	p.knee[1] = 0.25f * std::max(0.0f, -s);
	return p;
}

/// Headbanging, side view. bend 0..1: leaning a little forward at the start (and back up at the end), knees a little
/// bent. nod 0..1: then only the head moves, down on the beat and up between. Arms hang loose: a fist up by the face
/// looked like a hand slapped to the forehead. Leaning 0.42 rad looked like being sick.
static inline Pose headbang(float beat, float facing, float bend, float nod) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	const float c = 0.5f + 0.5f * std::cos(2.0f * PI_F * beat);
	const float k = c * c;   // a short dip on the beat, up most of the time
	p.lean = 0.15f * bend;
	p.head = nod * (-0.25f + 0.85f * k);
	p.thigh[0] = 0.06f * bend; p.knee[0] = 0.15f * bend;
	p.thigh[1] = -0.04f * bend; p.knee[1] = 0.12f * bend;
	p.upperArm[0] = 0.12f + 0.06f * nod * k; p.elbow[0] = 0.2f;   // hanging, swaying a little with the head
	p.upperArm[1] = 0.04f; p.elbow[1] = 0.25f;
	return p;
}

/// Meeting another figure, side view, facing him. t in seconds over 2.4 s. kind 0: wave, high five at 1.2..1.8, a
/// happy bounce. 1: the same with a fist bump at chest height. 2: a bow (no touching).
static const float GREET_LENGTH = 2.4f;
static const float HIGH_FIVE_FROM = 1.2f, HIGH_FIVE_TO = 1.8f;
static inline Pose greet(float t, float facing, int kind = 0) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	p.thigh[0] = 0.05f; p.thigh[1] = -0.05f;
	p.upperArm[1] = 0.15f; p.elbow[1] = 0.3f;
	if (kind == 2) {   // the bow: down and up between 0.5 and 1.9 s, a hand across the belly
		const float k = std::sin(PI_F * std::max(0.0f, std::min(1.0f, (t - 0.5f) / 1.4f)));
		p.lean = 0.55f * k; p.head = 0.3f * k;
		p.upperArm[0] = 0.15f + 0.45f * k; p.elbow[0] = 0.3f + 1.2f * k;
		return p;
	}
	if (t < HIGH_FIVE_FROM) {
		const float w = std::sin(2.0f * PI_F * 2.0f * t);
		p.upperArm[0] = 2.5f; p.elbow[0] = 0.3f + 0.35f * w;      // waving high, just in front of his face
	}
	else if (t < HIGH_FIVE_TO) {
		if (kind == 1) { p.upperArm[0] = 1.5f; p.elbow[0] = 0.05f; }   // fist bump: arm straight out at chest height
		else { p.upperArm[0] = 2.2f; p.elbow[0] = 0.0f; }               // high five: hand up and forward
		p.lean = 0.05f;
	}
	else {
		const float k = std::sin(PI_F * std::min(1.0f, (t - HIGH_FIVE_TO) / (GREET_LENGTH - HIGH_FIVE_TO)));
		p.upperArm[0] = 0.4f; p.elbow[0] = 0.6f;
		p.thigh[0] = 0.05f + 0.25f * k; p.knee[0] = 0.5f * k;    // a little bounce
	}
	return p;
}

/// Standing under a module, waving up at it. Front view.
static inline Pose wave(float t, int arm) {
	Pose p; p.view = VIEW_FRONT;
	const float w = std::sin(2.0f * PI_F * 1.6f * t);
	const int other = 1 - arm;
	p.upperArm[arm] = 2.55f + 0.25f * w;   // one hand waves; two looked like cheering
	p.elbow[arm] = 0.25f * w;
	p.upperArm[other] = 0.15f; p.elbow[other] = 0.15f;
	p.thigh[0] = p.thigh[1] = 0.09f;
	p.shrug = 0.4f;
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

// ---- Helpers for blending and pairs ----

static inline float smooth01(float t) { t = std::max(0.0f, std::min(1.0f, t)); return t * t * (3.0f - 2.0f * t); }

/// Blend two poses of the same view (view and facing from a).
static inline Pose mix(const Pose& a, const Pose& b, float t) {
	Pose p = a;
	auto l = [t](float x, float y) { return x + (y - x) * t; };
	p.lean = l(a.lean, b.lean); p.head = l(a.head, b.head); p.shrug = l(a.shrug, b.shrug); p.lift = l(a.lift, b.lift); p.shift = l(a.shift, b.shift);
	for (int i = 0; i < 2; i++) {
		p.upperArm[i] = l(a.upperArm[i], b.upperArm[i]); p.elbow[i] = l(a.elbow[i], b.elbow[i]);
		p.thigh[i] = l(a.thigh[i], b.thigh[i]); p.knee[i] = l(a.knee[i], b.knee[i]);
	}
	return p;
}

/// Front view, left and right swapped: the partner in a pair dance.
static inline Pose mirror(const Pose& a) {
	Pose p = a;
	p.lean = -a.lean; p.head = -a.head; p.shift = -a.shift;
	for (int i = 0; i < 2; i++) {
		p.upperArm[i] = a.upperArm[1 - i]; p.elbow[i] = a.elbow[1 - i];
		p.thigh[i] = a.thigh[1 - i]; p.knee[i] = a.knee[1 - i];
	}
	return p;
}

// ---- Dance styles ----
// When he starts the rhythmic dance he picks one of these styles and keeps it for that dance. All front view, on the
// beat (beat 0..1 within it, count = which beat). Each stays within his two cells: at most 15 px either side of his
// feet (stick man, over 16 beats, mirrored too): rhythmic 12.8, twist 13.1, disco point 13.4, Charleston 9.1, pogo
// 13.1, floss 12.8, cabbage patch 12.3, raise the roof 13.5, lasso 11.4, Cossack 14.6. Checking the total width alone
// was not enough: the disco point and pogo arms swung out level on the way up (18.6 and 18.3 px to one side; see
// armSwing) and the Cossack's kick reached 18.9 (see its shift), into a module beside him.

enum DanceStyle { STYLE_RHYTHMIC, STYLE_TWIST, STYLE_DISCO_POINT, STYLE_CHARLESTON, STYLE_POGO, STYLE_FLOSS, STYLE_CABBAGE, STYLE_RAISE_ROOF, STYLE_LASSO, STYLE_COSSACK, NUM_STYLES };

// Arm angles are in the world (from hanging down, + outward); the forearm's own angle is upperArm + elbow. A forearm
// held at an absolute angle: elbow = abs - upperArm.
static inline float forearmAt(float upperArm, float abs) { return abs - upperArm; }
// A hand on the hip, and arms folded in front of the chest
static const float HIP_UPPER = 0.75f, HIP_FORE = -1.0f;
static const float FOLD_UPPER = 0.75f, FOLD_FORE = -1.55f;
// An arm swinging up past level, or down, reaches out sideways on the way: straight, the hand went 18.6 px out from
// his middle, into the cell beside his two. Bending the forearm along the way still left 14.2 to 17.7 px. So it goes
// in turns, as an arm does raising a fist: the forearm turns up first, then the upper arm swings with the forearm held
// up, then the forearm settles. The hand then stays 12.4 px out at most.
static const float SWING_FOREARM_UP = 2.94f;   // the forearm's absolute angle meanwhile: up, just out from straight up
/// Arm angles (absolute, from down, + outward) t of the way (0..1) from (u0, f0) to (u1, f1): sets upperArm and the
/// forearm's absolute angle.
static inline void armSwing(float u0, float f0, float u1, float f1, float t, float& upperArm, float& forearm) {
	const float a = smooth01(t / 0.35f), b = smooth01((t - 0.3f) / 0.45f), c = smooth01((t - 0.7f) / 0.3f);
	upperArm = u0 + (u1 - u0) * b;
	forearm = f0 + (SWING_FOREARM_UP - f0) * a;
	forearm += (f1 - SWING_FOREARM_UP) * c;
}

/// Twist: both knees to one side and the bent arms to the other, swapping each beat and gliding between.
static inline Pose danceTwist(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float sd = std::cos(PI_F * ((float) count + smooth01(beat)));   // +1 or -1 on the beats: knees to the right or left
	// Knees to screen right with sd > 0: leg 0 in (-), leg 1 out (+), shins back under the hips; plus a crouch
	p.thigh[0] = 0.25f - 0.35f * sd; p.knee[0] = 0.5f - 0.7f * sd;
	p.thigh[1] = 0.25f + 0.35f * sd; p.knee[1] = 0.5f + 0.7f * sd;
	p.lean = -0.10f * sd; p.head = 0.06f * sd;
	// Upper arms a little out, forearms level, pointing away from the knees
	for (int i = 0; i < 2; i++) {
		const float out = (i == 0) ? -sd : sd;   // + : this forearm points outward
		p.upperArm[i] = 0.5f;
		p.elbow[i] = forearmAt(p.upperArm[i], 0.45f * PI_F * out);
	}
	return p;
}

/// Disco point: the right hand (arm 1) points up and out on one beat, down across the body on the next; the left
/// hand stays on the hip. A knee pops in with each point.
static inline Pose danceDiscoPoint(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const bool up = (count % 2 == 0);
	const float t = smooth01(beat / 0.25f);   // there in the first quarter of the beat, then held
	const float UP_U = 2.5f, UP_F = 2.5f, DOWN_U = -0.35f, DOWN_F = -0.6f;   // pointing up and out; down across the body (absolute)
	float u, f;
	if (up) armSwing(DOWN_U, DOWN_F, UP_U, UP_F, t, u, f);
	else armSwing(UP_U, UP_F, DOWN_U, DOWN_F, t, u, f);
	p.upperArm[1] = u; p.elbow[1] = forearmAt(u, f);
	p.upperArm[0] = HIP_UPPER; p.elbow[0] = forearmAt(HIP_UPPER, HIP_FORE);
	const float s = up ? 1.0f : -1.0f;
	p.lean = 0.06f * s * (2.0f * t - 1.0f);
	p.head = 0.10f * s * t;
	p.thigh[0] = p.thigh[1] = 0.08f;
	p.knee[up ? 0 : 1] = 0.45f * t; p.knee[up ? 1 : 0] = 0.45f * (1.0f - t);
	return p;
}

/// Charleston, the bee's knees: crouched, the knees close and open each beat; the hands rest on them, crossing over
/// to the other knee as they close.
static inline Pose danceCharleston(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float open = 0.5f + 0.5f * std::cos(PI_F * ((float) count + smooth01(beat)));   // 1 open, 0 closed
	const float thigh = -0.15f + 0.6f * open, shin = 0.25f - 0.45f * open;               // thighs out, shins back in
	for (int i = 0; i < 2; i++) {
		p.thigh[i] = thigh; p.knee[i] = thigh - shin;
		p.upperArm[i] = -0.10f + 0.45f * open;   // in (crossed) when the knees close
		p.elbow[i] = -0.35f + 0.35f * open;
	}
	p.head = 0.12f * std::sin(PI_F * ((float) count + beat));
	return p;
}

/// Pogo: straight up on every beat, 7 px, legs together, arms stiff at the sides; a fist goes up on every fourth.
static inline Pose dancePogo(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float air = std::max(0.0f, std::sin(PI_F * std::min(1.0f, beat / 0.75f)));   // off the rail for 3/4 of the beat
	p.lift = 7.0f * air;
	const float land = std::max(0.0f, 1.0f - beat / 0.12f) + std::max(0.0f, (beat - 0.85f) / 0.15f);   // knees give as he lands
	for (int i = 0; i < 2; i++) {
		p.thigh[i] = 0.02f + 0.25f * land; p.knee[i] = 0.5f * land;
		p.upperArm[i] = 0.12f + 0.25f * air;
	}
	p.head = ((count % 2) ? 0.15f : -0.15f) * air;
	// The fist goes up over the start of every fourth beat and down over the start of the next (it snapped down).
	// Straight up at 2.6: at 2.9 it went through his head.
	const float FIST_U = 2.6f, FIST_F = 2.7f;
	float u, f;
	if (count % 4 == 3) {
		armSwing(p.upperArm[1], p.upperArm[1], FIST_U, FIST_F, beat / 0.25f, u, f);
		p.upperArm[1] = u; p.elbow[1] = forearmAt(u, f);
	}
	else if (count % 4 == 0 && count > 0 && beat < 0.25f) {
		armSwing(FIST_U, FIST_F, p.upperArm[1], p.upperArm[1], beat / 0.25f, u, f);
		p.upperArm[1] = u; p.elbow[1] = forearmAt(u, f);
	}
	return p;
}

/// Floss: straight arms swing low to one side as the hips go to the other, a side per beat.
static inline Pose danceFloss(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float sd = std::sin(PI_F * ((float) count + beat));   // + : arms to screen left (arm 0 out, arm 1 in)
	p.upperArm[0] = 0.12f + 0.65f * sd; p.upperArm[1] = 0.12f - 0.65f * sd;
	p.thigh[0] = 0.10f - 0.18f * sd; p.thigh[1] = 0.10f + 0.18f * sd;   // hips to the right: he leans back over them
	p.knee[0] = p.knee[1] = 0.1f;
	p.lean = 0.10f * sd; p.head = -0.08f * sd;
	return p;
}

/// Cabbage patch: fists in front of the chest stirring round, one circle per two beats, elbows out; the body rocks
/// with them and the knees bob.
static inline Pose danceCabbage(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float a = PI_F * ((float) count + beat);
	const float cx = std::cos(a), cy = std::sin(a);
	// Both hands go the same way on screen: arm 0's outward is screen left, arm 1's screen right
	p.upperArm[0] = 1.0f - 0.25f * cx + 0.15f * cy; p.upperArm[1] = 1.0f + 0.25f * cx + 0.15f * cy;
	p.elbow[0] = forearmAt(p.upperArm[0], -1.25f + 0.35f * cx); p.elbow[1] = forearmAt(p.upperArm[1], -1.25f - 0.35f * cx);
	p.lean = 0.07f * cx; p.head = 0.05f * cx;
	for (int i = 0; i < 2; i++) { p.thigh[i] = 0.12f; p.knee[i] = 0.25f + 0.15f * (0.5f + 0.5f * cy); }
	return p;
}

/// Raise the roof: palms push up above the head on each beat, elbows out, and sink back by the next; knees bob.
static inline Pose danceRaiseRoof(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float push = (beat < 0.18f) ? smooth01(beat / 0.18f) : 1.0f - smooth01((beat - 0.4f) / 0.6f);
	for (int i = 0; i < 2; i++) {
		p.upperArm[i] = 1.35f + 0.75f * push; p.elbow[i] = forearmAt(p.upperArm[i], 2.85f + 0.2f * push);   // forearms up
		p.thigh[i] = 0.1f; p.knee[i] = 0.4f * (1.0f - push);
	}
	p.head = ((count % 2) ? 0.1f : -0.1f) * push;
	return p;
}

/// Lasso: the right hand circles over his head once a beat, the left on the hip, hopping from foot to foot.
static inline Pose danceLasso(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const float a = 2.0f * PI_F * ((float) count + beat);
	// Elbow high, the forearm sweeping over the head: with the upper arm at 2.55 the hand swept through it
	p.upperArm[1] = 2.75f; p.elbow[1] = forearmAt(2.75f, PI_F + 0.15f + 0.75f * std::cos(a));
	p.upperArm[0] = HIP_UPPER; p.elbow[0] = forearmAt(HIP_UPPER, HIP_FORE);
	const int up = (count % 2) ? 0 : 1;   // this knee comes up
	const float k = std::sin(PI_F * beat);
	p.thigh[up] = 0.15f + 0.55f * k; p.knee[up] = 1.4f * k;
	p.thigh[1 - up] = 0.05f;
	p.lift = 2.0f * k;
	p.lean = (up ? -0.05f : 0.05f) * k;
	return p;
}

/// Cossack: squatting, arms folded, a heel shoots out on each beat, the legs taking turns, his weight going over the
/// other way. The squatting foot is 11.0 px below the hip, and so is the heel of the leg straight out at 0.95 rad:
/// kicked higher, the straight leg reached lower than the squatting one and he stood on it. Out further, or squatting
/// wider, it is more than his two cells.
static inline Pose danceCossack(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	const int kick = count % 2;
	const float k = std::sin(PI_F * std::min(1.0f, beat / 0.7f));
	const float SQUAT_THIGH = 0.9f, SQUAT_KNEE = 1.9f, KICK_THIGH = 0.95f;
	for (int i = 0; i < 2; i++) {
		const float kk = (i == kick) ? k : 0.0f;
		p.thigh[i] = SQUAT_THIGH + (KICK_THIGH - SQUAT_THIGH) * kk;
		p.knee[i] = SQUAT_KNEE * (1.0f - kk);
		p.upperArm[i] = FOLD_UPPER; p.elbow[i] = forearmAt(FOLD_UPPER, FOLD_FORE);
	}
	p.head = (kick ? 0.08f : -0.08f) * k;
	p.shift = (kick ? -4.0f : 4.0f) * k;   // his weight over, away from the kick: 14.6 px out either side, not 18.9
	return p;
}

/// The rhythmic dance in one of the styles.
static inline Pose dance(int style, float beat, uint32_t count) {
	switch (style) {
		case STYLE_TWIST: return danceTwist(beat, count);
		case STYLE_DISCO_POINT: return danceDiscoPoint(beat, count);
		case STYLE_CHARLESTON: return danceCharleston(beat, count);
		case STYLE_POGO: return dancePogo(beat, count);
		case STYLE_FLOSS: return danceFloss(beat, count);
		case STYLE_CABBAGE: return danceCabbage(beat, count);
		case STYLE_RAISE_ROOF: return danceRaiseRoof(beat, count);
		case STYLE_LASSO: return danceLasso(beat, count);
		case STYLE_COSSACK: return danceCossack(beat, count);
		default: return danceRhythmic(beat, count);
	}
}

/// Standing still. Side view.
static inline Pose standSide(float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	p.upperArm[0] = 0.1f; p.upperArm[1] = -0.1f; p.elbow[0] = p.elbow[1] = 0.2f;
	return p;
}

/// Standing still. Front view.
static inline Pose standFront() {
	Pose p; p.view = VIEW_FRONT;
	p.upperArm[0] = p.upperArm[1] = 0.15f; p.elbow[0] = p.elbow[1] = 0.15f;
	return p;
}

// ---- Robot dance, moonwalk, conducting ----

/// Robot dance, front view: stiff poses that snap into place on each beat (in its first 12 %) and hold; the head
/// ticks from side to side and a knee pops on the off-beat.
static inline Pose robot(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT;
	struct Arms { float u0, e0, u1, e1; };
	static const Arms moves[4] = {
		{1.57f, 1.57f, 1.57f, 1.57f},     // upper arms out, forearms up
		{1.57f, 1.57f, 1.57f, -1.57f},    // one forearm up, one down
		{0.8f, -2.37f, 0.8f, -2.37f},     // forearms across the belly
		{1.57f, -1.57f, 1.57f, 1.57f}};   // the other one up
	const Arms& a = moves[(count + 3) % 4];   // the move before
	const Arms& b = moves[count % 4];
	const float t = smooth01(beat / 0.12f);
	const float e0 = inwardElbow(a.u0, a.e0, b.u0, b.e0), e1 = inwardElbow(a.u1, a.e1, b.u1, b.e1);
	p.upperArm[0] = a.u0 + (b.u0 - a.u0) * t; p.elbow[0] = a.e0 + (e0 - a.e0) * t;
	p.upperArm[1] = a.u1 + (b.u1 - a.u1) * t; p.elbow[1] = a.e1 + (e1 - a.e1) * t;
	const float tick = (count % 2) ? 0.12f : -0.12f;
	p.head = -tick + 2.0f * tick * t;
	const float pop = smooth01((beat - 0.5f) / 0.06f) * (1.0f - smooth01((beat - 0.8f) / 0.06f));
	p.thigh[0] = p.thigh[1] = 0.04f;
	p.knee[count % 2] = 0.4f * pop;
	return p;
}

/// Moonwalk, side view: one knee bent with the heel up, the other leg straight and sliding back; they swap on each
/// beat. The body glides backwards: Figure moves him.
static inline Pose moonwalk(float beat, uint32_t count, float facing) {
	Pose p = standSide(facing);
	p.lean = 0.08f;
	// The legs swap in the first quarter of each beat; then, as in the real thing, the straight leg's foot slides
	// back flat under him while the bent one rests on its toes. Swapping only (in 0.15 of the beat), the legs stood
	// still for the rest of it while he glided: on a slow beat, a second at a time.
	const float t = smooth01(beat / 0.25f), slide = smooth01((beat - 0.25f) / 0.75f);
	const int bent = (int) (count % 2), straight = 1 - bent;
	const float fwd = MOON_LEGS[0], back = MOON_LEGS[1], bend = MOON_LEGS[2], under = MOON_LEGS[3];
	p.thigh[bent] = fwd * t + back * (1.0f - t); p.knee[bent] = bend * t + 0.05f * (1.0f - t);
	p.thigh[straight] = under * t + fwd * (1.0f - t) + (back - under) * slide; p.knee[straight] = 0.05f * t + bend * (1.0f - t);
	p.upperArm[0] = 0.15f + 0.08f * std::sin(PI_F * beat); p.elbow[0] = 0.7f;   // arms loose and close
	p.upperArm[1] = -0.25f; p.elbow[1] = 0.6f;
	return p;
}

/// Conducting 4/4, front view. Both arms stay up, at or above the shoulders, and move only a little: the baton in
/// his right hand (arm 0, on screen left) beats down, in, out, up, each stroke speeding up into its beat with a
/// small flick back. The left hand comes up a little more on beats 7 and 8 of every 8, to cue.
static inline Pose conduct(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT; p.baton = true;
	// Baton direction on beats 1..4 (from straight up, + towards screen right = inwards for this hand). Down to 1.9,
	// just under level: at 2.7 it hung down below his hand and across his face. Out to -0.5: at -0.75 the tip went
	// 16.0 px out from the middle of him, past his two cells; now 14.5.
	static const float keys[4] = {1.9f, 1.2f, -0.5f, 0.0f};
	const float from = keys[count % 4], to = keys[(count + 1) % 4];
	const float k = beat * beat;   // speeding up into the beat
	const float flick = 0.2f * std::sin(PI_F * std::min(1.0f, beat / 0.3f));
	const float a = from + (to - from) * k;
	p.batonAngle = a - flick * ((a > 0.0f) ? 1.0f : -1.0f);   // flicks back towards up
	// Right arm: upper arm a little above level, forearm up; the hand follows the baton by a px or two
	p.upperArm[0] = 1.85f - 0.06f * std::cos(p.batonAngle);
	p.elbow[0] = 1.45f + 0.12f * std::sin(p.batonAngle);
	// Left arm up too, palm towards the players; a little higher to cue
	const float cue = smooth01(((float) (count % 8) + beat - 6.0f) / 0.5f) * (1.0f - smooth01(((float) (count % 8) + beat - 7.6f) / 0.4f));
	p.upperArm[1] = 1.75f + 0.3f * cue; p.elbow[1] = 1.15f + 0.2f * cue;
	p.head = 0.05f * (1.0f - beat);
	return p;
}

// ---- Drums, Rad, peeking ----

/// Air drumming, front view, a stick in each hand: each hand hits once a beat, half a beat apart, coming down
/// from in front of the chest; knees give and the head nods on the beat.
static inline Pose airDrums(float beat, uint32_t count) {
	Pose p; p.view = VIEW_FRONT; p.sticks = true;
	for (int i = 0; i < 2; i++) {
		// Hands take turns, each hitting on its own half beat: up slow, down fast. Elbows out, the forearm swinging
		// up from the elbow: the hand goes from the hip to beside the head (2.7 px out from it). The stick turns at
		// the wrist by the outside, from down-and-in to up: following the forearm it crossed his face on the way
		const float ph = std::fmod(beat + 0.5f * i, 1.0f);   // 0 = the hit
		const float lift = (ph < 0.75f) ? smooth01(ph / 0.75f) : 1.0f - smooth01((ph - 0.75f) / 0.25f);
		p.upperArm[i] = 0.6f + 0.5f * lift;
		const float f = -0.5f - 2.25f * lift;                 // forearm angle: -0.5 down and in, -2.75 up, a little in
		p.elbow[i] = f - p.upperArm[i];
		p.stickAngle[i] = -0.5f + 3.98f * lift;              // -0.5 down and in, 3.48 up and a little in
	}
	// Bars of four: a crash on the last beat, the right stick up high and out
	if (count % 4 == 3) {
		const float c = smooth01(std::sin(PI_F * beat));
		// The elbow goes to 0.9 the long way round (- 2 pi), so the forearm turns up by the inside: blended the short
		// way it swung out level and the crash was 33.6 px wide
		p.upperArm[1] += (2.0f - p.upperArm[1]) * c; p.elbow[1] += (0.9f - 2.0f * PI_F - p.elbow[1]) * c;
		p.stickAngle[1] += (2.9f - p.stickAngle[1]) * c;
	}
	const float k = std::exp(-3.0f * beat);
	p.thigh[0] = p.thigh[1] = 0.06f + 0.1f * k;
	p.knee[0] = p.knee[1] = 0.3f * k;
	p.head = 0.08f * std::sin(2.0f * PI_F * beat);   // nodding along
	return p;
}

/// Startled by a Rad: hands up by his face, head back a little. Side view. k 0..1 into it.
static inline Pose startle(float k, float facing) {
	Pose p = standSide(facing);
	// The elbows bend first, so the hands come up close to him instead of swinging out: 14.7 px wide at most (14.5
	// coming from listening, chest piece in hand), so it fits in a 1 HP gap
	const float e = std::min(1.0f, 6.0f * k);
	p.lean = -0.03f * k; p.head = -0.12f * k;
	p.upperArm[0] = 0.1f + 0.4f * k; p.elbow[0] = 0.2f + 2.3f * e;
	p.upperArm[1] = -0.1f + 0.4f * k; p.elbow[1] = 0.2f + 2.4f * e;
	return p;
}

/// Peeking out from behind a module's side, front view. out 0..1: leaning out sideways, head tipped, a hand on the
/// module's edge. side: +1 the module is to his right (he leans out to the left).
static inline Pose peek(float out, float side, float t) {
	Pose p = standFront();
	p.lean = -side * 0.55f * out;
	p.head = -side * (0.2f + 0.08f * std::sin(2.5f * t)) * out;   // looking around a little
	// The other hand grips the module's edge beside his face, 1.3 px of it showing, elbow up behind the module
	// (solved for the full lean); the arm on the open side tucks in behind him
	const int open = (side > 0.0f) ? 0 : 1, grip = 1 - open;   // arm 0 is on screen left
	const Pose rest = standFront();
	p.upperArm[grip] = rest.upperArm[grip] + (-2.75f - rest.upperArm[grip]) * out;
	p.elbow[grip] = rest.elbow[grip] + (2.01f - rest.elbow[grip]) * out;
	p.upperArm[open] = rest.upperArm[open] + (-0.3f - rest.upperArm[open]) * out;
	p.elbow[open] = rest.elbow[open] * (1.0f - out);
	return p;
}

/// Juggling three balls, facing us: elbows out, forearms in, the hands scooping in turn (each throws every other
/// throw, a little higher as it throws). u: throws so far; from stop on the hands hold still. miss: the ball thrown
/// last before stop is missed and drops.
static inline Pose juggle(float u, float stop, bool miss) {
	Pose p = standFront();
	p.juggle = u; p.juggleStop = miss ? stop : 1e9f;
	const float uh = std::min(u, stop);
	for (int i = 0; i < 2; i++) {
		const float lift = std::cos(PI_F * (uh - (float) i));   // 1 as hand i throws (hand 0 on even throws)
		p.upperArm[i] = 1.1f - 0.1f * lift;
		p.elbow[i] = (-1.45f - 0.25f * lift) - p.upperArm[i];
	}
	return p;
}

/// Squatting down facing us, knees out, k 0..1 (for picking something up off the rail): the shoulders come down
/// from 31 px over the rail to 17 (leaning 0.55 to the side), so a hand reaches the rail.
static inline void squatFront(Pose& p, float k) {
	for (int i = 0; i < 2; i++) { p.thigh[i] = 1.1f * k; p.knee[i] = 2.5f * k; }
}

/// Reading, sitting cross-legged: both hands in front of his chest holding a book, head tipped over it.
static inline void readArms(Pose& p) {
	for (int i = 0; i < 2; i++) { p.upperArm[i] = 0.8f; p.elbow[i] = -1.5f - 0.8f; }
	p.head = 0.1f;
}

/// Taking a selfie, facing us, t seconds in: phone up (0.6 s), a picture with his head tipped one way (flash at
/// 1.4 s), one the other way (2.6 s), then the phone down in front of him to look at them, and his arm down (5.5 s).
static const float SELFIE_LENGTH = 5.5f;
static inline Pose selfie(float t) {
	Pose p = standFront();
	p.phone = true;
	const float up = smooth01(t / 0.6f) * (1.0f - smooth01((t - 3.0f) / 0.5f));
	const float look = smooth01((t - 3.0f) / 0.5f) * (1.0f - smooth01((t - 5.0f) / 0.5f));
	// Arm 1 (screen right) brings the phone up in front of him: the elbow bends first, the forearm turning up across
	// his chest, then the upper arm lifts. Raised straight out to the side, the arm swept out level, 17 px from his
	// middle, past the 2 HP he stands in. To look at the pictures: the phone in front of his chest.
	const float bend = smooth01(up / 0.35f), lift = smooth01((up - 0.15f) / 0.85f);
	p.upperArm[1] = 0.1f + 2.5f * lift + 0.6f * look;
	const float forearm = 0.2f + (-2.9f - 0.2f) * bend - 0.48f * lift - 0.8f * look;   // from straight down, + out
	p.elbow[1] = forearm - p.upperArm[1];
	// The other hand on his hip while posing
	p.upperArm[0] = 0.1f + 0.5f * up; p.elbow[0] = 0.1f - 2.0f * up;
	p.head = up * ((t < 1.8f) ? 0.18f : -0.12f) * smooth01((t - 0.5f) / 0.3f) + 0.12f * look;
	p.flash = std::max(0.0f, 1.0f - std::fabs(t - 1.4f) / 0.15f) + std::max(0.0f, 1.0f - std::fabs(t - 2.6f) / 0.15f);
	return p;
}

// ---- Playing catch, from the side, facing each other ----
/// Holding the ball at his waist, ready.
static inline Pose catchHold(float facing) {
	Pose p = standSide(facing);
	p.upperArm[0] = 0.35f; p.elbow[0] = 1.1f; p.upperArm[1] = 0.25f; p.elbow[1] = 0.9f;
	return p;
}
/// An underhand toss with the near arm: back (k 0..0.5), then forward and up to let go (k 1).
static inline Pose catchThrow(float k, float facing) {
	Pose p = catchHold(facing);
	const float back = smooth01(k / 0.5f), fwd = smooth01((k - 0.5f) / 0.5f);
	p.upperArm[0] = 0.35f + (-0.6f - 0.35f) * back + (1.5f + 0.6f) * fwd;
	p.elbow[0] = 1.1f + (0.2f - 1.1f) * back + (0.3f - 0.2f) * fwd;
	p.lean = 0.06f * fwd;
	return p;
}
/// Hands out in front to catch (k 0..1).
static inline Pose catchReady(float k, float facing) {
	Pose p = catchHold(facing);
	for (int i = 0; i < 2; i++) { p.upperArm[i] += (1.05f - p.upperArm[i]) * k; p.elbow[i] += (0.55f - p.elbow[i]) * k; }
	return p;
}

/// Sitting on an edge with a fishing rod: both hands forward on it, lifting as he strikes (strike 0..1). Hands 6 px
/// out past the edge: with the rod at 0.85 its tip is 13.5 px out, inside the empty cell over the drop (15 px).
static inline void fishArms(Pose& p, float strike) {
	for (int i = 0; i < 2; i++) { p.upperArm[i] = 0.15f + 0.35f * strike; p.elbow[i] = 1.25f; }
}

// ---- Too loud, and asleep ----

/// Hands over his ears, leaning back from the module, head shaking. Side view.
static inline Pose ears(float t, float facing) {
	Pose p = standSide(facing);
	p.lean = -0.18f;
	p.head = -0.1f + 0.06f * std::sin(25.0f * t);
	p.upperArm[0] = EARS_U0; p.elbow[0] = EARS_E0;
	p.upperArm[1] = EARS_U1; p.elbow[1] = EARS_E1;
	p.thigh[0] = 0.1f; p.knee[0] = 0.2f; p.thigh[1] = -0.1f; p.knee[1] = 0.1f;
	return p;
}

// ---- Sitting ----

/// On a module's side edge, facing out over the drop: thighs along the top, legs hanging, feet swinging in turn.
/// swing 0..1 is one swing of each foot. t in seconds, for looking around.
static inline Pose sitEdge(float t, float swing, float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	p.lean = 0.05f + 0.03f * std::sin(0.7f * t);
	p.head = 0.12f * std::sin(0.45f * t) - 0.05f;   // looks around, slowly
	for (int i = 0; i < 2; i++) {
		p.thigh[i] = 0.5f * PI_F - 0.08f;
		const float shin = 0.35f * std::sin(2.0f * PI_F * swing + i * PI_F) + 0.1f;
		p.knee[i] = p.thigh[i] - shin;
	}
	p.upperArm[0] = -0.45f; p.elbow[0] = 0.35f;   // hands on the edge beside the hips
	p.upperArm[1] = -0.55f; p.elbow[1] = 0.45f;
	return p;
}

/// Cross-legged on a module top, front view, swaying a little. Knees out, shins in and nearly flat, so the legs stay
/// above the module's top edge (he is drawn behind it).
static inline Pose sitCross(float t) {
	Pose p; p.view = VIEW_FRONT;
	p.lean = 0.05f * std::sin(0.9f * t); p.head = -0.06f * std::sin(0.9f * t + 0.5f);
	for (int i = 0; i < 2; i++) { p.thigh[i] = 1.3f; p.knee[i] = 2.75f; }
	for (int i = 0; i < 2; i++) { p.upperArm[i] = 0.5f; p.elbow[i] = -0.1f; }   // hands on the thighs
	return p;
}

// ---- Jumping a gap, and forgetting to ----

/// Crouched: before taking off, and landing.
static inline Pose jumpCrouch(float facing) {
	Pose p = standSide(facing);
	p.lean = 0.35f;
	for (int i = 0; i < 2; i++) { p.thigh[i] = 0.7f; p.knee[i] = 1.3f; }
	p.upperArm[0] = -0.7f; p.upperArm[1] = -0.6f; p.elbow[0] = p.elbow[1] = 0.3f;
	return p;
}

/// In the air, k 0..1 through the flight: tucked with arms up, then reaching for the landing.
static inline Pose jumpAir(float k, float facing) {
	Pose up = standSide(facing);
	up.lean = 0.15f; up.thigh[0] = 1.0f; up.knee[0] = 1.5f; up.thigh[1] = 0.4f; up.knee[1] = 1.2f;
	up.upperArm[0] = 2.3f; up.upperArm[1] = 2.0f; up.elbow[0] = up.elbow[1] = 0.3f;
	Pose down = standSide(facing);
	down.lean = 0.1f; down.thigh[0] = 0.6f; down.knee[0] = 0.5f; down.thigh[1] = 0.3f; down.knee[1] = 0.6f;
	down.upperArm[0] = 1.4f; down.upperArm[1] = 1.2f; down.elbow[0] = down.elbow[1] = 0.2f;
	return mix(up, down, smooth01(k));
}

/// Out over the gap, he notices: looks down. k 0..1 into the look.
static inline Pose lookDown(float k, float facing) {
	Pose p = standSide(facing);
	p.head = 0.9f * k; p.lean = 0.12f * k;
	p.upperArm[0] = 0.5f; p.upperArm[1] = 0.4f;
	return p;
}

/// ...and looks at you. Front view, shoulders up, a little shake of the head.
static inline Pose oops(float t) {
	Pose p = standFront();
	p.upperArm[0] = p.upperArm[1] = 0.6f; p.elbow[0] = p.elbow[1] = 0.6f;
	p.shrug = 1.0f; p.head = 0.06f * std::sin(14.0f * t);
	return p;
}

/// Falling, side view: arms up, wiggling, legs kicking. Side-on and 12 px wide, so it fits a 1 HP gap (from the
/// front the dancer's dress alone is 16 px wide; bigger kicks made it 17.7 px).
static inline Pose fallFlail(float t, float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	const float w = 2.0f * PI_F * 5.0f * t;
	p.upperArm[0] = 2.95f + 0.12f * std::sin(w); p.upperArm[1] = 3.2f + 0.12f * std::sin(w + 2.0f);
	p.elbow[0] = 0.15f * std::sin(w + 1.0f); p.elbow[1] = 0.15f * std::sin(w + 3.0f);
	p.thigh[0] = 0.12f * std::sin(w + 0.5f); p.thigh[1] = -0.12f * std::sin(w + 0.5f);
	p.knee[0] = 0.3f + 0.1f * std::sin(w); p.knee[1] = 0.3f - 0.1f * std::sin(w);
	return p;
}

/// Landed in a heap: sitting on the rail hugging his knees, head wobbling. Side view, 14.1 px wide with its lines,
/// for a 1 HP gap.
static inline Pose dazed(float t, float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	p.lean = -0.05f; p.head = 0.15f * std::sin(6.0f * t);
	p.thigh[0] = 2.75f; p.knee[0] = 3.1f; p.thigh[1] = 2.65f; p.knee[1] = 3.05f;   // knees up to the chest, feet flat
	p.upperArm[0] = p.upperArm[1] = 0.2f; p.elbow[0] = p.elbow[1] = 0.5f;   // hands on the shins
	return p;
}

/// Landing from a fall, and getting up from the heap, in a tight spot: a squat leaning forward, shins upright, feet
/// under him. Within 15 px
/// (going straight from the heap to standing swung the legs out level, 9 px behind the modules of a 1 HP gap).
static inline Pose getUp(float facing) {
	Pose p = standSide(facing);
	p.lean = 0.35f;
	for (int i = 0; i < 2; i++) { p.thigh[i] = 1.25f; p.knee[i] = 1.3f; }
	p.upperArm[0] = 0.25f; p.upperArm[1] = 0.15f; p.elbow[0] = p.elbow[1] = 0.2f;   // hands near the knees
	return p;
}

// ---- Over to another island: hanging from the rail and dropping, or a ladder up ----

/// Squatting low on the rail, leaning over, hands on it in front of his toes, about to lower himself over. Side
/// view, 23 px wide (with hands on the rail no narrower squat was found): drops are only made with the cells beside
/// him free.
static inline Pose dropCrouch(float facing) {
	Pose p = getUp(facing);
	p.head = 0.4f; p.lean = 0.8f;
	for (int i = 0; i < 2; i++) { p.thigh[i] = 2.0f; p.knee[i] = 2.05f; }
	p.upperArm[0] = 0.1f; p.upperArm[1] = 0.0f; p.elbow[0] = p.elbow[1] = 0.0f;
	return p;
}

/// Hanging from the rail by his hands, arms straight up, legs dangling and swinging a little, looking down. Side view.
static inline Pose hang(float t, float facing) {
	Pose p; p.view = VIEW_SIDE; p.facing = facing;
	const float w = 2.0f * PI_F * 0.8f * t;
	p.head = 0.45f;
	p.upperArm[0] = p.upperArm[1] = PI_F - 0.06f; p.elbow[0] = p.elbow[1] = 0.0f;
	p.thigh[0] = 0.12f * std::sin(w); p.thigh[1] = 0.12f * std::sin(w + 0.6f);
	p.knee[0] = 0.15f; p.knee[1] = 0.25f;
	return p;
}

/// Let go: dropping, arms still up, knees bending ready for the landing. k 0..1 through the fall.
static inline Pose dropping(float k, float facing) {
	Pose p = hang(0.0f, facing);
	const float b = smooth01(k);
	p.head = 0.45f - 0.2f * b;
	p.upperArm[0] = p.upperArm[1] = PI_F - 0.06f - 0.5f * b; p.elbow[0] = p.elbow[1] = 0.3f * b;
	for (int i = 0; i < 2; i++) { p.thigh[i] = 0.45f * b; p.knee[i] = 0.25f + 0.55f * b; }
	return p;
}

static const float HOLD_ARM[4] = {0.3f, 0.15f, 2.4f, 2.5f};   // upper arms, forearms: hands up by his chest, 5 px ahead
/// Holding the ladder in front of him with both hands (pulling it out, or up after him); up: looking up it, else down.
static inline Pose ladderHold(float facing, bool up) {
	Pose p = standSide(facing);
	p.head = up ? -0.25f : 0.55f;
	p.upperArm[0] = HOLD_ARM[0]; p.upperArm[1] = HOLD_ARM[1]; p.elbow[0] = HOLD_ARM[2]; p.elbow[1] = HOLD_ARM[3];
	return p;
}

/// Back on his feet, shaking it off. t in seconds; the shake fades over 0.6 s.
static inline Pose shakeHead(float t, float facing) {
	Pose p = standSide(facing);
	p.head = 0.25f * std::sin(2.0f * PI_F * 3.0f * t) * (1.0f - smooth01(t / 0.6f));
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
	enum Kind { PLAIN = 0, DRUM = 1, RAD = 2 };
	std::vector<uint8_t> kinds;     // per module, from the Rack side; missing means PLAIN
	Kind kindOf(int i) const { return (i >= 0 && i < (int) kinds.size()) ? (Kind) kinds[(size_t) i] : PLAIN; }
	std::vector<uint8_t> plugged;   // per module: 1 if a cable was plugged into it or pulled out this frame
	bool pluggedNow(int i) const { return i >= 0 && i < (int) plugged.size() && plugged[(size_t) i]; }
	// Per module: seconds nothing has moved on its connected outputs or inputs, from the Rack side. Missing: busy.
	std::vector<float> stillFor;
	float stillOf(int i) const { return (i >= 0 && i < (int) stillFor.size()) ? stillFor[(size_t) i] : 0.0f; }
	// A quiet corner: the modules within NAP_NEAR cells of a spot, in its row and the row under it
	static const int NAP_NEAR = 10;
	/// Seconds all the modules around cells c, c + 1 of row r have been still (see NAP_NEAR): the least of theirs.
	float stillAround(int c, int r) const {
		float least = 1e9f;
		bool any = false;
		for (int rr = r; rr <= r + 1; rr++) for (int cc = c - NAP_NEAR; cc <= c + 1 + NAP_NEAR; cc++) {
			const int m = moduleAt(cc, rr);
			if (m >= 0) { least = std::min(least, stillOf(m)); any = true; }
		}
		return any ? least : 0.0f;
	}
	// Where the other figures stand, and where those walking are going (their feet, rack px), from the Rack side
	std::vector<V2> others;
	/// Someone else stands, or is going to, on cells c0..c1 of row r (or half a cell beside them).
	bool takenBy(int c0, int c1, int r) const {
		const float rail = (r + 1) * rowPx;
		for (const V2& o : others) if (std::fabs(o.y - rail) < 1.0f && o.x > (c0 - 0.5f) * HP && o.x < (c1 + 1.5f) * HP) return true;
		return false;
	}
	int c0 = 0, c1 = 0, r0 = 0, r1 = 0;   // grid bounds (inclusive), a margin around the modules
	std::vector<int> owner;         // per cell: index of the module in it, or -1
	// Per cell: the leftmost and rightmost x of module in it. A cell with any module in it is taken (owner), but at
	// double size (see rowPx) a module side at an odd HP of the rack falls in the middle of a cell. Leaning on a
	// module, sitting on its edge, climbing it or jumping off it, he goes by its real side (sideFacing, edgeOf), or he
	// stood 15 px of the rack away from it in the air. At normal size modules fill their cells: these are the cells'
	// edges.
	std::vector<float> solidLo, solidHi;
	// Per cell: how far (HP, up to OPEN_DIST_MOST) to the nearest module beside it or under it (rows r and r + 1).
	// Out in the open he goes less often (Figure::nearModules); further out than OPEN_DIST_FAR is a trip. Not the row
	// over him: a module there is 335 px over his head, and counting it had him drop to the rail under an island and
	// stay.
	std::vector<uint8_t> openDist;
	// Not OPEN_MAX: macOS defines that (sys/syslimits.h, open files per process)
	static const int OPEN_DIST_MOST = 40, OPEN_DIST_FAR = 8;

	void build() {
		if (modules.empty()) { c0 = c1 = r0 = r1 = 0; owner.assign(1, -1); solidLo.assign(1, 0.0f); solidHi.assign(1, 0.0f); openDist.assign(1, OPEN_DIST_MOST); return; }
		float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
		for (const Rect& m : modules) { x0 = std::min(x0, m.x); y0 = std::min(y0, m.y); x1 = std::max(x1, m.x + m.w); y1 = std::max(y1, m.y + m.h); }
		c0 = (int) std::floor(x0 / HP) - 3; c1 = (int) std::ceil(x1 / HP) + 2;
		r0 = (int) std::floor(y0 / rowPx) - 1; r1 = (int) std::ceil(y1 / rowPx);
		owner.assign((size_t) ((c1 - c0 + 1) * (r1 - r0 + 1)), -1);
		solidLo.assign(owner.size(), 1e9f); solidHi.assign(owner.size(), -1e9f);
		for (size_t i = 0; i < modules.size(); i++) {
			const Rect& m = modules[i];
			const int ca = (int) std::floor(m.x / HP + 0.01f), cb = (int) std::ceil((m.x + m.w) / HP - 0.01f) - 1;
			const int ra = (int) std::floor(m.y / rowPx + 0.01f), rb = (int) std::ceil((m.y + m.h) / rowPx - 0.01f) - 1;
			for (int r = ra; r <= rb; r++) for (int c = ca; c <= cb; c++) if (inside(c, r)) {
				const size_t k = index(c, r);
				owner[k] = (int) i;
				solidLo[k] = std::min(solidLo[k], std::max(m.x, c * HP));
				solidHi[k] = std::max(solidHi[k], std::min(m.x + m.w, (c + 1) * HP));
			}
		}
		// Built every frame: a sweep each way along each row
		const int most = OPEN_DIST_MOST;   // a copy: std::min takes a reference, and the member has no definition
		openDist.assign(owner.size(), (uint8_t) most);
		std::vector<char> near((size_t) (c1 - c0 + 1));
		for (int r = r0; r <= r1; r++) {
			for (int c = c0; c <= c1; c++) near[(size_t) (c - c0)] = occupied(c, r) || occupied(c, r + 1);
			int d = most;
			for (int c = c0; c <= c1; c++) { d = near[(size_t) (c - c0)] ? 0 : std::min(most, d + 1); openDist[index(c, r)] = (uint8_t) d; }
			d = most;
			for (int c = c1; c >= c0; c--) { d = near[(size_t) (c - c0)] ? 0 : std::min(most, d + 1); openDist[index(c, r)] = (uint8_t) std::min((int) openDist[index(c, r)], d); }
		}
	}
	bool farOut(size_t i) const { return openDist[i] > OPEN_DIST_FAR; }
	bool inside(int c, int r) const { return c >= c0 && c <= c1 && r >= r0 && r <= r1; }
	size_t index(int c, int r) const { return (size_t) ((r - r0) * (c1 - c0 + 1) + (c - c0)); }
	int moduleAt(int c, int r) const { return inside(c, r) ? owner[index(c, r)] : -1; }
	bool occupied(int c, int r) const { return moduleAt(c, r) >= 0; }
	/// Empty cell: he can stand there, on the rail at its bottom (or on the module below, if there is one).
	bool floor(int c, int r) const { return inside(c, r) && !occupied(c, r); }
	/// Empty cell with a module below: standing on top of that module.
	bool onModule(int c, int r) const { return floor(c, r) && occupied(c, r + 1); }
	/// The side of the module in the cell beside (c, r), on his d side (+1 right, -1 left), that faces him. With no
	/// module there: the edge of his cell.
	float sideFacing(int c, int r, int d) const {
		const int cc = c + d;
		if (!occupied(cc, r)) return (d > 0) ? (c + 1) * HP : c * HP;
		return (d > 0) ? solidLo[index(cc, r)] : solidHi[index(cc, r)];
	}
	/// The side of the module in cell (c, r) on its d side: of the one he stands on (c, r + 1), sits on the edge of or
	/// jumps off. With no module there: the cell's edge.
	float edgeOf(int c, int r, int d) const {
		if (!occupied(c, r)) return (d > 0) ? (c + 1) * HP : c * HP;
		return (d > 0) ? solidHi[index(c, r)] : solidLo[index(c, r)];
	}
	/// Feet position when standing on floor cell (c, r): middle of the cell, on the row boundary.
	static V2 feet(int c, int r) { return V2((c + 0.5f) * HP, (r + 1) * rowPx); }
	/// Is this box behind a module by more than 3 px? A head edge slipping a pixel or two behind a module's side (in a
	/// 1 HP gap, turning around) just looks like peeking; a module moved over him hides far more than 3 px.
	bool covered(float x0, float y0, float x1, float y1) const {
		const float m3 = 3.0f;
		for (const Rect& m : modules) if (m.overlaps(x0 + m3, y0 + m3, x1 - m3, y1 - m3)) return true;
		return false;
	}
};

/// One leg of a path: walk along a floor, climb along a module's side, jump a gap, walk behind modules, hang from the
/// rail and drop to the one below, or go up a ladder to the one above.
struct Leg {
	enum Kind { WALK, CLIMB_UP, CLIMB_DOWN, JUMP, BEHIND, DROP, LADDER } kind = WALK;
	int toC = 0, toR = 0;     // floor cell reached
	float wallX = 0.0f;       // climbs: x of the module side climbed
	float side = 1.0f;        // climbs: +1 the wall is to his right, -1 to his left. Jumps: the way he jumps
	float fromY = 0.0f, toY = 0.0f;   // climbs: feet y at start and end
	int gapC = 0;             // jumps: the first cell of the gap
	bool forgot = false;      // jumps: he forgets, walks out over the gap and falls through
};

struct Node { int c, r; };

// Walking behind modules, along the rail of their row, out of sight: the only way into a pocket closed in by
// modules (a gap in a full row, between full rows above and below), and out of one. Used only where there is no
// other way: each such leg adds BEHIND_STEP to a path's cost, more than any path without one, so the shortest path
// to anywhere has as few as possible (and he still climbs over a row he can climb over). A place that takes such
// a leg is picked BEHIND_CHANCE as often as it would be in plain sight (see Figure::chooseGoal), so he goes into
// a pocket now and then (not one of fewer than POCKET_SMALLEST cells), and once in there he soon wants out, as
// most places are outside.
static const float BEHIND_STEP = 1000000.0f;
static const float BEHIND_CHANCE = 0.2f;
static const int BEHIND_LONGEST = 30;     // HP: no further behind modules in one go
static const int POCKET_SMALLEST = 6;     // cells: a smaller pocket he doesn't go into (he does get out of one)
static const int ROOMY = 12;              // cells: where he pops up, room enough to roam

// Trips to another island. Out in the open, where there is no module side to climb: hanging from the rail and
// dropping to the one below, or a ladder up to the one above. Along the same rows: setting off further than
// World::OPEN_DIST_FAR from any module. As with walking behind modules, each adds TRAVEL_STEP to a path's cost (less
// than BEHIND_STEP, more than any walk and climb: 3300 HP of walking), and a place it takes is picked TRAVEL_CHANCE as
// often, so he goes over now and then, not back and forth: with two 30 HP islands, 1.6 to 6 trips an hour.
static const float TRAVEL_STEP = 50000.0f;
static const float TRAVEL_CHANCE = 0.3f;
static const float OPEN_NEAR = 2.0f, OPEN_FALL = 3.0f;   // HP; see Figure::nearModules
// Seconds: a drop, all of it (crouch, lower himself, hang, fall, land); pulling the ladder out, and up after him
static const float DROP_CROUCH = 0.45f, DROP_LOWER = 0.6f, DROP_HANG = 0.8f, DROP_LAND = 0.4f, DROP_G = 1350.0f;
static const float DROP_SECONDS = DROP_CROUCH + DROP_LOWER + DROP_HANG + 0.7f + DROP_LAND;
static const float LADDER_OUT = 1.6f, LADDER_IN = 1.3f;

/// Moves from cell (c, r) to other cells. See WHERE HE CAN BE at the top.
static inline void moves(const World& w, int c, int r, std::vector<Leg>& out) {
	out.clear();
	for (int d = -1; d <= 1; d += 2) {
		// walk
		if (w.floor(c + d, r)) { Leg l; l.kind = Leg::WALK; l.toC = c + d; l.toR = r; out.push_back(l); }
		// up the side of a module beside him: onto its top, or onto the rail above in his own column
		if (w.occupied(c + d, r) && w.floor(c, r - 1)) {
			Leg l; l.kind = Leg::CLIMB_UP; l.wallX = w.sideFacing(c, r, d); l.side = (float) d; l.fromY = (r + 1) * rowPx; l.toY = r * rowPx;
			if (w.floor(c + d, r - 1)) { l.toC = c + d; l.toR = r - 1; out.push_back(l); }
			l.toC = c; l.toR = r - 1; out.push_back(l);
		}
		// down the side of the module he stands on, into the empty column beside it
		if (w.occupied(c, r + 1) && w.floor(c + d, r) && w.floor(c + d, r + 1)) {
			Leg l; l.kind = Leg::CLIMB_DOWN; l.wallX = w.edgeOf(c, r + 1, d); l.side = (float) -d; l.fromY = (r + 1) * rowPx; l.toY = (r + 2) * rowPx;
			l.toC = c + d; l.toR = r + 1; out.push_back(l);
		}
		// down the side of a module beside him in the row below, staying in his column
		if (w.floor(c, r + 1) && w.occupied(c + d, r + 1)) {
			Leg l; l.kind = Leg::CLIMB_DOWN; l.wallX = w.sideFacing(c, r + 1, d); l.side = (float) d; l.fromY = (r + 1) * rowPx; l.toY = (r + 2) * rowPx;
			l.toC = c; l.toR = r + 1; out.push_back(l);
		}
		// behind the modules beside him, to the first empty cell past them
		if (w.occupied(c + d, r)) {
			int cc = c + d;
			while (w.occupied(cc, r) && std::abs(cc - c) <= BEHIND_LONGEST) cc += d;
			if (w.floor(cc, r)) { Leg l; l.kind = Leg::BEHIND; l.toC = cc; l.toR = r; out.push_back(l); }
		}
	}
	// Only with the cells either side of him free, in his row and the one he goes to: room for the crouch over the
	// rail (23 px) and the ladder beside him. Next to a module he would climb its side instead.
	auto free = [&w](int cc, int rr) { return !w.occupied(cc - 1, rr) && !w.occupied(cc + 1, rr); };
	if (w.floor(c, r + 1) && free(c, r) && free(c, r + 1)) {
		Leg l; l.kind = Leg::DROP; l.toC = c; l.toR = r + 1; l.fromY = (r + 1) * rowPx; l.toY = (r + 2) * rowPx; out.push_back(l);
	}
	if (w.floor(c, r - 1) && free(c, r) && free(c, r - 1)) {
		Leg l; l.kind = Leg::LADDER; l.toC = c; l.toR = r - 1; l.fromY = (r + 1) * rowPx; l.toY = r * rowPx; out.push_back(l);
	}
}

/// Shortest path (in px travelled) from floor (c, r) to every reachable floor. Fills dist and the leg used to arrive.
struct PathMap {
	std::vector<float> dist;
	std::vector<Leg> via;
	std::vector<int> from;    // index of the previous cell, -1 at the start
};

/// The parts of the rack he can walk and climb between (no walks behind modules, drops or ladders). A pocket is a part
/// he only gets into behind modules; an island on rows of its own is a part he only gets to by a drop or a ladder.
struct Parts {
	std::vector<int> part;    // per cell: its part, or -1 for a module
	std::vector<int> cells;   // per part: how many cells
	std::vector<char> closedIn;   // per part: a pocket, with another part behind the modules in one of its rows
	int biggest = -1;
	int sizeAt(const World& w, int c, int r) const {
		const int p = w.inside(c, r) ? part[w.index(c, r)] : -1;
		return (p < 0) ? 0 : cells[(size_t) p];
	}
};

static inline void findParts(const World& w, Parts& out) {
	out.part.assign(w.owner.size(), -1); out.cells.clear(); out.biggest = -1;
	std::vector<Leg> legs;
	std::vector<Node> todo;
	for (int r = w.r0; r <= w.r1; r++) for (int c = w.c0; c <= w.c1; c++) {
		if (!w.floor(c, r) || out.part[w.index(c, r)] >= 0) continue;
		const int p = (int) out.cells.size();
		out.cells.push_back(0);
		out.part[w.index(c, r)] = p;
		todo.push_back({c, r});
		while (!todo.empty()) {
			const Node n = todo.back(); todo.pop_back();
			out.cells[(size_t) p]++;
			moves(w, n.c, n.r, legs);
			for (const Leg& l : legs) {
				if (l.kind == Leg::BEHIND || l.kind == Leg::DROP || l.kind == Leg::LADDER || out.part[w.index(l.toC, l.toR)] >= 0) continue;
				out.part[w.index(l.toC, l.toR)] = p;
				todo.push_back({l.toC, l.toR});
			}
		}
		if (out.biggest < 0 || out.cells[(size_t) p] > out.cells[(size_t) out.biggest]) out.biggest = p;
	}
	// However far behind modules: the rows end in empty cells (the grid's margin)
	out.closedIn.assign(out.cells.size(), 0);
	for (int r = w.r0; r <= w.r1; r++) for (int c = w.c0; c <= w.c1; c++) {
		if (!w.floor(c, r)) continue;
		for (int d = -1; d <= 1; d += 2) {
			if (!w.occupied(c + d, r)) continue;
			int cc = c + d;
			while (w.occupied(cc, r)) cc += d;
			if (w.floor(cc, r) && out.part[w.index(cc, r)] != out.part[w.index(c, r)]) out.closedIn[(size_t) out.part[w.index(c, r)]] = 1;
		}
	}
}

static inline float legCost(const Leg& l, int fromC) {
	if (l.kind == Leg::WALK) return HP;
	if (l.kind == Leg::BEHIND) return BEHIND_STEP + HP * std::abs(l.toC - fromC);
	// As a climb (2 x the height); the ladder slower. A trip on top only far out in the open (see paths)
	if (l.kind == Leg::DROP) return 2.0f * rowPx;
	if (l.kind == Leg::LADDER) return 3.0f * rowPx;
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
			// A trip: setting off far out into the open, or a drop or a ladder from or to far out. Not a drop or a
			// ladder near modules: down the overhang of a diamond-shaped island, its lower half was a trip away and
			// he spent 5 to 17 % of his time there.
			const bool travel = l.kind == Leg::DROP || l.kind == Leg::LADDER;
			const bool trip = (w.farOut(j) && !w.farOut(best)) || (travel && (w.farOut(j) || w.farOut(best)));
			const float nd = bd + legCost(l, c) + (trip ? TRAVEL_STEP : 0.0f);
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

static const float FORGET_JUMP = 0.125f;   // he forgets 1 in 8 jumps
static const float MOON_STRIDE = 8.0f;     // px gliding per beat
static const float LOUD_VOLTS = 8.0f;      // peaks this high (and busy, like audio) make him cover his ears
// How far he goes for the next thing (px walked, a climb counting twice its height). A place PLACE_NEAR away is
// picked half as often as one where he stands, three times as far a tenth as often: with 1 / (1 + px / 150) the
// spots further out, more of them, added up to long walks, and he walked 46 to 56 % of the time in a 4 x 70 HP rack.
// A kind of thing gets less often the further its nearest place is: half at KIND_NEAR.
static const float PLACE_NEAR = 200.0f, KIND_NEAR = 400.0f;
static const float MOUSE_NEAR = 60.0f, MOUSE_WAVE = 1.0f;   // px from his head; seconds before he waves
static const float QUIET_FOR_SLEEP = 30.0f;   // seconds of a quiet rack before he gets sleepy
static const float SLEEP_LONGEST = 90.0f;     // then he wakes anyway, and may doze off again
// Naps. Waiting for the whole rack to be quiet, he never slept in a playing patch: a slow LFO moves more than the
// 0.04 V a frame that counts as still. So he also naps where the modules around him have been still QUIET_FOR_SLEEP
// (a quiet corner, see World::stillAround), and now and then without a beat just because he is tired. Shares of the
// next thing he does, besides those in Figure::chooseGoal's tables: a quiet corner, with no beat and with one; tired.
// 40 figures, a 7 x 100 HP rack with one module in three busy: no beat, 2.3 to 3.7 naps an hour in quiet corners and
// 2.5 to 2.7 tired ones, asleep 11 to 14 % of the time; with a beat, 2.6 in quiet corners, asleep 6 %.
static const float NAP_CORNER_SHARE = 0.05f, NAP_CORNER_BEAT_SHARE = 0.03f, NAP_TIRED_SHARE = 0.02f;
static const float NAP_TIRED_SHORTEST = 40.0f, NAP_TIRED_LONGEST = 90.0f;   // seconds: a tired nap
static const float JUMP_HEIGHT = 16.0f;    // px

/// What the Rack side hears on the module's BEAT input.
struct Beat {
	bool present = false;    // a beat came recently
	float phase = 0.0f;      // 0..1 within the current beat
	float period = 0.5f;     // seconds per beat
	uint32_t count = 0;      // beats so far
};

/// For callers that do not measure loudness.
struct NoLevel { float operator()(int) const { return 0.0f; } };

struct Figure {
	enum State { HIDDEN, POP, IDLE, MOVING, LISTEN, SHRUG, TAP, WAVE, DANCE, FLOAT, HEADBANG, GREET, SIT, FALL, ROBOT, MOONWALK, CONDUCT, EARS, AIRDRUM, STARTLE, PEEK, JUGGLE, KNOCKED, SELFIE, CATCH };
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
	enum Goal { G_IDLE, G_LISTEN, G_TAP, G_WAVE, G_DANCE, G_FLOAT, G_HEADBANG, G_SIT, G_ROBOT, G_MOONWALK, G_CONDUCT, G_SLEEP, G_AIRDRUM, G_PEEK, G_FISH, G_JUGGLE, G_READ, G_SELFIE, NUM_GOALS } goal = G_IDLE;
	int listenModule = -1;       // index into World::modules while listening
	float listenFacing = 1.0f;
	float heard = 0.0f;          // the most activity heard during this listen
	Random rnd;
	Pose pose;
	Rig rig;
	bool visible = false;
	bool leaveFar = false;       // the next pop up is to leave a small pocket
	// Beat: from the BEAT input when there is one, else his own clock at the last tempo heard
	bool beatPresent = false;
	float beatPhase = 0.0f, beatPeriod = 0.5f;
	uint32_t beatCount = 0;
	float floatPhase = 0.0f;     // the floaty dance's sway
	int danceStyle = 0;          // the rhythmic dance's style (clip::DanceStyle), picked as he starts it
	int waveArm = 0;             // which hand waves
	// Sitting: sitSide -1/+1 on that side edge of a module, legs over the drop; 0 cross-legged on the top
	int sitSide = 0;
	float sitApproach = 0.0f;    // seconds of walking to the edge before sitting down
	V2 sitFrom;                  // where he stood when he arrived
	// Falling through a gap
	V2 fallAt;                   // feet before the fall
	bool landed = false;
	// Dancing together: the Rack side gives every figure an id. partner is the other one's id, or -1
	int64_t id = -1, partner = -1;
	bool leads = false;          // in a pair: the one who was dancing first; the other mirrors him
	float joinTimer = 0.0f;      // seconds since he last thought about joining a dance
	// Moonwalk: gliding back and forth over three cells starting at moonX0
	float moonX0 = 0.0f, moonBeats = 0.0f;
	// Too loud, and asleep
	float loudFor = 0.0f;        // seconds the module he listens to has been very loud
	float quiet = 0.0f;          // seconds the whole rack has been quiet (from the Rack side)
	bool sleeping = false, waking = false;
	// Why he sleeps, which says what wakes him (besides a click): the rack making a sound, the modules around him, or
	// his nap being over (and a beat starting)
	enum Nap { NAP_RACK, NAP_CORNER, NAP_TIRED } nap = NAP_RACK;
	float napLength = SLEEP_LONGEST;   // seconds asleep, at most
	// Fishing, sitting on an edge: one cast-wait-bite cycle at a time, from fishStart; the line was lineFrom long at
	// its start, the rod at rodFrom. fishFallAt: when the last catch was let go (-1: none falling).
	bool fishing = false, fishCatch = false;
	float fishStart = 0.0f, fishWait = 0.0f, lineFrom = 0.0f, rodFrom = 0.0f, fishFallAt = -1.0f;
	// Juggling: throws so far, seconds per throw; from juggleStop on no more throws (missing the last one if juggleMiss)
	float juggleU = 0.0f, juggleStop = 1e9f, juggleEnd = 0.0f;
	bool juggleMiss = false;
	// The missed ball: lying still since ballSettle (stateTime), at ballRest from his root; he picks it up with arm
	// ballArm, reaching with the angles found when it came to rest
	bool ballDown = false;
	V2 ballRest;
	int ballArm = 0;
	float ballSettle = 0.0f, reachUpper = 0.0f, reachElbow = 0.0f;
	// Reading, sitting cross-legged: when the last page began to turn, and when the next one does
	bool reading = false;
	float pageAt = -10.0f, pageNext = 6.0f;
	// Playing catch: with whom (id, -1 none), whether he leads (keeps the clock), the clock, how many tosses,
	// seconds since the last game and since the last try to start one. 64 bits, as ids are: Rack's module ids go up
	// to 2^53, and in an int the mate's id never matched again, so catchPair never ran and the one not leading stood
	// frozen for good.
	int64_t catchMate = -1;
	bool catchLeads = false;
	float catchT = 0.0f, catchCooldown = 60.0f, catchTimer = 0.0f;
	int catchTosses = 8;
	bool meetForCatch = false;   // walking over to play catch, not to greet
	// Clicked: clicks in a row (a third within 3 s of the last knocks him over), seconds since the last click
	int pokes = 0;
	float sincePoke = 60.0f;
	// Startled: by a Rad (then glowing after), a click or a cable. Knocked over: his pose and root x before it.
	bool startleGlow = false;
	Pose knockFrom, knockTo;
	float knockFromX = 0.0f, sinceFlinch = 60.0f;
	float wakeAt = 0.0f;         // stateTime when he woke up
	// Drums and Rad
	float drumFor = 0.0f;        // seconds the drum module he listens to has been playing
	float glowFor = 0.0f;        // seconds left glowing green, after a Rad
	float startleFrom = 0.0f;    // root x when startled
	Pose startleFromPose;        // and his pose
	// Peeking from behind a module's side: peekSide +1 the module is to his right
	int peekSide = 1, peekCycles = 2;
	float peekX = 0.0f, peekWalk = 0.0f;   // root x behind the module; seconds to walk there
	// Greeting: 0 high five, 1 fist bump, 2 bow
	int greetKind = 0;
	int greetNext = -1;          // the next greeting he offers, -1 until chosen (tryGreet)
	// The mouse, in rack px, from the Rack side
	V2 mouse;
	bool mouseValid = false;
	float mouseNear = 0.0f, mouseLook = 0.0f, mouseWaveCooldown = 0.0f;
	V2 mouseDir;                 // from his head to the mouse, last time it was near
	float greetCooldown = 30.0f; // seconds since he last greeted someone
	float sinceWalkOver = 60.0f; // seconds since he last walked over to meet someone
	float meetTimer = 0.0f;      // seconds since he last thought about walking over
	// Follow-through springs (see Rig::hairSwing)
	V2 lastNeck;
	bool haveLast = false;
	float hair = 0.0f, hairVel = 0.0f, flare = 0.0f, flareVel = 0.0f;

	// speeds, px per second
	float walkSpeed = 30.0f;
	float climbSpeed = 90.0f;     // a 380 px row in about 4 s

	/// activity(i) gives 0..1 for how busy module i's outputs are (the Rack side measures it). beat: the BEAT input.
	/// activity(i) gives 0..1 for how busy module i's outputs are, level(i) their peak in volts lately (the Rack side
	/// measures both). quietFor: seconds the whole rack has been quiet.
	template <typename Activity, typename Level = NoLevel>
	void update(const World& w, float dt, Activity activity, const Beat& beat = Beat(), float quietFor = 0.0f, Level level = Level()) {
		// Not a number fails every comparison, so std::max/min would pass it on, and stateTime would stay NaN for good
		if (!(dt > 0.0f)) dt = 0.0f;
		dt = std::min(dt, 0.1f);
		stateTime += dt;
		greetCooldown += dt;
		sincePoke += dt;
		sinceFlinch += dt;
		catchCooldown += dt;
		catchTimer += dt;
		sinceWalkOver += dt;
		meetTimer += dt;
		joinTimer += dt;
		quiet = quietFor;
		advanceBeat(beat, dt);
		flinchAtCables(w);
		// When the state changes during a frame, the new state runs once more at once (with no time passing), so it
		// is not drawn for a frame with the old state's pose: a greeting pose on a walk is 15.5 px wide from the side.
		for (int pass = 0; pass < 3; pass++) {
			const State before = state;
			runState(w, (pass == 0) ? dt : 0.0f, activity, level);
			if (state == before) break;
		}
		// After a Rad: glowing for 20 s, hidden or not, with a flicker, fading over the last 5 s
		glowFor = std::max(0.0f, glowFor - dt);
		if (state != HIDDEN) {
			lookAtMouse(w, dt);
			pose.glow = (glowFor > 0.0f) ? std::min(1.0f, glowFor / 5.0f) * (0.85f + 0.15f * std::sin(9.0f * glowFor)) : 0.0f;
			rig = solve(pose, root);
			followThrough(dt);
			float x0, y0, x1, y1;
			rig.core(x0, y0, x1, y1);
			visible = true;
			// Peeking or walking behind modules, being behind them is the point
			if (state != PEEK && !walkingBehind() && w.covered(x0, y0, x1, y1)) hide();
		}
		else haveLast = false;
	}

	/// One frame of the current state: its pose, and what comes next.
	template <typename Activity, typename Level>
	void runState(const World& w, float dt, Activity& activity, Level& level) {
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
				pose = clip::tap(beatPhase);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case DANCE:
				poseDance();
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength && pose.lift < 0.5f) chooseGoal(w);   // jumping: not in mid-air, he'd drop to the rail
				break;
			case FLOAT:
				// One sway per two beats, or every 2.4 s without a beat
				floatPhase += dt / (beatPresent ? 2.0f * beatPeriod : 2.4f);
				floatPhase -= std::floor(floatPhase);
				poseDance();
				if (!standingValid(w, true)) { hide(); break; }
				if (!floatRoom(w, c, r)) { chooseGoal(w); break; }   // a module put beside him: his arms would be in it
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case SIT:
				if (!sitValid(w)) { hide(); break; }
				// Asleep: wakes when the rack makes a sound (a quiet corner: the modules around him), a tired nap when a
				// beat starts; or after a while anyway. Stretches, then gets up.
				if (sleeping && !waking) {
					const bool disturbed = (nap == NAP_RACK) ? quiet < 0.5f : (nap == NAP_CORNER) ? w.stillAround(c, r) < 0.5f : beatPresent;
					if (disturbed || stateTime - sitApproach > napLength) { waking = true; wakeAt = stateTime; stateLength = stateTime + 1.7f; }
				}
				poseSit(w);
				if (stateTime >= stateLength) { sleeping = waking = false; chooseGoal(w); }
				break;
			case ROBOT:
				poseDance();
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case CONDUCT:
				pose = clip::conduct(beatPhase, beatCount);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case MOONWALK: {
				// Glides MOON_STRIDE px per beat over three cells and back: facing away from where he glides
				moonBeats += dt / beatPeriod;
				const float span = 2.0f * HP, d = std::fmod(MOON_STRIDE * moonBeats, 2.0f * span);
				const bool out = d < span;
				root = V2(moonX0 + (out ? d : 2.0f * span - d), (r + 1) * rowPx);
				facing = out ? -1.0f : 1.0f;
				pose = clip::moonwalk(beatPhase, beatCount, facing);
				const int c0 = (int) std::floor(moonX0 / HP);
				if (!w.floor(c0, r) || !w.floor(c0 + 1, r) || !w.floor(c0 + 2, r)) { hide(); break; }
				if (stateTime >= stateLength) { c = (int) std::floor(root.x / HP); chooseGoal(w); }
			} break;
			case AIRDRUM:
				pose = clip::airDrums(beatPhase, beatCount);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case STARTLE: {
				if (!standingValid(w, false)) { hide(); break; }
				// From the listening pose, in 0.2 s, with a little hop back: to the back edge of his cell if the cell behind
				// is free, else to the middle of his cell (from listening, leant in, that still takes his head 3.6 px back)
				const float hop = std::min(1.0f, stateTime / 0.2f), k = clip::smooth01(hop);
				const Pose target = clip::startle(k, facing);
				pose = clip::mix(startleFromPose, target, k);
				// From standing or walking, the legs close and the elbows bend first: blended evenly the arms swung
				// out and it was 15.6 px wide (from the side the most is 15). From listening (the chest piece in hand)
				// the arms are bent already, and the even blend is narrower (14.6 against 15.7).
				if (!startleFromPose.stethoscope) {
					legsFirst(startleFromPose, target, hop);
					const float ke = std::min(1.0f, 6.0f * k);
					for (int i = 0; i < 2; i++) pose.elbow[i] = startleFromPose.elbow[i] + (target.elbow[i] - startleFromPose.elbow[i]) * ke;
				}
				const float to = World::feet(c, r).x - (w.floor(c - (int) facing, r) ? facing * HP * 0.5f : 0.0f) + centring(pose);
				root = V2(startleFrom + (to - startleFrom) * k, (r + 1) * rowPx - 3.0f * std::sin(3.14159265f * hop));
				if (stateTime >= stateLength) { if (startleGlow) glowFor = 20.0f; chooseGoal(w); }
			} break;
			case PEEK:
				if (!w.floor(c, r) || !w.occupied(c + peekSide, r)) { hide(); break; }
				posePeek();
				if (stateTime >= stateLength) { root = World::feet(c, r); chooseGoal(w); }
				break;
			case JUGGLE: {
				// One throw per half beat (120 BPM: 4 a second), or 3 a second without a beat
				const float perThrow = beatPresent ? std::min(0.45f, std::max(0.2f, 0.5f * beatPeriod)) : 0.32f;
				juggleU += dt / perThrow;
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength && juggleStop > 1e8f) {
					// Time's up: no more throws. Caught: the balls in the air land, he holds them a moment. Missed:
					// the last ball drops past his hand to the rail (3 throws later, and a bounce), he shakes his head.
					juggleStop = std::floor(juggleU) + 1.0f;
					juggleEnd = stateTime + (juggleStop - juggleU) * perThrow + JUGGLE_FLIGHT * perThrow + 0.5f;
					stateLength = 1e9f;
					ballDown = false;
				}
				pose = clip::juggle(juggleU, juggleStop, juggleMiss);
				if (!juggleMiss) { if (juggleStop < 1e8f && stateTime >= juggleEnd) chooseGoal(w); break; }
				if (juggleStop > 1e8f) break;
				// Missed: the ball lies still 4.4 throws after the last throw (falls 3, bounces); then he shakes his
				// head (0.8 s), squats and picks it up (0.6 s down, 0.2 s, 0.6 s up), and walks on with it
				if (!ballDown && juggleU >= juggleStop - 1.0f + 4.4f) settleBall();
				if (!ballDown) break;
				pose.ballDown = true; pose.ballRest = ballRest;
				const float ts = stateTime - ballSettle;
				if (ts < 0.8f) { pose.head = 0.2f * std::sin(14.0f * ts) * (1.0f - clip::smooth01(ts / 0.8f)); break; }
				const float k = clip::smooth01((ts - 0.8f) / 0.6f) * (1.0f - clip::smooth01((ts - 1.6f) / 0.6f));
				clip::squatFront(pose, k);
				pose.lean = (ballArm == 1 ? 0.55f : -0.55f) * k;
				pose.upperArm[ballArm] += (reachUpper - pose.upperArm[ballArm]) * k;
				pose.elbow[ballArm] += (reachElbow - pose.elbow[ballArm]) * k;
				if (ts >= 1.4f) pose.ballGrab = ballArm;
				if (ts >= 2.2f) chooseGoal(w);
			} break;
			case KNOCKED: {
				// Clicked three times: falls over sideways into the squat, then as after a fall: dazed, up, head shake
				if (!w.floor(c, r)) { hide(); break; }
				const float ground = (r + 1) * rowPx, to = World::feet(c, r).x + centring(clip::getUp(facing));
				if (stateTime < 0.3f) {
					const float k = clip::smooth01(stateTime / 0.3f);
					pose = clip::mix(knockFrom, knockTo, k);   // evenly: the legs first pushed the knees out, 15.6 px
					root = V2(knockFromX + (to - knockFromX) * k, ground);
					keepBetweenModules(w);
				}
				else if (!afterLanding(stateTime - 0.3f)) chooseGoal(w);
			} break;
			case SELFIE:
				pose = clip::selfie(stateTime);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case CATCH:
				// The poses come from catchPair, from the leader's clock; here only the clock and the end
				if (!w.floor(c, r) || catchMate < 0) { catchMate = -1; chooseGoal(w); break; }
				// Not leading, he ends when the leader does (catchPair). In case the leader never says (his module
				// removed mid-game): no game lasts longer than this.
				if (!catchLeads && stateTime > (CATCH_MOST + 1) * CATCH_TOSS + 1.0f) { catchMate = -1; chooseGoal(w); break; }
				if (catchLeads) {
					catchT += dt;
					if (catchT >= catchTosses * CATCH_TOSS + 0.3f) { catchMate = -1; catchCooldown = 0.0f; chooseGoal(w); }
				}
				break;
			case EARS:
				pose = clip::ears(stateTime, facing);
				if (!standingValid(w, false)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case FALL:
				fall(w);
				break;
			case HEADBANG: {
				// Lean in over 0.6 s, then nod; stop nodding and straighten up over the last 0.4 s
				const float left = stateLength - stateTime;
				const float bend = std::max(0.0f, std::min(1.0f, std::min(stateTime / 0.6f, left / 0.4f)));
				const float nod = std::max(0.0f, std::min(1.0f, std::min((stateTime - 0.6f) / 0.3f, (left - 0.4f) / 0.3f)));
				pose = clip::headbang(beatPhase, facing, bend, nod);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
			} break;
			case GREET:
				pose = clip::greet(stateTime, facing, greetKind);
				if (!w.floor(c, r)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case WAVE:
				pose = clip::wave(stateTime, waveArm);
				if (!standingValid(w, true)) { hide(); break; }
				if (stateTime >= stateLength) chooseGoal(w);
				break;
			case LISTEN: {
				const int target = w.moduleAt(c + (int) listenFacing, r);
				if (!standingValid(w, false) || target < 0) { hide(); break; }
				const float a = activity(target);
				heard = std::max(heard, a);
				// A Rad: after a moment he startles back from it, and walks off glowing
				if (w.kindOf(target) == World::RAD && stateTime > 1.2f) { facing = listenFacing; startleFrom = root.x; startleFromPose = pose; startleGlow = true; setState(STARTLE, 0.7f); break; }
				// Drums playing: after a second he starts air drumming, facing us, next to them
				drumFor = (w.kindOf(target) == World::DRUM && a > 0.1f) ? drumFor + dt : 0.0f;
				if (drumFor > 1.0f) {
					V2 spot;
					if (frontSpot(w, spot)) {
						root = spot; drumFor = 0.0f;
						setState(AIRDRUM, beatPeriod * (24.0f + 24.0f * rnd.uniform()));
						pose = clip::airDrums(beatPhase, beatCount);
						break;
					}
				}
				// Very loud (hot audio, 8 V peaks): he covers his ears
				loudFor = (level(target) >= LOUD_VOLTS && a >= 0.5f) ? loudFor + dt : 0.0f;
				if (loudFor >= 0.4f) { loudFor = 0.0f; facing = listenFacing; setState(EARS, 1.5f + rnd.uniform()); pose = clip::ears(0.0f, facing); break; }
				pose = clip::listen(stateTime, listenFacing, a);
				// Stand so the chest piece touches the module's side
				placeForListen(w);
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
	}

	/// Beat phase from the BEAT input, or his own clock running on at the last tempo when there is none.
	void advanceBeat(const Beat& beat, float dt) {
		beatPresent = beat.present;
		if (beat.present) {
			beatPeriod = std::min(2.0f, std::max(0.2f, beat.period));
			beatPhase = std::min(0.999f, std::max(0.0f, beat.phase));
			beatCount = beat.count;
			return;
		}
		beatPhase += dt / beatPeriod;
		if (beatPhase >= 1.0f) { beatPhase -= std::floor(beatPhase); beatCount++; }
	}

	/// Springs for hair and skirt: they lag behind how the neck moves, and settle.
	void followThrough(float dt) {
		if (!haveLast || dt <= 0.0f || state == POP) { lastNeck = rig.neck; haveLast = true; rig.hairSwing = hair; rig.skirtFlare = flare; return; }
		const V2 v = (rig.neck - lastNeck) * (1.0f / dt);   // px per second
		lastNeck = rig.neck;
		if (std::fabs(v.x) > 400.0f || std::fabs(v.y) > 400.0f) { rig.hairSwing = hair; rig.skirtFlare = flare; return; }   // a jump, not motion
		const float hairTarget = std::min(1.0f, std::max(-1.0f, -v.x * 0.02f));
		hairVel += ((hairTarget - hair) * 60.0f - hairVel * 7.0f) * dt;
		hair += hairVel * dt;
		const float flareTarget = std::min(1.0f, (std::fabs(v.x) + std::fabs(v.y)) * 0.02f);
		flareVel += ((flareTarget - flare) * 80.0f - flareVel * 9.0f) * dt;
		flare = std::min(1.0f, std::max(0.0f, flare + flareVel * dt));
		rig.hairSwing = hair;
		rig.skirtFlare = flare;
	}

	void setState(State s, float length) { state = s; stateTime = 0.0f; stateLength = length; }
	void hide() { setState(HIDDEN, 0.6f); visible = false; path.clear(); partner = -1; leads = false; catchMate = -1; }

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

	void placeForListen(const World& w) {
		// The chest piece in his hand is his frontmost point: place him so it just touches the module's side
		const Rig test = solve(pose, V2(0.0f, 0.0f));
		const float reach = test.frontReach(0.0f);
		const float wallX = w.sideFacing(c, r, (int) listenFacing);
		root = V2(wallX - listenFacing * (reach + 0.3f), (r + 1) * rowPx);
	}

	/// When the mouse comes within MOUSE_NEAR px of his head he looks at it, whatever he does on a rail (not while
	/// listening, peeking or asleep). If it stays MOUSE_WAVE s while he stands about, taps, shrugs or walks, he stops
	/// (walking: on a cell edge, no jump) and waves at it with the hand on its side (at most every 20 s), then carries on. Only standing about and for
	/// 2 s, he waved twice in 20 min of the test rack with the mouse resting by him 26 times.
	void lookAtMouse(const World& w, float dt) {
		mouseWaveCooldown = std::max(0.0f, mouseWaveCooldown - dt);
		const bool walking = state == MOVING && legIndex < path.size() && path[legIndex].kind == Leg::WALK;
		bool looks = walking;
		switch (state) {
			// Not moonwalking: from the side, gliding away from it, looking up took his head 16.3 px wide
			case IDLE: case TAP: case WAVE: case SHRUG: case DANCE: case FLOAT: case HEADBANG: case ROBOT:
			case CONDUCT: case AIRDRUM: case JUGGLE: looks = true; break;
			case SIT: looks = !sleeping; break;
			default: break;
		}
		bool near = false;
		if (mouseValid && visible && looks) {
			const V2 d = mouse - rig.headCentre;
			near = d.x * d.x + d.y * d.y < MOUSE_NEAR * MOUSE_NEAR;
			if (near) mouseDir = d;
		}
		mouseNear = near ? mouseNear + dt : 0.0f;
		mouseLook += ((near ? 1.0f : 0.0f) - mouseLook) * std::min(1.0f, 6.0f * dt);
		// Turning away, his head comes back: smoothly from the front; from the side at once, as listening, peeking and
		// climbing are as wide as a 1 HP gap already (and their poses take over just then)
		if (mouseLook > 0.01f && (looks || pose.view == VIEW_FRONT)) {
			const auto clampf = [](float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); };
			if (pose.view == VIEW_FRONT) pose.head += 0.3f * mouseLook * clampf(mouseDir.x / 30.0f, -1.0f, 1.0f);   // tips towards it
			else if (mouseDir.x * pose.facing > 0.0f) pose.head -= 0.3f * mouseLook * clampf(-mouseDir.y / 30.0f, 0.0f, 1.0f);   // looks up at it
		}
		const bool canStop = state == IDLE || state == TAP || state == SHRUG || walking;
		if (mouseNear > MOUSE_WAVE && mouseWaveCooldown <= 0.0f && canStop && partner < 0) {
			if (walking) {   // on the next cell edge he crosses with free cells either side, where facing us fits
				const float edge = std::round(root.x / HP) * HP;
				const int left = (int) std::round(root.x / HP) - 1;
				if (std::fabs(root.x - edge) > walkSpeed * dt + 0.01f || !w.floor(left, r) || !w.floor(left + 1, r)) return;
				if (w.takenBy(left, left + 1, r)) return;   // not where another one stands: walking past him, he had waved there
				root.x = edge; path.clear();
			}
			waveArm = (mouseDir.x < 0.0f) ? 0 : 1;   // the hand on its side
			setState(WAVE, 2.2f);
			mouseWaveCooldown = 20.0f;
			pose = clip::wave(0.0f, waveArm);
		}
	}

	/// Peeking: walk in behind the module's side, lean out and back peekCycles times, walk out again.
	static float peekCycle() { return 0.35f + 1.2f + 0.35f + 0.8f; }
	void posePeek() {
		const float side = (float) peekSide, rail = (r + 1) * rowPx, centre = World::feet(c, r).x;
		const float tOut = peekWalk + peekCycles * peekCycle();
		const float t = stateTime;
		if (t < peekWalk || t >= tOut) {   // walking in behind it, or back out
			const float k = (t < peekWalk) ? t / std::max(peekWalk, 1e-3f) : 1.0f - (t - tOut) / std::max(peekWalk, 1e-3f);
			root = V2(centre + (peekX - centre) * std::max(0.0f, std::min(1.0f, k)), rail);
			facing = (t < peekWalk) ? side : -side;
			walkPhase = std::fabs(root.x - centre) / 22.0f; walkPhase -= std::floor(walkPhase);
			pose = clip::walk(walkPhase, facing);
			return;
		}
		const float u = std::fmod(t - peekWalk, peekCycle());
		const float out = clip::smooth01(u / 0.35f) * (1.0f - clip::smooth01((u - 1.55f) / 0.35f));
		root = V2(peekX, rail);
		pose = clip::peek(out, side, t);
	}

	/// How far in front of his root he stands from the middle between the two, per greeting: where his hand is at the
	/// moment of touching. The bow: half an HP more than the high five, so they stand 1 HP further apart (at the high
	/// five's distance, 23.8 px, the bowing heads overlapped by 8.6 px; now 6.4 px apart).
	static float greetReach(int kind) {
		static const float reach[3] = {
			solve(clip::greet(0.5f * (clip::HIGH_FIVE_FROM + clip::HIGH_FIVE_TO), 1.0f, 0), V2(0.0f, 0.0f)).hand[0].x,
			solve(clip::greet(0.5f * (clip::HIGH_FIVE_FROM + clip::HIGH_FIVE_TO), 1.0f, 1), V2(0.0f, 0.0f)).hand[0].x,
			solve(clip::greet(0.5f * (clip::HIGH_FIVE_FROM + clip::HIGH_FIVE_TO), 1.0f, 0), V2(0.0f, 0.0f)).hand[0].x + 0.5f * HP};
		return reach[std::max(0, std::min(2, kind))];
	}

	/// Offset for root.x that centres this pose's drawing (its lines included) on root.x.
	static float centring(const Pose& p) {
		const Rig r = solve(p, V2(0.0f, 0.0f));
		float x0, y0, x1, y1;
		r.bounds(x0, y0, x1, y1);
		return -0.5f * (x0 + x1);
	}

	/// Moves him sideways, if need be, so all of him stays clear of the modules on either side of where he stands.
	/// Knocked over in a 2 HP gap the forearms' swing took him 2.4 px behind the module on his left.
	void keepBetweenModules(const World& w) {
		float x0, y0, x1, y1;
		solve(pose, root).bounds(x0, y0, x1, y1);
		int cl = c, cr = c;
		while (cl > c - 3 && !w.occupied(cl - 1, r)) cl--;
		while (cr < c + 3 && !w.occupied(cr + 1, r)) cr++;
		const float left = w.sideFacing(cl, r, -1), right = w.sideFacing(cr, r, 1);
		if (w.occupied(cl - 1, r) && x0 < left) root.x += left - x0;
		else if (w.occupied(cr + 1, r) && x1 > right) root.x -= x1 - right;
	}

	/// Places him so his pelvis is at 'at' (sitting: the feet hang free, so they cannot place him).
	void placePelvis(V2 at) { root = at - solve(pose, V2(0.0f, 0.0f)).pelvis; }

	/// Room for the floaty dance's arms facing us on cells c and c + 1: a free cell either side.
	static bool floatRoom(const World& w, int cc, int rr) { return w.floor(cc - 1, rr) && w.floor(cc + 2, rr); }

	/// Dancing, alone or in a pair. In a pair the one who joined mirrors the one who leads, on his beat (dancePair
	/// copies it over each frame). Not the floaty dance: there the wave runs on through both (dancePair).
	void poseDance() {
		pose = (state == DANCE) ? clip::dance(danceStyle, beatPhase, beatCount) : (state == ROBOT) ? clip::robot(beatPhase, beatCount) : clip::danceFloaty(floatPhase);
		if (partner >= 0 && !leads && state != FLOAT) pose = clip::mirror(pose);
	}

	/// Sitting needs: cross-legged, the module tops under both cells; on an edge, the module under him and nothing
	/// beside it, in his row and the row below, for the legs.
	bool sitValid(const World& w) const {
		if (sitSide == 0) {
			const int left = (int) std::floor(root.x / HP + 0.5f) - 1;
			return w.onModule(left, r) && w.onModule(left + 1, r);
		}
		return w.onModule(c, r) && w.floor(c + sitSide, r) && !w.occupied(c + sitSide, r + 1);
	}

	/// Sitting (or asleep sitting): as sitPose, plus the Zs once he is fast asleep.
	void poseSit(const World& w) {
		sitPose(w);
		const float t = stateTime - sitApproach;
		pose.zzz = (sleeping && !waking && t > 2.0f) ? t - 2.0f : -1.0f;
	}

	/// Sitting: walk the last few px to the edge (edge only), sit down over 0.5 s, sit, stand up over the last 0.5 s.
	void sitPose(const World& w) {
		const float t = stateTime - sitApproach, sitLength = stateLength - sitApproach;
		// Feet swing on the beat when there is one: each foot once per two beats, in turn
		const float swing = beatPresent ? 0.5f * ((float) (beatCount % 2) + beatPhase) : 0.6f * stateTime;
		const float k = clip::smooth01(t / 0.5f) * (1.0f - clip::smooth01((t - (sitLength - 0.5f)) / 0.5f));
		// The pelvis follows late (k cubed): the legs swing out over the edge before he settles. Lowering it with k
		// dipped the feet 1.95 px into the module he sits on.
		const float kp = k * k * k;
		// Asleep: dozes off over 1.5 s after sitting down; on waking, a stretch (0.4 s up, 0.4 s held, 0.4 s down)
		float sleepK = 0.0f, stretchK = 0.0f;
		if (sleeping) {
			const float asleep = clip::smooth01((t - 0.5f) / 1.5f);
			if (!waking) sleepK = asleep;
			else {
				const float wt = stateTime - wakeAt;
				sleepK = asleep * (1.0f - clip::smooth01(wt / 0.4f));
				stretchK = clip::smooth01(wt / 0.4f) * (1.0f - clip::smooth01((wt - 0.8f) / 0.4f));
			}
		}
		const float breath = std::sin(2.0f * PI_F * stateTime / 3.5f);
		if (sitSide != 0) {
			facing = (float) sitSide;
			const float edgeX = w.edgeOf(c, r + 1, sitSide);   // of the module he sits on
			const V2 standAt(edgeX - sitSide * 4.0f, (r + 1) * rowPx);
			if (t < 0.0f) {
				root = sitFrom + (standAt - sitFrom) * (stateTime / std::max(sitApproach, 1e-3f));
				walkPhase = std::fabs(root.x - sitFrom.x) / 22.0f; walkPhase -= std::floor(walkPhase);
				pose = clip::walk(walkPhase, facing);
				return;
			}
			pose = clip::mix(clip::standSide(facing), clip::sitEdge(t, swing, facing), k);
			if (sleepK > 0.0f || stretchK > 0.0f) {
				Pose asleep = pose;
				asleep.head = 0.7f; asleep.lean = 0.17f + 0.03f * breath;   // head drops forward
				for (int i = 0; i < 2; i++) asleep.knee[i] = asleep.thigh[i] - 0.1f;   // feet still
				Pose stretch = pose;
				stretch.head = -0.15f; stretch.lean = -0.05f;
				stretch.upperArm[0] = stretch.upperArm[1] = 2.7f; stretch.elbow[0] = stretch.elbow[1] = 0.1f;
				pose = clip::mix(clip::mix(pose, asleep, sleepK), stretch, stretchK);
			}
			if (fishing) poseFish(t, sitLength);
			// Bottom on the module's top, just in from the edge; thighs out over it
			const V2 standPelvis = solve(clip::standSide(facing), standAt).pelvis;
			const V2 sitPelvis(edgeX - sitSide * 2.5f, (r + 1) * rowPx - 1.5f);
			placePelvis(standPelvis + (sitPelvis - standPelvis) * kp);
			return;
		}
		const V2 standAt = World::feet(c, r) + V2(HP * 0.5f, 0.0f);
		pose = clip::mix(clip::standFront(), clip::sitCross(t), k);
		if (sleepK > 0.0f || stretchK > 0.0f) {
			Pose asleep = pose;
			asleep.head = 0.45f; asleep.lean = 0.0f; asleep.shrug = 0.5f * breath;   // head to one side, breathing
			for (int i = 0; i < 2; i++) { asleep.upperArm[i] = 0.4f; asleep.elbow[i] = -1.0f; }   // hands in the lap
			Pose stretch = pose;
			stretch.head = -0.1f;
			// Hands up in front of the chest, not out to the sides (out they reached 1.7 px behind the modules
			// beside him): the elbow turns round the inside, see inwardElbow
			for (int i = 0; i < 2; i++) { stretch.upperArm[i] = 2.95f; stretch.elbow[i] = clip::inwardElbow(asleep.upperArm[i], asleep.elbow[i], 2.95f, 0.0f); }
			pose = clip::mix(clip::mix(pose, asleep, sleepK), stretch, stretchK);
		}
		if (reading) {
			// The book comes out once he sits and goes away before he stands; a page every 5-11 s
			const float kb = clip::smooth01((t - 0.5f) / 0.4f) * (1.0f - clip::smooth01((t - (sitLength - 0.9f)) / 0.4f));
			Pose withBook = pose;
			clip::readArms(withBook);
			pose = clip::mix(pose, withBook, kb);
			if (stateTime - pageAt > pageNext) { pageAt = stateTime; pageNext = 5.0f + 6.0f * rnd.uniform(); }
			pose.book = (kb > 0.5f) ? stateTime - pageAt : -1.0f;
		}
		const V2 standPelvis = solve(clip::standFront(), standAt).pelvis;
		const V2 sitPelvis(standAt.x, standAt.y - 4.5f);   // high enough that the legs stay above the module's top
		placePelvis(standPelvis + (sitPelvis - standPelvis) * kp);
	}

	/// Fishing from the edge, t seconds after sitting down (of sitLength): rod out once seated, cast, wait for a bite,
	/// a nibble, strike; caught (2 in 3): reel the fish up, show it, let it go and watch it fall, cast again; missed:
	/// lower the rod and wait again. Reels in before standing up. The line hangs in the empty cells over the drop.
	void poseFish(float t, float sitLength) {
		const float LINE = 24.0f, ROD = 0.85f, STRUCK = 0.15f;   // line px; rod angles from straight up
		const float armsK = clip::smooth01((t - 0.5f) / 0.4f) * (1.0f - clip::smooth01((t - (sitLength - 0.5f)) / 0.3f));
		if (armsK <= 0.0f) return;
		float line = LINE, rod = ROD, fish = -1.0f, strike = 0.0f;
		const float cyc = stateTime - fishStart;
		const float castEnd = 0.6f + 0.8f, biteAt = castEnd + fishWait;   // 0.6 s watching the last one fall first
		if (cyc < 0.6f) { line = lineFrom; rod = rodFrom; }
		else if (cyc < castEnd) { const float k = clip::smooth01((cyc - 0.6f) / 0.8f); line = lineFrom + (LINE - lineFrom) * k; rod = rodFrom + (ROD - rodFrom) * k; }
		else if (cyc < biteAt) line = LINE + 0.4f * std::sin(2.5f * cyc);   // the float bobs
		else {
			const float b = cyc - biteAt;
			if (b < 0.5f) line = LINE + 1.5f * std::fabs(std::sin(25.0f * b));   // a nibble
			else if (b < 0.65f) { const float k = clip::smooth01((b - 0.5f) / 0.15f); rod = ROD + (STRUCK - ROD) * k; strike = k; }   // strike
			else if (fishCatch) {
				rod = STRUCK; strike = 1.0f; fish = b;
				line = (b < 1.55f) ? LINE + (7.0f - LINE) * clip::smooth01((b - 0.65f) / 0.9f) : 7.0f;   // reeled up
				if (b >= 3.3f) { fishFallAt = stateTime; startFishing(7.0f, STRUCK); fish = -1.0f; }   // let go
			}
			else {
				const float k = clip::smooth01((b - 0.65f) / 0.6f);   // nothing on it: lower the rod, wait again
				rod = STRUCK + (ROD - STRUCK) * k; strike = 1.0f - k;
				if (b >= 1.25f) startFishing(LINE, ROD);
			}
		}
		// Reel in over the last 1.2 s before standing up
		const float reel = clip::smooth01((t - (sitLength - 1.7f)) / 0.9f);
		line *= 1.0f - reel;
		if (line < 2.0f) fish = -1.0f;
		Pose arms = pose;
		clip::fishArms(arms, strike);
		pose = clip::mix(pose, arms, armsK);
		pose.rod = armsK > 0.5f;
		pose.rodAngle = rod; pose.line = line; pose.fish = fish;
		pose.fishFall = -1.0f;
		if (fishFallAt >= 0.0f) {
			const float tf = stateTime - fishFallAt;
			pose.fishFall = 300.0f * tf * tf;
			if (pose.fishFall > 60.0f) { fishFallAt = -1.0f; pose.fishFall = -1.0f; }
		}
	}
	/// A new cast-wait-bite cycle from now, the line and rod starting where they are.
	void startFishing(float lineNow, float rodNow) {
		fishStart = stateTime; lineFrom = lineNow; rodFrom = rodNow;
		fishWait = 5.0f + 8.0f * rnd.uniform();
		fishCatch = rnd.uniform() < 0.67f;
	}

	/// Does a click at p (rack px) land on him: within 2.5 px of a line, or on his head.
	bool hit(V2 p) const {
		if (!visible) return false;
		auto near = [&](V2 a, V2 b) {
			const V2 ab = b - a, ap = p - a;
			const float l2 = ab.x * ab.x + ab.y * ab.y;
			const float k = (l2 > 1e-6f) ? std::max(0.0f, std::min(1.0f, (ap.x * ab.x + ap.y * ab.y) / l2)) : 0.0f;
			const V2 d = ap - ab * k;
			return d.x * d.x + d.y * d.y <= 2.5f * 2.5f * rig.scale * rig.scale;
		};
		const V2 h = p - rig.headCentre;
		if (h.x * h.x + h.y * h.y <= (rig.headR + 1.5f) * (rig.headR + 1.5f)) return true;
		if (near(rig.pelvis, rig.neck)) return true;
		for (int i = 0; i < 2; i++) {
			if (near(rig.shoulder[i], rig.elbow[i]) || near(rig.elbow[i], rig.hand[i])) return true;
			if (near(rig.hip[i], rig.knee[i]) || near(rig.knee[i], rig.foot[i])) return true;
		}
		return false;
	}

	/// The missed ball has stopped: note where it lies (from his root, so it stays put as he moves), the hand nearer
	/// to it, and the arm angles that put that hand on it when he squats and leans over.
	void settleBall() {
		const int k = (int) (juggleStop - 1.0f) % 3;   // the ball thrown last
		const V2 at = ballAt(rig, k);
		ballRest = at - V2(rig.pelvis.x, root.y);
		ballArm = (at.x < rig.pelvis.x) ? 0 : 1;
		ballDown = true; ballSettle = stateTime;
		Pose p = clip::juggle(juggleU, juggleStop, juggleMiss);
		clip::squatFront(p, 1.0f);
		p.lean = (ballArm == 1) ? 0.55f : -0.55f;
		const V2 target = at - V2(0.0f, 1.2f * rig.scale);   // picked up from above (the rail is just out of reach)
		float best = 1e9f;
		for (int i = 0; i <= 50; i++) for (int j = 0; j <= 50; j++) {   // coarse, then fine around the best
			p.upperArm[ballArm] = -0.5f + 3.0f * i / 50.0f; p.elbow[ballArm] = -3.0f + 6.0f * j / 50.0f;
			const V2 d = solve(p, root).hand[ballArm] - target;
			const float e = d.x * d.x + d.y * d.y;
			if (e < best) { best = e; reachUpper = p.upperArm[ballArm]; reachElbow = p.elbow[ballArm]; }
		}
		const float u0 = reachUpper, e0 = reachElbow;
		for (int i = -10; i <= 10; i++) for (int j = -10; j <= 10; j++) {
			p.upperArm[ballArm] = u0 + 0.006f * i; p.elbow[ballArm] = e0 + 0.012f * j;
			const V2 d = solve(p, root).hand[ballArm] - target;
			const float e = d.x * d.x + d.y * d.y;
			if (e < best) { best = e; reachUpper = p.upperArm[ballArm]; reachElbow = p.elbow[ballArm]; }
		}
	}

	/// In a blend from a to b over u 0..1, the legs get there in the first third: caught mid stride (15 px from the
	/// side), legs and arms blended together were 15.6 px wide for a few frames.
	void legsFirst(const Pose& a, const Pose& b, float u) {
		const float k = clip::smooth01(std::min(1.0f, 3.0f * u));
		for (int i = 0; i < 2; i++) { pose.thigh[i] = a.thigh[i] + (b.thigh[i] - a.thigh[i]) * k; pose.knee[i] = a.knee[i] + (b.knee[i] - a.knee[i]) * k; }
	}

	/// Back to his own panel: he vanishes, and pops up next to it (at), as when the patch was opened.
	void sendHome(V2 at) {
		hide();
		leaveFar = false;
		sleeping = waking = fishing = reading = false;
		catchMate = -1; catchLeads = false;
		root = at;
	}

	/// The places he takes up, for the others to keep off (World::others): where he stands, where he is walking to,
	/// and moonwalking, both ends of his glide.
	void claimed(std::vector<V2>& out) const {
		if (!visible) return;
		out.push_back(V2(root.x, (r + 1) * rowPx));   // on his rail: sitting on an edge his feet (root) hang below it
		if (state == MOVING && !path.empty()) {
			const V2 end = World::feet(path.back().toC, path.back().toR);
			out.push_back(end);
			out.push_back(V2(end.x + 0.5f * HP, end.y));   // facing us there he stands on the cell's right edge
			// and where a moonwalk there will glide to: one tapping there got glided over (4 s in 20 min)
			if (goal == G_MOONWALK) out.push_back(V2(end.x + 2.0f * HP, end.y));
		}
		if (state == MOONWALK) { out.push_back(V2(moonX0, root.y)); out.push_back(V2(moonX0 + 2.0f * HP, root.y)); }
	}

	/// On a leg behind modules (he is out of sight for most of it).
	bool walkingBehind() const { return state == MOVING && legIndex < path.size() && path[legIndex].kind == Leg::BEHIND; }

	/// Sets c to a floor cell under his root (front-view moves stand on the edge between two cells; moonwalking and
	/// walking, c lags behind). False if there is none.
	bool cellUnderRoot(const World& w) {
		const int a = (int) std::floor(root.x / HP), b = (int) std::floor((root.x - 0.01f) / HP);
		if (w.floor(a, r)) { c = a; return true; }
		if (w.floor(b, r)) { c = b; return true; }
		return false;
	}

	/// Startled where he stands, by a click or a cable (no glow after): a little hop back with his hands up, facing
	/// face (0: as he faces). From the side, so it fits in a 1 HP gap.
	void startle(float face) {
		if (face != 0.0f) facing = face;
		pose.facing = facing;   // turning to a cable on the other side: from the side the angles are his, so turn the pose
		partner = -1; leads = false;
		path.clear();
		startleFrom = root.x;
		startleFromPose = (pose.view == VIEW_SIDE) ? pose : clip::standSide(facing);
		startleGlow = false;
		setState(STARTLE, 0.7f);
	}

	/// Clicked (the Rack side found it on him, with hit()). Asleep: he wakes. Standing about, dancing or walking: he
	/// startles; a third click within 3 s of the last knocks him over. Busy elsewhere (climbing, jumping, falling,
	/// greeting, peeking): nothing. Returns true when he reacted.
	bool poke(const World& w) {
		if (!visible) return false;
		pokes = (sincePoke < 3.0f) ? pokes + 1 : 1;
		sincePoke = 0.0f;
		if (state == SIT) {
			if (sleeping && !waking) { waking = true; wakeAt = stateTime; stateLength = stateTime + 1.7f; return true; }
			return false;
		}
		const bool walking = state == MOVING && legIndex < path.size() && path[legIndex].kind == Leg::WALK;
		switch (state) {
			case IDLE: case TAP: case WAVE: case DANCE: case FLOAT: case HEADBANG: case LISTEN: case SHRUG: case ROBOT:
			case CONDUCT: case AIRDRUM: case MOONWALK: case JUGGLE: case STARTLE: case SELFIE: break;
			case MOVING: if (walking) break; return false;
			// Not covering his ears: knocked over from there the dancer's dress made her 15.6 px wide from the side
			default: return false;
		}
		if (state == STARTLE && pokes < 3) return true;   // startled already: counts towards the third
		if (!cellUnderRoot(w)) return false;
		// Startled or knocked over facing the way he is drawn. Listening, 'facing' is still the way he walked there:
		// turned round to it, the startle's first frame was 8 px into the module he listened to, and he vanished.
		if (pose.view == VIEW_SIDE) facing = pose.facing;
		if (pokes >= 3) {
			pokes = 0;
			partner = -1; leads = false;
			path.clear();
			knockFrom = (pose.view == VIEW_SIDE) ? pose : clip::standSide(facing);
			knockFromX = root.x;
			// Each forearm swings to the squat's either way round: forward, or up and back (a whole turn more). From
			// hands up by his face (startled, ears covered) forward swept them out in front, 15.6 px wide. Take the
			// narrower of the four.
			float best = 1e9f;
			for (int ways = 0; ways < 4; ways++) {
				Pose to = clip::getUp(facing);
				for (int i = 0; i < 2; i++) if (ways & (1 << i)) to.elbow[i] += (knockFrom.elbow[i] > to.elbow[i] ? 2.0f : -2.0f) * PI_F;
				float widest = 0.0f;
				for (int j = 1; j < 10; j++) {
					float x0, y0, x1, y1;
					solve(clip::mix(knockFrom, to, j / 10.0f), V2(0.0f, 0.0f)).bounds(x0, y0, x1, y1);
					widest = std::max(widest, x1 - x0);
				}
				if (widest < best) { best = widest; knockTo = to; }
			}
			setState(KNOCKED, 1e9f);
			pose = knockFrom;   // from the front: drawn as he was until the next frame, 36 px wide in the floaty dance
		}
		else startle(0.0f);
		solveNow();
		return true;
	}

	/// A cable plugged into or pulled out of a module beside him (or the one he stands on): he startles, facing it.
	/// Only standing about or dancing; not again within 4 s.
	void flinchAtCables(const World& w) {
		if (w.plugged.empty() || sinceFlinch < 4.0f || !visible) return;
		switch (state) {
			case IDLE: case TAP: case WAVE: case DANCE: case FLOAT: case HEADBANG: case LISTEN: case SHRUG: case ROBOT:
			case CONDUCT: case AIRDRUM: case JUGGLE: break;
			default: return;
		}
		float face = 2.0f;   // none yet
		for (int cc = (int) std::floor((root.x - 22.0f) / HP); cc <= (int) std::floor((root.x + 22.0f) / HP); cc++) {
			if (w.pluggedNow(w.moduleAt(cc, r))) face = ((cc + 0.5f) * HP > root.x) ? 1.0f : -1.0f;
		}
		for (int cc = (int) std::floor((root.x - 8.0f) / HP); cc <= (int) std::floor((root.x + 8.0f) / HP); cc++) {
			if (face > 1.5f && w.pluggedNow(w.moduleAt(cc, r + 1))) face = 0.0f;
		}
		if (face > 1.5f) return;
		if (!cellUnderRoot(w)) return;
		sinceFlinch = 0.0f;
		startle(face);
	}

	/// He forgot to jump: out over the gap he looks down, looks at you, falls to the rail below, sits there dazed,
	/// gets up and shakes it off. Then on from there.
	void startFall() {
		fallAt = root;
		landed = false;
		path.clear();
		setState(FALL, 1e9f);
	}
	void fall(const World& w) {
		const float g = 1350.0f, T = std::sqrt(2.0f * rowPx / g);   // one row down: 0.75 s
		const float tLook = 0.6f, tOops = tLook + 0.5f, tFall = tOops + T;
		const float t = stateTime;
		if (!w.floor(c, r) || (!landed && !w.floor(c, r + 1))) { hide(); return; }
		if (t < tLook) { pose = clip::lookDown(clip::smooth01(t / 0.25f), facing); root = fallAt; return; }
		if (t < tOops) { pose = clip::oops(t - tLook); root = fallAt; return; }
		// From here he is in the gap, which can be 1 HP: each pose's drawing is centred on the middle of the cell (all
		// are 14.5 px wide or less). The centring is taken from the poses at rest, so a wobbling head does not slide him.
		const float cx = World::feet(c, r).x;
		const float cFall = centring(clip::fallFlail(0.0f, facing));
		if (t < tFall) {
			const float ft = t - tOops;
			pose = clip::fallFlail(ft, facing);
			root = V2(cx + cFall, fallAt.y + 0.5f * g * ft * ft);
			return;
		}
		if (!landed) { landed = true; r += 1; }
		if (!afterLanding(t - tFall)) chooseGoal(w);
	}

	/// On the rail after a fall (or knocked over), L seconds after landing: squat, dazed heap, up through the squat,
	/// head shake. False when it is over. In the middle of his cell, which can be a 1 HP gap: each pose's drawing is
	/// centred there, the centring taken from the poses at rest, so a wobbling head does not slide him.
	bool afterLanding(float L) {
		const float tLand = 0.15f, tDazed = tLand + 1.35f, tUp = tDazed + 0.5f, tShake = tUp + 0.6f;
		const float t = stateTime;   // the dazed wobble's clock
		const float cx = World::feet(c, r).x, ground = (r + 1) * rowPx;
		const float cHeap = centring(clip::dazed(0.0f, facing)), cSquat = centring(clip::getUp(facing));
		const float cStand = centring(clip::standSide(facing));
		// Lands in the squat he gets up through, shins upright: blending any wider squat into the heap swung the
		// thighs out level, 2 px past a 1 HP gap's sides
		if (L < tLand) { pose = clip::getUp(facing); root = V2(cx + cSquat, ground); return true; }
		if (L < tDazed) {
			const float k = clip::smooth01((L - tLand) / 0.25f);
			pose = clip::mix(clip::getUp(facing), clip::dazed(t, facing), k);
			root = V2(cx + cSquat + (cHeap - cSquat) * k, ground);
			return true;
		}
		if (L < tUp) {   // up through a squat: feet under him, then stand
			const float u = (L - tDazed) / 0.5f;
			if (u < 0.5f) {
				const float k = clip::smooth01(u * 2.0f);
				pose = clip::mix(clip::dazed(t, facing), clip::getUp(facing), k);
				root = V2(cx + cHeap + (cSquat - cHeap) * k, ground);
			}
			else {
				const float k = clip::smooth01(u * 2.0f - 1.0f);
				pose = clip::mix(clip::getUp(facing), clip::standSide(facing), k);
				root = V2(cx + cSquat + (cStand - cSquat) * k, ground);
			}
			return true;
		}
		root = V2(cx + cStand, ground);
		if (L < tShake) { pose = clip::shakeHead(L - tUp, facing); return true; }
		return false;
	}

	/// Where a path crosses a gap of 1 to 3 cells between two module tops on the same rail, he jumps it: those walk
	/// legs become a jump and a step to the middle of the landing cell. Now and then he forgets (then the path ends
	/// there: he falls). Wider gaps he walks across on the rail.
	void markJumps(const World& w) {
		std::vector<Leg> out;
		int cc = c, rr = r;   // where he is before each leg
		for (size_t i = 0; i < path.size(); ) {
			const Leg& l = path[i];
			if (l.kind == Leg::WALK && l.toR == rr && w.onModule(cc, rr) && w.floor(l.toC, rr) && !w.onModule(l.toC, rr)) {
				const int dir = l.toC - cc;
				int k = 0;
				while (k < 3 && i + k < path.size()) {
					const Leg& g = path[i + k];
					const int gc = cc + dir * (k + 1);
					if (g.kind != Leg::WALK || g.toR != rr || g.toC != gc || !w.floor(gc, rr) || w.onModule(gc, rr)) break;
					k++;
				}
				const int land = cc + dir * (k + 1);
				if (k >= 1 && i + k < path.size() && path[i + k].kind == Leg::WALK && path[i + k].toR == rr && path[i + k].toC == land && w.onModule(land, rr)) {
					Leg j;
					j.kind = Leg::JUMP; j.toC = land; j.toR = rr; j.side = (float) dir; j.gapC = cc + dir;
					j.forgot = rnd.uniform() < FORGET_JUMP;
					out.push_back(j);
					if (j.forgot) break;   // he will not get further than the gap
					Leg step; step.kind = Leg::WALK; step.toC = land; step.toR = rr;
					out.push_back(step);
					cc = land; i += (size_t) k + 1;
					continue;
				}
			}
			out.push_back(l);
			cc = l.toC; rr = l.toR; i++;
		}
		path = out;
	}

	/// A jump leg: walk to the take-off point, crouch, fly, land. Having forgotten: walk on out over the gap, and fall.
	void jump(const World& w, const Leg& l, float dt) {
		const float dir = l.side, rail = (r + 1) * rowPx;
		facing = dir;
		const float edgeX = w.edgeOf(c, r + 1, (int) dir), landEdgeX = w.edgeOf(l.toC, l.toR + 1, -(int) dir);   // of the module tops
		const float takeoffX = edgeX - dir * 3.0f, landX = landEdgeX + dir * 3.0f;
		if (stage == 0) {
			const float targetX = l.forgot ? World::feet(l.gapC, r).x : takeoffX;
			const float step = walkSpeed * dt;
			walkPhase += step / 22.0f; walkPhase -= std::floor(walkPhase);
			root.y = rail;
			if (std::fabs(targetX - root.x) <= step) {
				root.x = targetX;
				if (l.forgot) { c = l.gapC; startFall(); return; }
				stage = 1; legProgress = 0.0f;
			}
			else root.x += ((targetX > root.x) ? 1.0f : -1.0f) * step;
			pose = clip::walk(walkPhase, facing);
			return;
		}
		legProgress += dt;
		if (stage == 1) {   // crouch
			pose = clip::mix(clip::standSide(facing), clip::jumpCrouch(facing), clip::smooth01(legProgress / 0.12f));
			root = V2(takeoffX, rail);
			if (legProgress >= 0.15f) { stage = 2; legProgress = 0.0f; }
			return;
		}
		if (stage == 2) {   // in the air: a parabola JUMP_HEIGHT px high
			const float k = std::min(1.0f, legProgress / 0.55f);
			pose = clip::jumpAir(k, facing);
			root = V2(takeoffX + (landX - takeoffX) * k, rail - 4.0f * JUMP_HEIGHT * k * (1.0f - k));
			if (k >= 1.0f) { stage = 3; legProgress = 0.0f; }
			return;
		}
		// stage 3: land and give
		const float k = legProgress / 0.25f;
		pose = clip::mix(clip::jumpCrouch(facing), clip::standSide(facing), clip::smooth01(k * 1.3f - 0.3f));
		root = V2(landX, rail);
		if (k >= 1.0f) { c = l.toC; nextLeg(); }
	}

	/// How many cells he can reach from (c, r).
	/// Pops up near where he was, at a place where he can stand facing us (two empty cells side by side), preferring
	/// a place with room to roam. far: rather somewhere else entirely (leaving a small pocket).
	void popSomewhere(const World& w, bool far = false) {
		const int sc = (int) std::floor(root.x / HP), sr = (int) std::floor((root.y - 1.0f) / rowPx);
		struct Spot { int c, r; float d; };
		std::vector<Spot> spots;
		for (int rr = w.r0; rr <= w.r1; rr++) for (int cc = w.c0; cc < w.c1; cc++) {
			if (!w.floor(cc, rr) || !w.floor(cc + 1, rr) || w.takenBy(cc, cc + 1, rr)) continue;
			// Not far out in the open: popped up on the rail under the whole rack, he took 2 min to walk back
			if (w.farOut(w.index(cc, rr)) || w.farOut(w.index(cc + 1, rr))) continue;
			const float dx = (cc - sc) * HP, dy = (rr - sr) * rowPx * 0.3f;   // rather a near row than far along
			float d = dx * dx + dy * dy + rnd.uniform() * 400.0f;
			if (far) d = rnd.uniform();                                   // anywhere
			spots.push_back({cc, rr, d});
		}
		if (spots.empty()) { setState(HIDDEN, 1.0f); return; }  // nowhere to stand: try again later
		std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.d < b.d; });
		// The nearest with room to roam, counted in sight: counted with the walks behind modules, a 2 HP pocket
		// had the whole rack's room
		Parts parts;
		findParts(w, parts);
		size_t chosen = 0;
		for (size_t i = 0; i < spots.size(); i++) {
			if (far && spots[i].c == c && spots[i].r == r) continue;
			if (parts.sizeAt(w, spots[i].c, spots[i].r) >= ROOMY) { chosen = i; break; }
		}
		c = spots[chosen].c; r = spots[chosen].r;
		root = World::feet(c, r) + V2(HP * 0.5f, 0.0f);
		setState(POP, 0.6f);
		pose = clip::pop(0.0f);
	}

	/// Picks something to do somewhere reachable: first the kind, then the place, nearer places more often.
	void chooseGoal(const World& w) {
		partner = -1; leads = false;   // a pair dance ends when either of them moves on
		meetForCatch = false;
		PathMap pm;
		paths(w, c, r, pm);
		Parts parts;
		findParts(w, parts);
		std::vector<float> near(w.owner.size(), 0.0f);
		struct Cand { int c, r; float cost; float facing; };
		std::vector<Cand> byKind[NUM_GOALS];
		std::vector<Cand> cornerSleep;   // the sleeping places in a quiet corner (see NAP_CORNER_SHARE)
		for (int rr = w.r0; rr <= w.r1; rr++) for (int cc = w.c0; cc <= w.c1; cc++) {
			if (!w.floor(cc, rr)) continue;
			const float d = pm.dist[w.index(cc, rr)];
			if (d >= 1e29f) continue;
			if (d >= BEHIND_STEP && parts.sizeAt(w, cc, rr) < POCKET_SMALLEST) continue;   // into a small pocket
			near[w.index(cc, rr)] = nearModules(w, cc, rr);
			// Not where someone else is, or is going: two of them stood in one spot (both asleep on one edge, 39 s in
			// 20 min of a quiet test rack). Meeting and greeting find each other their own way.
			if (w.takenBy(cc, cc + 1, rr)) continue;
			for (int side = -1; side <= 1; side += 2) if (w.occupied(cc + side, rr)) {
				byKind[G_LISTEN].push_back({cc, rr, d, (float) side});
				byKind[G_PEEK].push_back({cc, rr, d, (float) side});
			}
			// Sitting on a module's side edge: nothing beside it in this row or the next, for the legs to hang in
			if (w.onModule(cc, rr)) for (int side = -1; side <= 1; side += 2) {
				if (w.floor(cc + side, rr) && !w.occupied(cc + side, rr + 1)) {
					byKind[G_SIT].push_back({cc, rr, d, (float) side}); byKind[G_SLEEP].push_back({cc, rr, d, (float) side});
					if (w.stillAround(cc, rr) >= QUIET_FOR_SLEEP) cornerSleep.push_back({cc, rr, d, (float) side});
					byKind[G_FISH].push_back({cc, rr, d, (float) side});   // the line hangs down over the drop
				}
			}
			if (w.floor(cc + 1, rr)) {
				byKind[G_HEADBANG].push_back({cc, rr, d, (rnd.uniform() < 0.5f) ? -1.0f : 1.0f});
				byKind[G_IDLE].push_back({cc, rr, d, 1.0f});
				byKind[G_DANCE].push_back({cc, rr, d, 1.0f});
				if (floatRoom(w, cc, rr)) byKind[G_FLOAT].push_back({cc, rr, d, 1.0f});
				byKind[G_ROBOT].push_back({cc, rr, d, 1.0f});
				byKind[G_CONDUCT].push_back({cc, rr, d, 1.0f});
				byKind[G_JUGGLE].push_back({cc, rr, d, 1.0f});
				byKind[G_SELFIE].push_back({cc, rr, d, 1.0f});
				if (w.floor(cc + 2, rr) && !w.takenBy(cc + 2, cc + 2, rr)) byKind[G_MOONWALK].push_back({cc, rr, d, 1.0f});   // three cells to glide over
				// Air drums next to a drum module, or on top of one
				const int beside[4] = {w.moduleAt(cc - 1, rr), w.moduleAt(cc + 2, rr), w.moduleAt(cc, rr + 1), w.moduleAt(cc + 1, rr + 1)};
				for (int m : beside) if (w.kindOf(m) == World::DRUM) { byKind[G_AIRDRUM].push_back({cc, rr, d, 1.0f}); break; }
				if (w.onModule(cc, rr) && w.onModule(cc + 1, rr)) {
					byKind[G_TAP].push_back({cc, rr, d, 1.0f});
					byKind[G_SIT].push_back({cc, rr, d, 0.0f});   // cross-legged
					byKind[G_SLEEP].push_back({cc, rr, d, 0.0f});
					if (w.stillAround(cc, rr) >= QUIET_FOR_SLEEP) cornerSleep.push_back({cc, rr, d, 0.0f});
					byKind[G_READ].push_back({cc, rr, d, 0.0f});
				}
				if (w.occupied(cc, rr - 1) || w.occupied(cc + 1, rr - 1)) byKind[G_WAVE].push_back({cc, rr, d, 1.0f});
			}
		}
		// In a pocket he can't walk out of to the biggest part of the rack, not even behind modules (more than
		// BEHIND_LONGEST HP of them in the way), or anywhere with little room: now and then leave by popping up
		// somewhere else. So he gets out of any pocket. Not from an island on rows of its own: that is his to roam.
		bool cutOff = true;
		for (size_t i = 0; i < pm.dist.size() && cutOff; i++) if (pm.dist[i] < 1e29f && parts.part[i] == parts.biggest) cutOff = false;
		const int mine = w.floor(c, r) ? parts.part[w.index(c, r)] : -1;
		// In a pocket, out is where he is meant to go: walks behind modules on the way don't make a place rarer
		const bool inPocket = mine >= 0 && parts.closedIn[(size_t) mine] && mine != parts.biggest;
		const bool cramped = parts.sizeAt(w, c, r) < ROOMY, pocket = mine >= 0 && parts.closedIn[(size_t) mine];
		if (cutOff && (cramped || pocket) && rnd.uniform() < (cramped ? 0.3f : 0.1f)) { hide(); leaveFar = true; return; }
		// With a beat he mostly dances; without one, now and then a floaty dance to nothing. The rhythmic dance has ten
		// styles to share its turns: 0.17 before them, 0.25 now.
		// When the whole rack has been quiet a while he mostly falls asleep.
		// Air drums only where there are drum modules (no candidates otherwise).
		// Fishing only where an edge has a drop beside it (no candidates otherwise).
		//                                       idle   listen tap    wave   dance  float  headbang sit    robot  moon   conduct sleep  drums  peek   fish   juggle read   selfie
		static const float noBeat[NUM_GOALS] = {0.10f, 0.27f, 0.12f, 0.08f, 0.00f, 0.08f, 0.00f, 0.08f, 0.04f, 0.04f, 0.03f, 0.00f, 0.06f, 0.06f, 0.05f, 0.06f, 0.04f, 0.03f};
		static const float onBeat[NUM_GOALS] = {0.04f, 0.13f, 0.07f, 0.05f, 0.25f, 0.07f, 0.09f, 0.04f, 0.09f, 0.07f, 0.07f, 0.00f, 0.12f, 0.03f, 0.02f, 0.05f, 0.00f, 0.03f};
		static const float hushed[NUM_GOALS] = {0.05f, 0.05f, 0.00f, 0.05f, 0.00f, 0.00f, 0.00f, 0.08f, 0.00f, 0.00f, 0.00f, 0.65f, 0.00f, 0.00f, 0.05f, 0.00f, 0.08f, 0.00f};
		const bool hush = quiet > QUIET_FOR_SLEEP;
		const float* kindShare = hush ? hushed : beatPresent ? onBeat : noBeat;
		// A kind he can only do past modules (air drums, with the only drum module in a pocket) gets the same smaller
		// chance as such places. Picked by its share alone, its place then had to be past modules: in the test rack
		// he walked behind modules 13 times in 20 min, 6.5 with this.
		auto bestOf = [&](const std::vector<Cand>& list) {
			float best = 0.0f;
			for (const Cand& cd : list) best = std::max(best, wayChance(cd.cost, inPocket) * near[w.index(cd.c, cd.r)] / (1.0f + walked(cd.cost) / KIND_NEAR));
			return best;
		};
		float share[NUM_GOALS];
		float total = 0.0f;
		for (int k = 0; k < NUM_GOALS; k++) {
			share[k] = kindShare[k] * bestOf(byKind[k]);
			total += share[k];
		}
		// Naps when the rack is not quiet (the hushed table has sleep already): in a quiet corner, or tired
		float cornerPart = 0.0f, tiredPart = 0.0f;
		if (!hush) {
			cornerPart = (beatPresent ? NAP_CORNER_BEAT_SHARE : NAP_CORNER_SHARE) * bestOf(cornerSleep);
			tiredPart = beatPresent ? 0.0f : NAP_TIRED_SHARE * bestOf(byKind[G_SLEEP]);
			share[G_SLEEP] += cornerPart + tiredPart;
			total += cornerPart + tiredPart;
		}
		if (total <= 0.0f) { setState(IDLE, 2.0f); return; }
		float pick = rnd.uniform() * total;
		int kind = 0;
		for (int k = 0; k < NUM_GOALS; k++) { if (share[k] <= 0.0f) continue; kind = k; pick -= share[k]; if (pick <= 0.0f) break; }
		if (kind == G_SLEEP) {
			nap = hush ? NAP_RACK : (rnd.uniform() * (cornerPart + tiredPart) < cornerPart) ? NAP_CORNER : NAP_TIRED;
			napLength = (nap == NAP_TIRED) ? NAP_TIRED_SHORTEST + (NAP_TIRED_LONGEST - NAP_TIRED_SHORTEST) * rnd.uniform() : SLEEP_LONGEST;
		}
		const std::vector<Cand>& cands = (kind == G_SLEEP && nap == NAP_CORNER) ? cornerSleep : byKind[kind];
		float wsum = 0.0f;
		std::vector<float> weight(cands.size());
		for (size_t i = 0; i < cands.size(); i++) {
			const float far = walked(cands[i].cost) / PLACE_NEAR;
			weight[i] = wayChance(cands[i].cost, inPocket) * near[w.index(cands[i].c, cands[i].r)] / (1.0f + far * far);
			if ((kind == G_SIT || kind == G_SLEEP) && cands[i].facing != 0.0f) weight[i] *= 3.0f;   // an edge to sit on, where there is one
			wsum += weight[i];
		}
		float p = rnd.uniform() * wsum;
		size_t chosen = cands.size() - 1;
		for (size_t i = 0; i < cands.size(); i++) { p -= weight[i]; if (p <= 0.0f) { chosen = i; break; } }
		const Cand& t = cands[chosen];
		goal = (Goal) kind; listenFacing = t.facing;
		followPath(w, pm, t.c, t.r);
	}

	/// How much less often a place is picked for the walks behind modules on the way there (BEHIND_CHANCE each), and
	/// for being a trip (TRAVEL_CHANCE, once however many drops and ladders and far out it takes).
	static float wayChance(float cost, bool behindFree = false) {
		float chance = 1.0f;
		if (!behindFree) for (float n = std::floor(cost / BEHIND_STEP); n > 0.0f; n -= 1.0f) chance *= BEHIND_CHANCE;
		if (std::fmod(cost, BEHIND_STEP) >= TRAVEL_STEP) chance *= TRAVEL_CHANCE;
		return chance;
	}

	/// The px walked and climbed on the way, without what the walks behind modules, drops and ladders add.
	static float walked(float cost) { return std::fmod(std::fmod(cost, BEHIND_STEP), TRAVEL_STEP); }

	/// Out in the open, places are picked less often: 1 within OPEN_NEAR HP of a module (World::openDist), then
	/// less, a quarter OPEN_FALL HP further out. Between two islands 40 HP apart he spent 25 to 45% of
	/// his time out in the open; it was every empty spot, there being many.
	static float nearModules(const World& w, int c, int r) {
		const float out = std::max(0.0f, (w.openDist[w.index(c, r)] - OPEN_NEAR) / OPEN_FALL);
		return 1.0f / (1.0f + 3.0f * out * out);
	}

	/// The legs from where he stands to floor cell (tc, tr), along the paths pm found from him.
	std::vector<Leg> pathTo(const World& w, const PathMap& pm, int tc, int tr) const {
		std::vector<Leg> legs;
		int at = (int) w.index(tc, tr);
		const int start = (int) w.index(c, r);
		while (at != start && at >= 0) { legs.push_back(pm.via[(size_t) at]); at = pm.from[(size_t) at]; }
		std::reverse(legs.begin(), legs.end());
		return legs;
	}

	/// Set off along the path pm found to floor cell (tc, tr), for the goal already set.
	void followPath(const World& w, const PathMap& pm, int tc, int tr) {
		path = pathTo(w, pm, tc, tr);
		markJumps(w);
		legIndex = 0; legProgress = 0.0f; stage = 0;
		if (path.empty()) arrive(w); else setState(MOVING, 1e9f);
	}

	/// Seconds these legs take: walking at walkSpeed, climbs at climbSpeed plus the steps to and from the wall.
	float pathTime(const std::vector<Leg>& legs) const {
		float t = 0.0f;
		int at = c;   // the column each leg starts from
		for (const Leg& l : legs) {
			if (l.kind == Leg::WALK) t += HP / walkSpeed;
			else if (l.kind == Leg::JUMP) t += 1.0f;
			else if (l.kind == Leg::BEHIND) t += HP * std::abs(l.toC - at) / walkSpeed;
			else if (l.kind == Leg::DROP) t += DROP_SECONDS;
			else if (l.kind == Leg::LADDER) t += LADDER_OUT + rowPx / climbSpeed + LADDER_IN;
			else t += std::fabs(l.toY - l.fromY) / climbSpeed + HP / walkSpeed;
			at = l.toC;
		}
		return t;
	}

	void arrive(const World& w) {
		switch (goal) {
			case G_LISTEN:
				heard = 0.0f;
				drumFor = 0.0f;
				listenModule = w.moduleAt(c + (int) listenFacing, r);
				setState(LISTEN, 3.0f + 3.0f * rnd.uniform());
				break;
			case G_TAP: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(TAP, 6.0f + 6.0f * rnd.uniform()); break;
			case G_WAVE: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); waveArm = (rnd.uniform() < 0.5f) ? 0 : 1; setState(WAVE, 2.0f + 1.5f * rnd.uniform()); break;
			case G_DANCE:
				root = World::feet(c, r) + V2(HP * 0.5f, 0.0f);
				// The first style (the one he always had) twice as often as each of the others. In a pair dance
				// dancePair puts the leader's over this.
				danceStyle = std::max(0, (int) (rnd.uniform() * (clip::NUM_STYLES + 1)) - 1);
				setState(DANCE, beatPeriod * (36.0f + 24.0f * rnd.uniform()));
				break;
			case G_FLOAT: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); floatPhase = 0.0f; setState(FLOAT, 24.0f + 18.0f * rnd.uniform()); break;
			case G_HEADBANG:
				// Side view, but he leans 14 px forward: he stands in the back one of two cells and bangs into the other
				facing = listenFacing;
				root = World::feet(c, r) + V2(HP * 0.5f * (1.0f - facing), 0.0f);
				setState(HEADBANG, beatPeriod * (24.0f + 24.0f * rnd.uniform()));
				break;
			case G_ROBOT: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(ROBOT, beatPeriod * (36.0f + 24.0f * rnd.uniform())); break;
			case G_CONDUCT: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(CONDUCT, beatPeriod * 4.0f * (8.0f + (float) (int) (8.0f * rnd.uniform()))); break;
			case G_MOONWALK:
				moonX0 = World::feet(c, r).x; moonBeats = 0.0f;
				root = World::feet(c, r);
				setState(MOONWALK, beatPeriod * (24.0f + 24.0f * rnd.uniform()));
				break;
			case G_AIRDRUM: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(AIRDRUM, beatPeriod * (24.0f + 24.0f * rnd.uniform())); break;
			case G_PEEK: {
				peekSide = (int) listenFacing;
				peekCycles = 2 + (rnd.uniform() < 0.5f ? 1 : 0);
				// Behind the module so that, leaning out, the middle of his head is 2 px out from its edge
				const float edgeX = w.sideFacing(c, r, peekSide);
				const float headOut = solve(clip::peek(1.0f, (float) peekSide, 0.0f), V2(0.0f, 0.0f)).headCentre.x;
				peekX = edgeX - peekSide * 2.0f - headOut;
				root = World::feet(c, r);
				peekWalk = std::fabs(peekX - root.x) / walkSpeed;
				setState(PEEK, 2.0f * peekWalk + peekCycles * peekCycle());
			} break;
			case G_JUGGLE:
				root = World::feet(c, r) + V2(HP * 0.5f, 0.0f);
				juggleU = 0.0f; juggleStop = 1e9f; juggleMiss = rnd.uniform() < 0.35f;
				setState(JUGGLE, 10.0f + 10.0f * rnd.uniform());
				break;
			case G_SELFIE: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(SELFIE, clip::SELFIE_LENGTH); break;
			case G_READ:
			case G_FISH:
			case G_SLEEP:
			case G_SIT:
				sleeping = (goal == G_SLEEP); waking = false;
				fishing = (goal == G_FISH);
				reading = (goal == G_READ);
				pageAt = -10.0f; pageNext = 4.0f + 4.0f * rnd.uniform();
				sitSide = (int) listenFacing;
				sitFrom = root;
				sitApproach = 0.0f;
				if (sitSide != 0) {
					const float edgeX = w.edgeOf(c, r + 1, sitSide);
					sitApproach = std::fabs(edgeX - sitSide * 4.0f - root.x) / walkSpeed;
				}
				else root = World::feet(c, r) + V2(HP * 0.5f, 0.0f);
				setState(SIT, sitApproach + (sleeping ? 1e6f : fishing ? 30.0f + 30.0f * rnd.uniform() : reading ? 20.0f + 20.0f * rnd.uniform() : 6.0f + 9.0f * rnd.uniform()));   // asleep: until he wakes
				if (fishing) { startFishing(0.0f, 0.85f); fishStart = sitApproach + 0.4f; fishFallAt = -1.0f; }   // casts 1 s after sitting down
				break;
			default: root = World::feet(c, r) + V2(HP * 0.5f, 0.0f); setState(IDLE, 1.5f + 2.0f * rnd.uniform()); break;
		}
	}

	// ---- Meeting another figure ----

	/// Free to stop and greet: on a rail (not climbing), not popping up or shrugging, and not greeted lately.
	bool canGreet() const {
		if (!visible || greetCooldown < 40.0f || partner >= 0) return false;
		if (std::fabs(root.y - std::round(root.y / rowPx) * rowPx) > 0.01f) return false;
		switch (state) {
			case IDLE: case TAP: case WAVE: case DANCE: case FLOAT: case LISTEN: case ROBOT: case CONDUCT: case AIRDRUM: return true;
			case MOVING: {
				// On a rail: not climbing, not out of sight behind modules, not hanging or on a ladder
				if (legIndex >= path.size() || walkingBehind()) return false;
				const Leg::Kind k = path[legIndex].kind;
				if (k == Leg::DROP || k == Leg::LADDER) return stage == 0;
				return k == Leg::WALK || stage != 1;
			}
			default: return false;
		}
	}

	void startGreet(float x, int row, float face, int kind) {
		greetKind = kind;
		root = V2(x, (row + 1) * rowPx);
		c = (int) std::floor(x / HP); r = row;
		facing = face;
		path.clear();
		setState(GREET, clip::GREET_LENGTH);
		greetCooldown = 0.0f;
		pose = clip::greet(0.0f, facing, greetKind);
		solveNow();
	}

	/// For changes made from outside update() (greeting, walking over): solve the rig now, or this frame draws the old
	/// pose under the new state (a headbang pose on a walk is 18.3 px wide from the side).
	void solveNow() {
		rig = solve(pose, root);
		rig.hairSwing = hair; rig.skirtFlare = flare;
	}

	/// Follows the path, leg by leg. Checks each leg against the world as it is now; if the rack changed under him, he
	/// replans from where he stands, or hides if he is mid-climb.
	void move(const World& w, float dt) {
		if (legIndex >= path.size()) { arrive(w); return; }
		const Leg& l = path[legIndex];
		if (!w.floor(l.toC, l.toR)) {
			// Gone behind modules already, a new way from there would start with him walking in plain view where he
			// can't be: out of sight he just goes (and pops up again later)
			const bool gone = l.kind == Leg::BEHIND && std::fabs(root.x - World::feet(c, r).x) > 0.5f * HP;
			if (stage == 0 && w.floor(c, r) && !gone) chooseGoal(w); else hide();
			return;
		}
		if (l.kind == Leg::JUMP) { jump(w, l, dt); return; }
		if (l.kind == Leg::DROP) { drop(l, dt); return; }
		if (l.kind == Leg::LADDER) { ladder(l, dt); return; }
		if (l.kind == Leg::WALK || l.kind == Leg::BEHIND) {   // behind modules he just walks on, out of sight
			const float targetX = World::feet(l.toC, l.toR).x;
			facing = (targetX > root.x) ? 1.0f : -1.0f;
			const float step = walkSpeed * dt;
			walkPhase += step / 22.0f;   // one stride per 22 px
			walkPhase -= std::floor(walkPhase);
			if (std::fabs(targetX - root.x) <= step) { root.x = targetX; c = l.toC; r = l.toR; nextLeg(); }
			else root.x += facing * step;
			root.y = (r + 1) * rowPx;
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
		root.y = (l.toR + 1) * rowPx;
		if (std::fabs(targetX - root.x) <= step) { root.x = targetX; c = l.toC; r = l.toR; nextLeg(); }
		else root.x += facing * step;
		pose = clip::walk(walkPhase, facing);
	}

	void nextLeg() { legIndex++; legProgress = 0.0f; stage = 0; }

	/// Walks to x on his rail (the first stage of a drop or a ladder). True once there.
	bool walkTo(float x, float dt) {
		const float step = walkSpeed * dt;
		walkPhase += step / 22.0f; walkPhase -= std::floor(walkPhase);
		root.y = (r + 1) * rowPx;
		if (std::fabs(x - root.x) <= step) { root.x = x; return true; }
		facing = (x > root.x) ? 1.0f : -1.0f;
		root.x += facing * step;
		pose = clip::walk(walkPhase, facing);
		return false;
	}

	/// A drop leg: to the middle of his cell, crouch with his hands on the rail, lower himself over it to hang by
	/// his hands, let go, land on the rail below in a squat and stand up. Each pose's drawing centred in the cell (the
	/// centring from the poses at rest), the hands kept on the rail while he lowers himself and hangs.
	void drop(const Leg& l, float dt) {
		const float rail = (r + 1) * rowPx, cx = World::feet(c, r).x;
		if (stage == 0) { if (walkTo(cx, dt)) { stage = 1; legProgress = 0.0f; } return; }
		legProgress += dt;
		const float t = legProgress;
		const Pose stand = clip::standSide(facing), crouch = clip::dropCrouch(facing), hangs = clip::hang(0.0f, facing);
		const float cStand = centring(stand), cCrouch = centring(crouch), cHang = centring(hangs);
		const float handUp = -solve(hangs, V2(0.0f, 0.0f)).hand[0].y;   // hanging: his feet this far below his hands
		const Rig crouched = solve(crouch, V2(0.0f, 0.0f));
		const float crouchHand = std::max(crouched.hand[0].y, crouched.hand[1].y);   // 0.1 px: on the rail
		const float t1 = DROP_CROUCH, t2 = t1 + DROP_LOWER, t3 = t2 + DROP_HANG;
		if (t < t1) {
			const float k = clip::smooth01(t / t1);
			pose = clip::mix(stand, crouch, k);
			root = V2(cx + cStand + (cCrouch - cStand) * k, rail);
			return;
		}
		if (t < t2) {   // over the rail, hands on it: root placed by them
			const float k = clip::smooth01((t - t1) / DROP_LOWER);
			pose = clip::mix(crouch, hangs, k);
			const float handNow = std::max(solve(pose, V2(0.0f, 0.0f)).hand[0].y, solve(pose, V2(0.0f, 0.0f)).hand[1].y);
			root = V2(cx + cCrouch + (cHang - cCrouch) * k, std::max(rail, rail - handNow + crouchHand * (1.0f - k)));
			return;
		}
		if (t < t3) { pose = clip::hang(t - t2, facing); root = V2(cx + cHang, rail + handUp); return; }
		const float fallBy = (l.toR + 1) * rowPx - (rail + handUp), T = std::sqrt(2.0f * fallBy / DROP_G);
		if (t < t3 + T) {
			const float ft = t - t3;
			pose = clip::dropping(ft / T, facing);
			root = V2(cx + cHang, rail + handUp + 0.5f * DROP_G * ft * ft);
			return;
		}
		if (r != l.toR) { c = l.toC; r = l.toR; }
		const float L = t - t3 - T, ground = (r + 1) * rowPx;
		const Pose squat = clip::getUp(facing);   // lands in the tight squat (15 px): the jump's is 17
		const float cSquat = centring(squat);
		if (L < 0.15f) { pose = squat; root = V2(cx + cSquat, ground); return; }
		if (L < DROP_LAND) {
			const float k = clip::smooth01((L - 0.15f) / (DROP_LAND - 0.15f));
			pose = clip::mix(squat, stand, k);
			root = V2(cx + cSquat + (cStand - cSquat) * k, ground);
			return;
		}
		root = V2(cx, ground);
		nextLeg();
	}

	/// The ladder's middle: in front of him, where his hands climbing reach it.
	float ladderX(float cx) const {
		static const float reach = climbReach();
		return cx + facing * (reach - 0.8f);
	}

	/// A ladder leg: to the middle of his cell, pull a ladder out, it shoots up to the rail above; climb it, step
	/// off, pull it up after him and put it away. He stays in his column: the ladder stands in front of him, in the
	/// next one, which is free (LADDER legs are only made where no module is beside him).
	void ladder(const Leg& l, float dt) {
		const float rail = (r + 1) * rowPx, top = l.toY, cx = World::feet(c, r).x;
		if (stage == 0) { if (walkTo(cx, dt)) { stage = 1; legProgress = 0.0f; } return; }
		const float lx = ladderX(cx), over = 8.0f;   // its top stands this far over the rail above
		const float folded = 14.0f;                   // px: folded up, as pulled out and put away
		pose.ladder = false;
		if (stage == 1) {   // pull it out, it shoots up
			legProgress += dt;
			const float t = legProgress;
			pose = clip::mix(clip::standSide(facing), clip::ladderHold(facing, true), clip::smooth01(t / 0.35f));
			root = V2(cx, rail);
			// Out of his pocket into his hands (folded, its foot by his hands), set down on the rail, then it shoots up
			const float hands = std::max(solve(pose, V2(0.0f, 0.0f)).hand[0].y, solve(pose, V2(0.0f, 0.0f)).hand[1].y);
			if (t > 0.3f) {
				const float foot = rail + hands * (1.0f - clip::smooth01((t - 0.55f) / 0.15f));
				const float h = folded + (rail - top + over - folded) * clip::smooth01((t - 0.7f) / 0.7f);
				pose.ladder = true; pose.ladderFoot = V2(lx, foot); pose.ladderTop = V2(lx, foot - h);
			}
			if (t >= LADDER_OUT) { stage = 2; legProgress = 0.0f; }
			return;
		}
		if (stage == 2) {   // up it
			const float step = climbSpeed * dt;
			climbPhase += step / 18.0f; climbPhase -= std::floor(climbPhase);
			root = V2(cx, std::max(top, root.y - step));
			pose = clip::climb(climbPhase, facing);
			pose.ladder = true; pose.ladderFoot = V2(lx, rail); pose.ladderTop = V2(lx, top - over);
			if (root.y <= top) { stage = 3; legProgress = 0.0f; c = l.toC; r = l.toR; }
			return;
		}
		// stage 3: on the rail above, pull it up after him, fold it and put it away
		legProgress += dt;
		const float t = legProgress;
		const Pose hold = clip::ladderHold(facing, false);
		if (t < 0.3f) pose = clip::mix(clip::climb(climbPhase, facing), hold, clip::smooth01(t / 0.3f));
		else if (t < 1.0f) pose = hold;
		else pose = clip::mix(hold, clip::standSide(facing), clip::smooth01((t - 1.0f) / 0.3f));
		root = V2(cx, top);
		// Its top comes to his hands, then it is pulled up and folds to them
		const float hands = top + std::max(solve(hold, V2(0.0f, 0.0f)).hand[0].y, solve(hold, V2(0.0f, 0.0f)).hand[1].y);
		const float tipY = (top - over) + (hands - folded - (top - over)) * clip::smooth01((t - 0.15f) / 0.3f);
		const float foot = (top + rowPx) + (hands - (top + rowPx)) * clip::smooth01((t - 0.3f) / 0.55f);
		if (t < 1.05f) { pose.ladder = true; pose.ladderFoot = V2(lx, std::max(foot, tipY + folded)); pose.ladderTop = V2(lx, tipY); }
		if (t >= LADDER_IN) nextLeg();
	}

	/// The furthest his drawing reaches forward over a whole climb cycle.
	static float climbReach() {
		float m = 0.0f;
		for (int i = 0; i < 64; i++) m = std::max(m, solve(clip::climb(i / 64.0f, 1.0f), V2(0.0f, 0.0f)).frontReach(0.0f));
		return m;
	}
};

/// Two figures on the same rail, about greeting distance apart, both free: they turn to each other and greet: a
/// high five half the time, else a fist bump or a bow. Returns true if they started. The Rack side calls this for
/// every pair of figures each frame.
static inline bool tryGreet(Figure& a, Figure& b, const World& w) {
	if (!a.canGreet() || !b.canGreet()) return false;
	if (std::fabs(a.root.y - b.root.y) > 0.5f) return false;
	// The greeting is chosen once per meeting, by the one with the lower id, before the distance check: each kind
	// has its own distance, and rolling every frame would pick whichever kind's distance they pass first
	Figure& chooser = (a.id <= b.id) ? a : b;
	if (chooser.greetNext < 0) chooser.greetNext = (chooser.rnd.uniform() < 0.5f) ? 0 : (chooser.rnd.uniform() < 0.5f) ? 1 : 2;
	const int kind = chooser.greetNext;
	const float reach = Figure::greetReach(kind);   // their hands meet in the middle
	const float dx = b.root.x - a.root.x;
	// Only when already about there, so stopping where they greet does not look like a jump
	if (std::fabs(dx) < 2.0f * reach - 6.0f || std::fabs(dx) > 2.0f * reach + 4.0f) return false;
	const int row = (int) std::lround(a.root.y / rowPx) - 1;
	const float sa = (dx >= 0.0f) ? 1.0f : -1.0f;
	const float mid = 0.5f * (a.root.x + b.root.x);
	const float ax = mid - sa * reach, bx = mid + sa * reach;
	// The cells they stand and reach in must be empty
	const int c0 = (int) std::floor((std::min(ax, bx) - 7.0f) / HP), c1 = (int) std::floor((std::max(ax, bx) + 7.0f) / HP);
	for (int cc = c0; cc <= c1; cc++) if (!w.floor(cc, row)) return false;
	a.startGreet(ax, row, sa, kind);
	b.startGreet(bx, row, -sa, kind);
	chooser.greetNext = -1;
	return true;
}

/// Now and then, a goes to b to greet her, however far, climbing if he must, and she waits for him. Thought about
/// every 5 s when both stand still and he has not greeted anyone for 2 minutes, then a 1 in 4 chance. In the
/// simulated racks (small, big, near and far apart) two of them meet by chance about every 2 minutes anyway, so
/// this adds 0 to 2 visits per 20 minutes: a fallback for when they have not met for a while.
static const float MEET_EVERY = 5.0f, MEET_CHANCE = 0.25f, MEET_COOLDOWN = 120.0f;
static const float MEET_LONGEST = 60.0f;   // seconds of walking and climbing, at most: she will not wait longer
                                           // (45 s, 90 HP of walking, missed the far side of a big rack)
static inline bool tryMeet(Figure& a, Figure& b, const World& w) {
	if (a.meetTimer < MEET_EVERY) return false;
	a.meetTimer = 0.0f;
	if (!a.visible || !b.visible || a.sinceWalkOver < MEET_COOLDOWN || a.greetCooldown < MEET_COOLDOWN || b.greetCooldown < 45.0f) return false;
	if (a.partner >= 0 || b.partner >= 0) return false;
	// a leaves what he is doing if he stands still; b must stand still too, so the target stays put. Not a shrug:
	// waiting stretches the state, and a stretched shrug is a slow shrug. Not headbanging: leaving it would snap him
	// upright in one frame.
	auto standing = [](Figure::State s) { return s == Figure::IDLE || s == Figure::TAP || s == Figure::WAVE || s == Figure::DANCE || s == Figure::FLOAT || s == Figure::LISTEN || s == Figure::ROBOT || s == Figure::CONDUCT; };
	if (!standing(a.state) || !standing(b.state)) return false;
	if (a.rnd.uniform() >= MEET_CHANCE) return false;   // before the path search, the costly part
	PathMap pm;
	paths(w, a.c, a.r, pm);
	// The cell about where their hands meet, on her side nearer to him first. The greeting itself starts on the way,
	// when tryGreet finds them close enough.
	const float nearSide = (a.root.x < b.root.x) ? -1.0f : 1.0f;
	// Now and then to play catch: then to 3 HP from her instead of greeting distance
	const bool forCatch = a.catchCooldown >= 90.0f && b.catchCooldown >= 90.0f && a.rnd.uniform() < 0.4f;
	const float away = forCatch ? 3.0f * HP : 20.0f;
	const int bc = (int) std::floor(b.root.x / HP);
	for (int k = 0; k < 2; k++) {
		const float side = k ? -nearSide : nearSide;
		const int tc = (int) std::floor((b.root.x + side * away) / HP);
		bool clear = true;
		for (int cc = std::min(tc, bc); cc <= std::max(tc, bc); cc++) if (!w.floor(cc, b.r)) clear = false;
		if (!clear) continue;
		// No way there, or not walking and climbing (behind modules, over to another island), or there
		if (pm.dist[w.index(tc, b.r)] >= TRAVEL_STEP || (tc == a.c && b.r == a.r)) continue;
		const float trip = a.pathTime(a.pathTo(w, pm, tc, b.r));
		if (trip > MEET_LONGEST) continue;
		a.goal = Figure::G_IDLE;
		a.followPath(w, pm, tc, b.r);
		if (a.state == Figure::MOVING) { a.move(w, 0.0f); a.solveNow(); }
		b.stateLength = std::max(b.stateLength, b.stateTime + trip + 2.0f);   // she waits
		a.sinceWalkOver = 0.0f;
		a.meetForCatch = forCatch;
		return true;
	}
	return false;
}

/// Now and then a free figure, a, goes to dance next to one who dances, b: mirrored, on b's beat, and they stop
/// together. Thought about every 4 s; b keeps dancing until they have danced together for a while.
static const float JOIN_EVERY = 4.0f, JOIN_CHANCE = 0.4f, JOIN_LONGEST = 15.0f;
static inline bool tryJoinDance(Figure& a, Figure& b, const World& w) {
	if (a.joinTimer < JOIN_EVERY) return false;
	a.joinTimer = 0.0f;
	if (!a.visible || !b.visible || a.id < 0 || b.id < 0 || a.partner >= 0 || b.partner >= 0) return false;
	if (b.state != Figure::DANCE && b.state != Figure::FLOAT && b.state != Figure::ROBOT) return false;
	const Figure::State s = a.state;
	if (s != Figure::IDLE && s != Figure::TAP && s != Figure::WAVE && s != Figure::LISTEN && s != Figure::DANCE && s != Figure::FLOAT) return false;
	if (a.pose.lift > 0.5f) return false;   // in mid-air (pogo): he'd drop to the rail as he set off
	if (a.rnd.uniform() >= JOIN_CHANCE) return false;   // before the path search, the costly part
	// b stands on the line between cells bl and bl + 1; the spots beside him are bl + 2, bl + 3 and bl - 2, bl - 1.
	// For the floaty dance one cell further out: arms 18.7 px each way, hand to hand 7.6 px apart over the free cell.
	const int bl = (int) std::floor(b.root.x / HP + 0.5f) - 1;
	const bool floaty = (b.state == Figure::FLOAT);
	const int away = floaty ? 3 : 2;
	PathMap pm;
	paths(w, a.c, a.r, pm);
	const int nearSide = (a.root.x > b.root.x) ? 1 : -1;
	for (int k = 0; k < 2; k++) {
		const int side = k ? -nearSide : nearSide;
		const int sc = (side > 0) ? bl + away : bl - away;
		if (!w.floor(sc, b.r) || !w.floor(sc + 1, b.r) || pm.dist[w.index(sc, b.r)] >= TRAVEL_STEP) continue;   // walking and climbing
		if (floaty && !Figure::floatRoom(w, sc, b.r)) continue;
		const float trip = a.pathTime(a.pathTo(w, pm, sc, b.r));
		if (trip > JOIN_LONGEST) continue;
		a.partner = b.id; a.leads = false;
		b.partner = a.id; b.leads = true;
		b.stateLength = std::max(b.stateLength, b.stateTime + trip + 8.0f);
		a.goal = (b.state == Figure::DANCE) ? Figure::G_DANCE : (b.state == Figure::ROBOT) ? Figure::G_ROBOT : Figure::G_FLOAT;
		a.followPath(w, pm, sc, b.r);
		// Called after update(): pose him now
		if (a.state == Figure::MOVING) a.move(w, 0.0f); else a.poseDance();
		a.solveNow();
		return true;
	}
	return false;
}

/// Keeps a pair dance in step: the one who joined takes the leader's beat and sway, mirrors him and stops when he
/// does. Clears the pair when either has moved on. The Rack side calls it for every two figures, each frame.
static inline void dancePair(Figure& x, Figure& y) {
	if (x.partner == y.id && y.partner != x.id) { x.partner = -1; x.leads = false; }
	if (y.partner == x.id && x.partner != y.id) { y.partner = -1; y.leads = false; }
	if (x.partner != y.id || y.partner != x.id) return;
	Figure& lead = x.leads ? x : y;
	Figure& follow = x.leads ? y : x;
	if (lead.state != Figure::DANCE && lead.state != Figure::FLOAT && lead.state != Figure::ROBOT) {
		lead.partner = follow.partner = -1;
		lead.leads = follow.leads = false;
		return;
	}
	if (follow.state != lead.state) return;   // still on his way
	follow.beatPresent = lead.beatPresent; follow.beatPhase = lead.beatPhase;
	follow.beatPeriod = lead.beatPeriod; follow.beatCount = lead.beatCount;
	follow.danceStyle = lead.danceStyle;
	// The wave runs on from the leader's hands to the follower's, a lag per hand, whichever side he stands
	follow.floatPhase = lead.floatPhase + ((follow.root.x > lead.root.x) ? -1.0f : 1.0f) * 2.0f * clip::FLOAT_LAG / (2.0f * PI_F);
	follow.floatPhase -= std::floor(follow.floatPhase);
	follow.stateLength = follow.stateTime + (lead.stateLength - lead.stateTime);
	follow.poseDance();
	follow.solveNow();
}

/// Playing catch, each frame for each pair (after both updated): both poses from the leader's clock, and the ball.
/// Toss n (from the leader when n is even): wind up and let go at 0.45 s, the catcher's hands come up from 0.4 s,
/// the ball flies 0.7 s in an arc and lands in them at 1.15 s, both settle until 1.4 s.
static inline void catchPair(Figure& x, Figure& y) {
	if (x.catchMate == y.id && y.catchMate != x.id) x.catchMate = -1;
	if (y.catchMate == x.id && x.catchMate != y.id) y.catchMate = -1;
	if (x.catchMate != y.id || y.catchMate != x.id || x.state != Figure::CATCH || y.state != Figure::CATCH) return;
	Figure& lead = x.catchLeads ? x : y;
	Figure& other = x.catchLeads ? y : x;
	const float T = lead.catchT;
	const int n = std::min((int) (T / CATCH_TOSS), lead.catchTosses - 1);
	const float q = T - n * CATCH_TOSS;
	Figure& thrower = (n % 2 == 0) ? lead : other;
	Figure& catcher = (n % 2 == 0) ? other : lead;
	const float back = clip::smooth01((q - 0.45f) / 0.45f);
	thrower.pose = (q < 0.45f) ? clip::catchThrow(q / 0.45f, thrower.facing) : clip::mix(clip::catchThrow(1.0f, thrower.facing), clip::catchHold(thrower.facing), back);
	const float ready = clip::smooth01((q - 0.4f) / 0.3f) * (1.0f - clip::smooth01((q - 1.15f) / 0.25f));
	catcher.pose = clip::catchReady(ready, catcher.facing);
	thrower.solveNow(); catcher.solveNow();
	// The ball: in the thrower's near hand, in the air, then between the catcher's hands
	const V2 up(0.0f, -1.5f);
	const V2 letGo = solve(clip::catchThrow(1.0f, thrower.facing), thrower.root).hand[0] + up;
	const Rig caught = solve(clip::catchReady(1.0f, catcher.facing), catcher.root);
	const V2 into = (caught.hand[0] + caught.hand[1]) * 0.5f + up;
	V2 ball;
	if (q < 0.45f) ball = thrower.rig.hand[0] + up;
	else if (q < 1.15f) {
		const float s = (q - 0.45f) / 0.7f, H = 8.0f + 0.12f * std::fabs(into.x - letGo.x);
		ball = V2(letGo.x + (into.x - letGo.x) * s, letGo.y + (into.y - letGo.y) * s - 4.0f * H * s * (1.0f - s));
	}
	else ball = (catcher.rig.hand[0] + catcher.rig.hand[1]) * 0.5f + up;
	lead.pose.catchBall = true; lead.pose.catchAt = ball;
	other.pose.catchBall = false;
	lead.solveNow();
}

/// Two on the same rail, 2 to 5 HP apart with nothing between them, b standing about and a standing about or walking
/// by: now and then (checked every 2 s, a third of the time, not within 90 s of the last game) they start playing
/// catch: turn to each other, and toss a ball back and forth 6 to 10 times. a leads: his clock runs it, and his figure
/// draws the ball.
static inline bool tryCatch(Figure& a, Figure& b, const World& w) {
	if (a.catchTimer < 2.0f) return false;
	a.catchTimer = 0.0f;
	// Walked over to play: she stops whatever she does standing (she waited for him)
	const bool invited = a.meetForCatch;
	auto free = [invited](const Figure& f, bool walking) {
		if (!f.visible || f.partner >= 0 || f.catchMate >= 0 || f.catchCooldown < 90.0f) return false;
		if (f.state == Figure::IDLE || f.state == Figure::TAP || f.state == Figure::WAVE || f.state == Figure::SHRUG) return true;
		if (!walking && invited && (f.state == Figure::DANCE || f.state == Figure::FLOAT || f.state == Figure::LISTEN || f.state == Figure::ROBOT || f.state == Figure::CONDUCT)) return true;
		return walking && f.state == Figure::MOVING && f.legIndex < f.path.size() && f.path[f.legIndex].kind == Leg::WALK;
	};
	if (!free(a, true) || !free(b, false) || std::fabs(a.root.y - b.root.y) > 0.5f) return false;
	const float dx = b.root.x - a.root.x;
	if (std::fabs(dx) < 2.0f * HP || std::fabs(dx) > 5.0f * HP) return false;
	const int row = (int) std::lround(a.root.y / rowPx) - 1;
	const int c0 = (int) std::floor((std::min(a.root.x, b.root.x) - 8.0f) / HP), c1 = (int) std::floor((std::max(a.root.x, b.root.x) + 8.0f) / HP);
	for (int cc = c0; cc <= c1; cc++) if (!w.floor(cc, row)) return false;
	if (!invited && a.rnd.uniform() >= 0.35f) return false;
	const float sa = (dx > 0.0f) ? 1.0f : -1.0f;
	Figure* both[2] = {&a, &b};
	for (int k = 0; k < 2; k++) {
		Figure& f = *both[k];
		if (!f.cellUnderRoot(w)) return false;
	}
	for (int k = 0; k < 2; k++) {
		Figure& f = *both[k];
		f.facing = k ? -sa : sa;
		f.catchMate = k ? a.id : b.id;
		f.catchLeads = (k == 0);
		f.catchT = 0.0f;
		f.path.clear();
		f.setState(Figure::CATCH, 1e9f);
	}
	a.catchTosses = std::min(CATCH_MOST, 6 + (int) (5.0f * a.rnd.uniform()));
	a.meetForCatch = false;
	catchPair(a, b);
	return true;
}


} // namespace autinn_figure