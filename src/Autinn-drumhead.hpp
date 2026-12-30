#pragma once
#include "Autinn-dsp.hpp"
#include <algorithm>
#include <cmath>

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

/**
 * The acoustic side of Stomp and Punch: what a real drum has that one swept oscillator has not.
 *
 * BLEND does not mix two drums there, as it does on the cymbals. Two kicks a little out of step cancel each other's
 * deep tone. Instead the module's one oscillator stays the body all the way, and only its pitch fall, length and level
 * glide from machine to acoustic; the parts here fade in on top, and the machine's own click or rattle fades out.
 * At BLEND 0 none of this runs, and the modules sound as before they had the knob.
 *
 *  - KickHead: the overtones of a struck head (Bessel modes, not harmonics), a second head behind the air in the
 *    drum, and the slap of the beater. Chosen by ear from three kicks: the open, long one.
 *  - SnareHead: a dense, short crack (the head's many high modes), the stick, and wires that fall fast first and then
 *    slowly. Chosen by ear from eight snares. Not used: wires that buzz in step with the head, as real ones do. It
 *    sounded artificial.
 *
 * Levels are at the input of the modules' saturation, where the machine's body is 1.
 */
namespace drumhead {

using rack::simd::float_4;

static constexpr float TWO_PI = 6.28318530717959f;
static constexpr float T60_FALL = 6.907755279f;     // a T60 is the time it takes to fall by 1000, or 60 dB
static constexpr float FADE_START = 0.40f;          // of the sample rate: modes tuned up fade out from here
static constexpr float FADE_END = 0.45f;            // to here, so none passes Nyquist, where it would alias
static constexpr float SILENT_AFTER = 1.5f;         // T60s after a hit until a mode is not run any more

/// N resonators (a multiple of 4), sorted from low to high: they die from the top, and then are not run.
template <int N>
struct ModeBank {
	static constexpr int GROUPS = N / 4;

	float ratio[N] = {}, t60[N] = {};                      // of each mode: frequency re the base, and s
	float re[N] = {}, im[N] = {};
	float coefRe[N] = {}, coefIm[N] = {}, fall[N] = {}, level[N] = {};
	long life[GROUPS] = {};                                // samples after the hit that a group is still heard
	long age = 0;
	int active = 0;                                        // groups running
	float sampleRate = 48000.0f, base = 0.0f;

	void clear() {
		for (int k = 0; k < N; k++) re[k] = im[k] = 0.0f;
		active = 0;
	}

	/// Every decay times `scale`
	void setDecay(float scale) {
		for (int g = 0; g < GROUPS; g++) {
			float longest = 0.0f;
			for (int k = 4 * g; k < 4 * g + 4; k++) {
				fall[k] = std::exp(-T60_FALL / (t60[k] * scale * sampleRate));
				longest = std::max(longest, t60[k] * scale);
			}
			life[g] = long(longest * SILENT_AFTER * sampleRate) + ((active > g) ? age : 0);
		}
		base = 0.0f;   // the coefficients have the fall in them
	}

	/// The base frequency in Hz. Only works anything out when it changed.
	void setFrequency(float hz) {
		if (std::fabs(hz - base) <= 1e-4f * base) return;   // a fifth of a cent
		base = hz;
		const float turn = TWO_PI * hz / sampleRate;
		for (int k = 0; k < N; k++) {
			const float relative = ratio[k] * hz / sampleRate;
			level[k] = std::max(0.0f, std::min(1.0f, (FADE_END - relative) / (FADE_END - FADE_START)));
			const float angle = (level[k] > 0.0f) ? ratio[k] * turn : 0.0f;
			coefRe[k] = fall[k] * std::cos(angle);
			coefIm[k] = fall[k] * std::sin(angle);
		}
	}

	/// After adding the strike to re (and im)
	void started() {
		age = 0;
		active = GROUPS;
	}

	inline float process() {
		if (active == 0) return 0.0f;
		float_4 sum(0.0f);
		for (int g = 0; g < active; g++) {
			const int k = 4 * g;
			const float_4 a = float_4::load(&re[k]), b = float_4::load(&im[k]);
			const float_4 cr = float_4::load(&coefRe[k]), ci = float_4::load(&coefIm[k]);
			sum += b * float_4::load(&level[k]);
			float_4 newRe = a * cr - b * ci;   // not const: Rack's store() is not marked const
			float_4 newIm = a * ci + b * cr;
			newRe.store(&re[k]);
			newIm.store(&im[k]);
		}
		age++;
		while (active > 0 && age > life[active - 1]) {
			active--;
			for (int k = 4 * active; k < 4 * active + 4; k++) re[k] = im[k] = 0.0f;
		}
		return sum[0] + sum[1] + sum[2] + sum[3];
	}
};

/// BLEND, 0 to 1, worked out for a voice: the body glides over, the machine's noise goes out, the head's parts come in
struct Morph {
	float amount = 0.0f;
	float bodyLevel = 1.0f, machine = 1.0f, acoustic = 0.0f;

	void set(float blend, float acousticBody) {
		amount = blend;
		bodyLevel = 1.0f + (acousticBody - 1.0f) * blend;
		machine = std::cos(0.25f * TWO_PI * blend);
		acoustic = std::sin(0.25f * TWO_PI * blend);
	}

	/// Between two times, by ratio: halfway between 0.1 and 0.4 s is 0.2
	float time(float machineSec, float acousticSec) const {
		return machineSec * std::pow(acousticSec / machineSec, amount);
	}
};

/// The kick's head, front head and beater. Stomp's oscillator is the lowest mode.
struct KickHead {
	static constexpr int MODES = 24;
	static constexpr int UPDATE_EVERY = 16;          // samples: how often the overtones follow the pitch
	static constexpr float BODY_LEVEL = 0.26f;
	static constexpr float BODY_T60 = 1.3f;          // s, at Stomp's default DECAY
	static constexpr float DEFAULT_DECAY = 0.2f, DECAY_POWER = 0.7f;   // DECAY 0.1 to 0.8 gives 0.8 to 3.4 s
	static constexpr float BEND_OCTAVES = 0.111f;    // the pitch fall at Stomp's default SWEEP: 1.3 semitones
	static constexpr float DEFAULT_SWEEP = 0.35f;
	static constexpr float BEND_SEC = 0.05f, DEFAULT_PITCH_DECAY = 0.035f;
	static constexpr float SLAP_LEVEL = 0.2832f;     // 0.012 RMS over the first 30 ms, at Stomp's default CLICK
	static constexpr float SLAP_T60 = 0.03f, SLAP_RISE = 0.0004f, DEFAULT_CLICK = 0.5f;
	static constexpr float DECLICK_SEC = 0.003f;
	// Where the beater lands, from the centre (0) to the edge (1): a little different every hit
	static constexpr float STRIKE_MIDDLE = 0.12f, STRIKE_SPREAD = 0.04f;

	/// Frequency and level re the lowest mode, the level struck at 0.08, 0.12 and 0.16 of the radius; T60 in s.
	/// The 22 of the first 60 that are heard (the others together are 39 dB under them, A-weighted): the zeros of the
	/// Bessel functions, struck by a 5 ms push, with a small head's weak radiation of the modes that slosh from side to
	/// side. Then the front head: a mode at 1.58 that rises in 4 ms, made of two that start equal and opposite.
	struct Mode { float ratio, level[3], t60; };
	static const Mode* modes() {
		static const Mode table[MODES] = {
			{1.5800f, {0.3000f, 0.3000f, 0.3000f}, 0.7800f}, {1.5800f, {-0.3000f, -0.3000f, -0.3000f}, 0.0267f},
			{1.5934f, {0.1280f, 0.1915f, 0.2542f}, 0.7894f}, {2.1356f, {0.0137f, 0.0307f, 0.0541f}, 0.5809f},
			{2.2954f, {1.2718f, 1.2075f, 1.1190f}, 0.5390f}, {2.9173f, {0.3273f, 0.4724f, 0.5959f}, 0.4207f},
			{3.5002f, {0.0463f, 0.1005f, 0.1697f}, 0.3490f}, {3.5985f, {0.8756f, 0.7499f, 0.5861f}, 0.3392f},
			{4.0590f, {0.0056f, 0.0183f, 0.0412f}, 0.2999f}, {4.2305f, {0.3022f, 0.4114f, 0.4755f}, 0.2875f},
			{4.8319f, {0.0440f, 0.0912f, 0.1442f}, 0.2511f}, {4.9033f, {0.3140f, 0.2248f, 0.1185f}, 0.2474f},
			{5.4122f, {0.0042f, 0.0130f, 0.0277f}, 0.2238f}, {5.5405f, {0.0883f, 0.1105f, 0.1114f}, 0.2185f},
			{6.2088f, {0.0126f, 0.0065f, 0.0002f}, 0.1947f}, {6.7463f, {0.0041f, 0.0123f, 0.0244f}, 0.1790f},
			{6.8491f, {0.0686f, 0.0763f, 0.0618f}, 0.1763f}, {7.3253f, {0.0011f, 0.0051f, 0.0137f}, 0.1647f},
			{7.4683f, {0.0302f, 0.0545f, 0.0692f}, 0.1615f}, {7.5146f, {0.0618f, 0.0148f, -0.0259f}, 0.1605f},
			{8.0711f, {0.0067f, 0.0188f, 0.0338f}, 0.1493f}, {8.1570f, {0.0597f, 0.0565f, 0.0310f}, 0.1477f},
			{8.7812f, {0.0105f, 0.0172f, 0.0183f}, 0.1371f}, {9.4644f, {0.0144f, 0.0108f, 0.0020f}, 0.1271f}
		};
		return table;
	}

	ModeBank<MODES> bank;
	WhiteNoise noise;
	rack::dsp::BiquadFilter slapLow, slapHigh;
	float sampleRate = 0.0f, noiseScale = 1.0f;
	float bodyEnvelope = 0.0f, bodyFall = 0.0f, bend = 0.0f, bendFall = 0.0f;
	float slap = 0.0f, slapFall = 0.0f, slapStart = 0.0f, slapStartFall = 0.0f;
	float lastBody = 0.0f, jump = 0.0f, jumpFall = 0.0f;
	float decayScale = 0.0f;
	int untilUpdate = 0;

	void setSampleRate(float rate) {
		if (rate == sampleRate) return;
		sampleRate = bank.sampleRate = rate;
		noiseScale = std::sqrt(rate / 48000.0f);   // noise power per Hz the same at every rate
		for (int k = 0; k < MODES; k++) {
			bank.ratio[k] = modes()[k].ratio;
			bank.t60[k] = modes()[k].t60;
		}
		decayScale = 0.0f;
		slapLow.setParameters(rack::dsp::BiquadFilter::HIGHPASS, 700.0f / rate, 0.707f, 1.0f);
		slapHigh.setParameters(rack::dsp::BiquadFilter::LOWPASS, 3000.0f / rate, 0.707f, 1.0f);
		slapFall = std::exp(-T60_FALL / (SLAP_T60 * rate));
		slapStartFall = std::exp(-1.0f / (SLAP_RISE * rate));
		jumpFall = std::exp(-1.0f / (DECLICK_SEC * rate));
		clear();
	}

	void clear() {
		bank.clear();
		slapLow.reset();
		slapHigh.reset();
		bodyEnvelope = bend = slap = slapStart = lastBody = jump = 0.0f;
	}

	/// DECAY in s as on the knob, the machine body's own time constant, and P.DECAY in s
	void setTimes(const Morph& morph, float decay, float machineBodySec, float pitchDecay) {
		const float scale = std::pow(decay / DEFAULT_DECAY, DECAY_POWER);
		if (scale != decayScale) {
			decayScale = scale;
			bank.setDecay(scale);
		}
		bodyFall = std::exp(-1.0f / (morph.time(machineBodySec, BODY_T60 / T60_FALL * scale) * sampleRate));
		bendFall = std::exp(-1.0f / (BEND_SEC * pitchDecay / DEFAULT_PITCH_DECAY * sampleRate));
	}

	void hit() {
		const float place = 1.0f + noise.next();   // 0 to 2: along the three levels of each mode
		const int i = (place < 1.0f) ? 0 : 1;
		const float between = place - float(i);
		for (int k = 0; k < MODES; k++) {
			const float* l = modes()[k].level;
			bank.re[k] += l[i] + (l[i + 1] - l[i]) * between;   // added to what still rings, as on a real head
		}
		bank.started();
		jump = lastBody;   // the body starts again from 0: what it was fades out instead of stopping
		bodyEnvelope = bend = slap = slapStart = 1.0f;
		untilUpdate = 0;
	}

	/// The pitch in octaves over the base, from the machine's sweep. SWEEP bends a real head only a little.
	inline float pitch(const Morph& morph, float machineOctaves, float sweep) const {
		return machineOctaves + (BEND_OCTAVES * std::sqrt(sweep / DEFAULT_SWEEP) * bend - machineOctaves) * morph.amount;
	}

	/// One sample ahead of the saturation: body is the oscillator (-1 to 1) at hz, machineClick the machine's click
	inline float process(const Morph& morph, float body, float hz, float machineClick, float clickKnob) {
		if (--untilUpdate <= 0) {
			untilUpdate = UPDATE_EVERY;
			bank.setFrequency(hz);
		}
		const float x = slapHigh.process(slapLow.process(noise.next() * noiseScale));
		const float beater = SLAP_LEVEL * clickKnob / DEFAULT_CLICK * x * slap * (1.0f - slapStart);
		lastBody = body * bodyEnvelope * morph.bodyLevel + jump * morph.amount;
		const float out = lastBody + morph.machine * machineClick + morph.acoustic * (BODY_LEVEL * bank.process() + beater);
		bodyEnvelope *= bodyFall;
		bend *= bendFall;
		slap *= slapFall;
		slapStart *= slapStartFall;
		jump *= jumpFall;
		return out;
	}

	bool sounding() const { return bank.active > 0 || bodyEnvelope > 0.001f; }
};

/// The snare's crack, stick and wires. Punch's oscillator is the head's lowest mode.
struct SnareHead {
	static constexpr int MODES = 64;
	static constexpr float BODY_LEVEL = 0.4516f;
	static constexpr float BODY_SEC = 0.0222f;       // time constant at Punch's default DECAY
	static constexpr float DEFAULT_DECAY = 0.2f, DEFAULT_SNAP = 0.25f, DEFAULT_SWEEP = 0.2f;
	static constexpr float DEFAULT_HZ = 130.8f;
	static constexpr float CRACK_LEVEL = 0.05642f;   // 0.086 RMS over the first 30 ms
	static constexpr float WIRES_LEVEL = 0.5973f;   // 0.191 RMS over the first 30 ms, at Punch's default SNAPPY
	static constexpr float STICK_LEVEL = 1.26f;   // 0.121 RMS over the first 4 ms
	static constexpr float WIRES_T60 = 0.24f, WIRES_FAST_T60 = 0.06f, WIRES_FAST = 1.2f, WIRES_RISE = 0.0008f;
	static constexpr float STICK_T60 = 0.004f;

	ModeBank<MODES> crack;
	WhiteNoise noise;
	rack::dsp::BiquadFilter wireBand, stickBand;
	float sampleRate = 0.0f, noiseScale = 1.0f;
	float bodyEnvelope = 0.0f, bodyFall = 0.0f;
	float wires = 0.0f, wiresFall = 0.0f, wiresFast = 0.0f, wiresFastFall = 0.0f, wiresStart = 0.0f, wiresStartFall = 0.0f;
	float stick = 0.0f, stickFall = 0.0f;

	void setSampleRate(float rate) {
		if (rate == sampleRate) return;
		sampleRate = crack.sampleRate = rate;
		noiseScale = std::sqrt(rate / 48000.0f);
		// 1.5 to 8 kHz and 1.5 to 12 kHz
		wireBand.setParameters(rack::dsp::BiquadFilter::BANDPASS, 3464.0f / rate, 0.533f, 1.0f);
		stickBand.setParameters(rack::dsp::BiquadFilter::BANDPASS, 4243.0f / rate, 0.404f, 1.0f);
		wiresStartFall = std::exp(-1.0f / (WIRES_RISE * rate));
		stickFall = std::exp(-T60_FALL / (STICK_T60 * rate));
		clear();
	}

	void clear() {
		crack.clear();
		wireBand.reset();
		stickBand.reset();
		bodyEnvelope = wires = wiresFast = wiresStart = stick = 0.0f;
	}

	/// DECAY in s as on the knob, and the machine body's own time constant
	void setTimes(const Morph& morph, float decay, float machineBodySec) {
		const float scale = decay / DEFAULT_DECAY;
		bodyFall = std::exp(-1.0f / (morph.time(machineBodySec, BODY_SEC * scale) * sampleRate));
		wiresFall = std::exp(-T60_FALL / (WIRES_T60 * scale * sampleRate));
		wiresFastFall = std::exp(-T60_FALL / (WIRES_FAST_T60 * scale * sampleRate));
	}

	/// How far the pitch falls, in Hz, from the machine's sweep: as on Stomp, a real head bends only a little
	static float sweepHz(const Morph& morph, float machineHz, float sweep, float machineHzAtFull) {
		const float acousticHz = machineHzAtFull * DEFAULT_SWEEP * std::sqrt(sweep / DEFAULT_SWEEP);
		return machineHz + (acousticHz - machineHz) * morph.amount;
	}

	/// The head tuned to hz: the crack follows it, an octave each way.
	void hit(float hz) {
		// Every hit is other modes, evenly spread (by ratio) from 500 Hz to 4 kHz: struck somewhere else, it is
		const float tune = std::max(0.5f, std::min(2.0f, hz / DEFAULT_HZ));
		for (int k = 0; k < MODES; k++) {
			const float kHz = 0.5f * std::pow(8.0f, (float(k) + 0.5f + 0.5f * noise.next()) / float(MODES));
			crack.ratio[k] = kHz * 1000.0f;
			crack.t60[k] = 0.06f * std::pow(kHz, -0.4f);
			const float amount = (0.75f + 0.25f * noise.next()) * std::pow(kHz, -0.3f);
			const float angle = 0.5f * TWO_PI * noise.next();
			crack.re[k] = amount * std::cos(angle);
			crack.im[k] = amount * std::sin(angle);
		}
		crack.setDecay(1.0f);
		crack.setFrequency(tune);   // the ratios are in Hz here
		crack.started();
		bodyEnvelope = wires = wiresFast = wiresStart = stick = 1.0f;
	}

	/// One sample ahead of the saturation: body is the oscillator, machineWires the machine's rattle
	inline float process(const Morph& morph, float body, float machineWires, float snapKnob, float accent) {
		const float x = noise.next() * noiseScale;
		const float rattle = wireBand.process(x) * (wires + WIRES_FAST * wiresFast) * (1.0f - wiresStart);
		const float tap = stickBand.process(x) * stick;
		const float harder = 1.0f + 0.5f * accent;
		const float parts = CRACK_LEVEL * crack.process() + STICK_LEVEL * harder * tap
				+ WIRES_LEVEL * snapKnob / DEFAULT_SNAP * harder * rattle;
		const float out = body * bodyEnvelope * morph.bodyLevel + morph.machine * machineWires + morph.acoustic * parts;
		bodyEnvelope *= bodyFall;
		wires *= wiresFall;
		wiresFast *= wiresFastFall;
		wiresStart *= wiresStartFall;
		stick *= stickFall;
		return out;
	}

	bool sounding() const { return wires > 0.001f || bodyEnvelope > 0.001f; }
};

} // namespace drumhead
