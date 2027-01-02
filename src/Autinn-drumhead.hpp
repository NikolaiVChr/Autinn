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
 *    drum, and the beater's slap and snap.
 *  - SnareHead: a dense, short crack (the head's many high modes), the stick, and wires that fall fast first and then
 *    slowly. Not used: wires that buzz in step with the head, as real ones do. It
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
	static constexpr float BODY_LEVEL = 0.5f;
	static constexpr float BODY_T60 = 0.75f;         // s, at Stomp's default DECAY
	static constexpr float DEFAULT_DECAY = 0.2f, DECAY_POWER = 0.7f;   // DECAY 0.1 to 0.8 gives 0.5 to 2 s
	static constexpr float BEND_OCTAVES = 0.18f;     // the pitch fall at Stomp's default SWEEP: 2.2 semitones
	static constexpr float DEFAULT_SWEEP = 0.35f;
	static constexpr float BEND_SEC = 0.03f, DEFAULT_PITCH_DECAY = 0.035f;
	// The beater, at Stomp's default CLICK: a slap at 0.7 to 3 kHz, 0.073 RMS over its first 30 ms, and a shorter snap
	// at 2.5 to 6.5 kHz, 0.106 over its first 12 ms
	static constexpr float DEFAULT_CLICK = 0.5f;
	static constexpr float SLAP_LEVEL = 1.6133f, SLAP_T60 = 0.03f, SLAP_RISE = 0.0003f;
	static constexpr float SNAP_LEVEL = 1.7709f, SNAP_T60 = 0.012f, SNAP_RISE = 0.0001f;
	static constexpr float DECLICK_SEC = 0.003f;
	// Where the beater lands, from the centre (0) to the edge (1): a little different every hit
	static constexpr float STRIKE_MIDDLE = 0.12f, STRIKE_SPREAD = 0.04f;

	/// Frequency and level re the lowest mode, the level struck at 0.08, 0.12 and 0.16 of the radius; T60 in s.
	/// The first two are the front head: a mode at 1.58 that rises in 4 ms, made of two that start equal and opposite.
	/// Then the 22 of the first 60 that are heard (the others together are 42 dB under them, A-weighted): the zeros of
	/// the Bessel functions, struck by a 5 ms push, with a small head's weak radiation of the modes that slosh from
	/// side to side, and 3 dB less around 280 Hz, where a kick is boxy.
	struct Mode { float ratio, level[3], t60; };
	static const Mode* modes() {
		static const Mode table[MODES] = {
			{1.5800f, {0.1500f, 0.1500f, 0.1500f}, 0.3000f}, {1.5800f, {-0.1500f, -0.1500f, -0.1500f}, 0.0253f},
			{1.5934f, {0.1232f, 0.1842f, 0.2446f}, 0.3036f}, {2.1356f, {0.0123f, 0.0274f, 0.0483f}, 0.2234f},
			{2.2954f, {1.1046f, 1.0488f, 0.9719f}, 0.2073f}, {2.9173f, {0.2555f, 0.3687f, 0.4651f}, 0.1618f},
			{3.5002f, {0.0336f, 0.0729f, 0.1230f}, 0.1342f}, {3.5985f, {0.6292f, 0.5389f, 0.4212f}, 0.1305f},
			{4.0590f, {0.0039f, 0.0128f, 0.0289f}, 0.1154f}, {4.2305f, {0.2115f, 0.2880f, 0.3329f}, 0.1106f},
			{4.8319f, {0.0312f, 0.0647f, 0.1023f}, 0.0966f}, {4.9033f, {0.2234f, 0.1600f, 0.0843f}, 0.0952f},
			{5.4122f, {0.0031f, 0.0096f, 0.0203f}, 0.0861f}, {5.5405f, {0.0653f, 0.0817f, 0.0823f}, 0.0840f},
			{6.2088f, {0.0098f, 0.0051f, 0.0001f}, 0.0749f}, {6.7463f, {0.0033f, 0.0099f, 0.0196f}, 0.0688f},
			{6.8491f, {0.0557f, 0.0620f, 0.0502f}, 0.0678f}, {7.4683f, {0.0255f, 0.0460f, 0.0584f}, 0.0621f},
			{7.5146f, {0.0524f, 0.0125f, -0.0220f}, 0.0617f}, {8.0711f, {0.0059f, 0.0164f, 0.0294f}, 0.0574f},
			{8.1570f, {0.0523f, 0.0495f, 0.0271f}, 0.0568f}, {8.7812f, {0.0095f, 0.0155f, 0.0165f}, 0.0527f},
			{9.3907f, {0.0016f, 0.0041f, 0.0065f}, 0.0493f}, {9.4644f, {0.0133f, 0.0100f, 0.0018f}, 0.0489f}
		};
		return table;
	}

	ModeBank<MODES> bank;
	WhiteNoise noise;
	rack::dsp::BiquadFilter slapLow, slapHigh, snapLow, snapHigh;
	float sampleRate = 0.0f, noiseScale = 1.0f;
	float bodyEnvelope = 0.0f, bodyFall = 0.0f, bend = 0.0f, bendFall = 0.0f;
	float slap = 0.0f, slapFall = 0.0f, slapStart = 0.0f, slapStartFall = 0.0f;
	float snap = 0.0f, snapFall = 0.0f, snapStart = 0.0f, snapStartFall = 0.0f;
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
		snapLow.setParameters(rack::dsp::BiquadFilter::HIGHPASS, 2500.0f / rate, 0.707f, 1.0f);
		snapHigh.setParameters(rack::dsp::BiquadFilter::LOWPASS, 6500.0f / rate, 0.707f, 1.0f);
		slapFall = std::exp(-T60_FALL / (SLAP_T60 * rate));
		slapStartFall = std::exp(-1.0f / (SLAP_RISE * rate));
		snapFall = std::exp(-T60_FALL / (SNAP_T60 * rate));
		snapStartFall = std::exp(-1.0f / (SNAP_RISE * rate));
		jumpFall = std::exp(-1.0f / (DECLICK_SEC * rate));
		clear();
	}

	void clear() {
		bank.clear();
		slapLow.reset();
		slapHigh.reset();
		snapLow.reset();
		snapHigh.reset();
		bodyEnvelope = bend = slap = slapStart = snap = snapStart = lastBody = jump = 0.0f;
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

	/// BLEND came up from 0 during a hit: the body goes on from the machine's envelope. The overtones and the beater
	/// come with the next hit.
	void takeOver(float machineEnvelope) {
		bodyEnvelope = machineEnvelope;
		bend = slap = slapStart = snap = snapStart = jump = 0.0f;
		untilUpdate = 0;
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
		bodyEnvelope = bend = slap = slapStart = snap = snapStart = 1.0f;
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
		const float x = noise.next() * noiseScale;
		const float beater = (SLAP_LEVEL * slapHigh.process(slapLow.process(x)) * slap * (1.0f - slapStart)
				+ SNAP_LEVEL * snapHigh.process(snapLow.process(x)) * snap * (1.0f - snapStart)) * clickKnob / DEFAULT_CLICK;
		lastBody = body * bodyEnvelope * morph.bodyLevel + jump * morph.amount;
		const float out = lastBody + morph.machine * machineClick + morph.acoustic * (BODY_LEVEL * bank.process() + beater);
		bodyEnvelope *= bodyFall;
		bend *= bendFall;
		slap *= slapFall;
		slapStart *= slapStartFall;
		snap *= snapFall;
		snapStart *= snapStartFall;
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

	/// As KickHead's. The crack, the stick and the wires come with the next hit.
	void takeOver(float machineEnvelope) {
		bodyEnvelope = machineEnvelope;
		wires = wiresFast = wiresStart = stick = 0.0f;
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