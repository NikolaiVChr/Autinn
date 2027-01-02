#pragma once
#include "Autinn.hpp"
#include "Autinn-dsp.hpp"
#include "Autinn-metal.hpp"
#include <cmath>
#include <algorithm>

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

/*
 * Clap: the sound of Hands. Two engines, blended, driven and limited as the other drums (metal::BlendVoice).
 *
 * Measured on recordings of real claps: a pair of hands is not a burst of noise, but a few loud swings at 400 to
 * 1800 Hz that last about 5 ms. Under them is a softer, noisy body, gone after about 80 ms. Most of it is under 3 kHz.
 *
 * Hands (acoustic): each pair of hands is a short pulse into four resonators, at random pitches and at a random time, so
 * no two hits are alike. The noise is shared: every pair adds its power to the same envelopes.
 * Machine: one noise through a band-pass, opened by evenly spaced bursts. The last one rings out.
 */
namespace clap {

using rack::simd::float_4;
using metal::PI_F;
using metal::t60ToMultiplier;

static constexpr int MAX_PEOPLE = 16;
static constexpr float NOISE_RATE = 48000.0f;      // the noise levels are set for this rate
static constexpr float UNIFORM_TO_RMS = 1.7320508f;  // WhiteNoise is even between -1 and 1: this makes it 1 RMS
static constexpr float PLAIN_VELOCITY = 0.55f;     // a hit without accent; a full accent is 1
static constexpr float LOW_CUT_HZ = 350.0f;
static constexpr float TOP_LIMIT = 0.45f;          // no filter above this much of the sample rate

inline void setFilter(rack::dsp::BiquadFilter& f, rack::dsp::BiquadFilter::Type type, float hz, float q, float rate) {
	f.setParameters(type, std::min(hz / rate, TOP_LIMIT), q, 1.0f);
}

inline float dBToGain(float dB) {
	return std::pow(10.0f, dB / 20.0f);
}

/// Three points of dB over a knob from -1 to 1: 0 in the middle. Holds the level as it is heard.
inline float heldGain(float x, float down, float up) {
	return dBToGain(x < 0.0f ? -x * down : x * up);
}

/// What the knobs People and Spread set, for both engines. Used from the next hit.
struct Crowd {
	int people = 4;
	float spread = 0.011f;   // s: between the machine's bursts, and about that between the hands
};

// ------------------------------------------------------------------------------------------------- machine

struct Machine {
	static constexpr float BAND_HZ = 1050.0f, BAND_Q = 1.3f;
	static constexpr float AIR_HZ = 3286.0f, AIR_Q = 0.782f, AIR_LEVEL = 0.17f;   // 1.8 to 6 kHz
	static constexpr float BURST_T60 = 0.026f, BODY_T60 = 0.125f, TAIL_T60 = 0.6f, TAIL_LEVEL = 0.12f;
	static constexpr float DIP = 0.35f, DIP_SEC = 0.004f;   // the last burst swells in a little
	static constexpr int DESIGNED_BURSTS = 4;
	static constexpr float GAIN = 4.597f / PLAIN_VELOCITY;

	WhiteNoise noise;
	rack::dsp::BiquadFilter band, air, lowCut;
	float rate = 48000.0f, noiseScale = 1.0f, tune = 1.0f, decay = 1.0f, tone = 0.0f, airLevel = AIR_LEVEL, level = 1.0f;
	float burstFall = 0.0f, bodyFall = 0.0f, tailFall = 0.0f, dipFall = 0.0f;
	float burst = 0.0f, body = 0.0f, tail = 0.0f, dip = 0.0f, velocity = 0.0f;
	int burstsLeft = 0;
	float together = 1.0f;   // many bursts are each softer, so the clap keeps its loudness
	long nextBurst = 0, gap = 1, silentAfter = 0;
	Crowd crowd;
	bool sounding = false;

	void setSampleRate(float r) {
		rate = r;
		noiseScale = UNIFORM_TO_RMS * std::sqrt(rate / NOISE_RATE);
		burstFall = t60ToMultiplier(BURST_T60, rate);
		dipFall = std::exp(-1.0f / (DIP_SEC * rate));
		setFilter(lowCut, rack::dsp::BiquadFilter::HIGHPASS, LOW_CUT_HZ, 0.707f, rate);
		applyFilters();
		applyDecay();
	}

	void setTuneDecay(float t, float d) {
		if (d != decay) {
			// The tail lasts as much longer, or shorter, as its decay. The bursts still to come keep their time.
			if (sounding && decay > 0.0f) {
				const long bursts = (burstsLeft > 0) ? nextBurst + long(burstsLeft - 1) * gap : 0;
				if (silentAfter > bursts) silentAfter = bursts + long(double(silentAfter - bursts) * double(d) / double(decay));
			}
			decay = d;
			applyDecay();
		}
		if (t != tune) { tune = t; applyFilters(); }
	}

	void setTone(float t) {
		if (t != tone) { tone = t; applyFilters(); }
	}

	void applyDecay() {
		bodyFall = t60ToMultiplier(BODY_T60 * decay, rate);
		tailFall = t60ToMultiplier(TAIL_T60 * decay, rate);
	}

	void applyFilters() {
		const float octaves = std::log2(tune);
		const float shift = tune * std::pow(2.0f, TONE_BAND * tone);
		setFilter(band, rack::dsp::BiquadFilter::BANDPASS, BAND_HZ * shift, BAND_Q, rate);
		setFilter(air, rack::dsp::BiquadFilter::BANDPASS, AIR_HZ * std::sqrt(tune), AIR_Q, rate);
		setFilter(lowCut, rack::dsp::BiquadFilter::HIGHPASS, LOW_CUT_HZ * std::min(1.0f, tune), 0.707f, rate);
		airLevel = AIR_LEVEL * std::pow(2.0f, TONE_AIR * tone);
		level = heldGain(tone, TONE_DB_DOWN, TONE_DB_UP) * heldGain(std::max(-1.0f, std::min(1.0f, 0.5f * octaves)), TUNE_DB_DOWN, TUNE_DB_UP);
	}
	static constexpr float TONE_BAND = 0.5f, TONE_AIR = 2.5f;   // octaves the band moves, and of gain on the air, at full
	static constexpr float TONE_DB_DOWN = 2.9f, TONE_DB_UP = -5.5f, TUNE_DB_DOWN = 7.0f, TUNE_DB_UP = -4.0f;

	void hit(float v) {
		velocity = v;
		burstsLeft = std::max(1, std::min(MAX_PEOPLE, crowd.people));
		// More than the designed four come closer together, or sixteen would be a drum roll
		const float closer = (burstsLeft > DESIGNED_BURSTS) ? std::sqrt(float(DESIGNED_BURSTS) / float(burstsLeft)) : 1.0f;
		together = (burstsLeft > DESIGNED_BURSTS) ? std::pow(float(DESIGNED_BURSTS) / float(burstsLeft), 0.33f) : 1.0f;
		gap = std::max(1L, long(crowd.spread * closer * rate));
		dip = (burstsLeft > 1) ? DIP : 0.0f;
		nextBurst = 0;
		const float lasts = TAIL_T60 * decay * 1.3f;
		silentAfter = gap * burstsLeft + long(lasts * rate);
		sounding = true;
	}

	/// An accent that comes a sample or two after its trigger. It only raises its own clap, and never above what the
	/// accent would have given in time: raising what still sounds from before piled up without end in fast rolls.
	void raiseVelocity(float v) {
		if (!sounding || v <= velocity + metal::RAISE_STEP) return;
		const float g = v / velocity;
		if (burstsLeft > 0) burst = std::min(burst * g, v);
		else {
			body = std::min(body * g, v);
			tail = std::max(tail, std::min(tail * g, v * TAIL_LEVEL));
		}
		velocity = v;
	}

	void scale(float g) {
		burst *= g;
		body *= g;
		tail *= g;
	}

	void clear() {
		burst = body = tail = 0.0f;
		burstsLeft = 0;
		sounding = false;
	}

	inline float process() {
		if (burstsLeft > 0 && nextBurst-- <= 0) {
			nextBurst = gap - 1;
			if (--burstsLeft > 0) burst = velocity;
			else {
				burst = 0.0f;
				body = velocity;
				tail = std::max(tail, velocity * TAIL_LEVEL);
			}
		}
		float envelope = std::max(body, tail);
		if (burstsLeft == 0) {
			envelope *= 1.0f - dip;
			dip *= dipFall;
		}
		envelope = std::max(envelope, burst);
		burst *= burstFall;
		body *= bodyFall;
		tail *= tailFall;
		const float x = noise.next() * noiseScale;
		const float y = lowCut.process((band.process(x) + airLevel * air.process(x)) * envelope);
		if (--silentAfter <= 0) clear();
		return y * level * together * GAIN;
	}
};

// --------------------------------------------------------------------------------------------------- hands

struct Hands {
	// The four resonators of a pair: the hollow between the palms, the palms (two), the fingers
	static constexpr float PULSE_SEC = 0.00019f;
	static constexpr float RING_SEC = 0.03f;             // a pair's resonators are silent after this, at tune 1
	static constexpr float SKIN_T60 = 0.022f, SKIN_LEVEL = 0.714f;      // noise of each pair, in the colour of the body
	static constexpr float SLAP_T60 = 0.009f, SLAP_LEVEL = 1.19f;       // noise of each pair, 3.2 to 10 kHz
	static constexpr float BODY_T60 = 0.25f, BODY_LEVEL = 0.62f, BODY_RISE_SEC = 0.0015f;
	static constexpr float TAIL_T60 = 0.6f, TAIL_LEVEL = 0.07f;
	static constexpr float COLOUR_LOW_HZ = 420.0f, COLOUR_HIGH_HZ = 2500.0f, FINGER_HZ = 4700.0f, FINGER_LEVEL = 0.42f;
	static constexpr float SLAP_LOW_HZ = 3200.0f, SLAP_HIGH_HZ = 10000.0f;
	static constexpr float LATEST = 3.0f;                // no pair comes later than this many spreads
	static constexpr float ACCENT_SLAP = 0.8f;           // an accent's slap is louder by this much, besides its velocity
	static constexpr float GAIN = 2.639f / PLAIN_VELOCITY;
	static constexpr float TONE_TOP = 0.6f, TONE_SLAP = 1.7f;   // octaves the colour's top moves, and of gain on the slap
	static constexpr float TONE_TILT = 0.5f;             // the resonators tilt by this x 6 dB per octave, around 1.5 kHz
	static constexpr float TONE_DB_DOWN = 0.5f, TONE_DB_UP = 0.0f, TUNE_DB_DOWN = 3.5f, TUNE_DB_UP = -2.4f;

	struct Pair {
		float_4 b0 = 0.0f, a1 = 0.0f, a2 = 0.0f, s1 = 0.0f, s2 = 0.0f;
		float_4 drive = 0.0f;   // what the pulse is multiplied by: the resonators' gains, its level and velocity
		float level = 0.0f;
		long wait = -1;       // samples until it claps; -1: it does not
		int pulse = 0, pulseLength = 0;
		long ring = 0;        // samples left of its resonators
	};

	WhiteNoise noise;
	Pair pairs[MAX_PEOPLE];
	rack::dsp::BiquadFilter colourLow, colourHigh, finger, slapLow, slapHigh, lowCut;
	float rate = 48000.0f, noiseScale = 1.0f, tune = 1.0f, decay = 1.0f, tone = 0.0f, toneSlap = 1.0f, level = 1.0f;
	// The noise envelopes, as power, so the pairs add up as separate noises do
	float skin = 0.0f, slap = 0.0f, body = 0.0f, tail = 0.0f;
	float skinFall = 0.0f, slapFall = 0.0f, bodyFall = 0.0f, tailFall = 0.0f, bodyRise = 0.0f, bodyGain = 0.0f;
	float velocity = 0.0f, bright = 1.0f;
	float clapped = 0.0f;   // how much of this hit has clapped, as the pairs' share of its power: 0 to 1
	long tailWait = -1, silentAfter = 0;
	Crowd crowd;
	bool sounding = false;

	static float powerFall(float t60, float rate) {
		const float f = t60ToMultiplier(t60, rate);
		return f * f;
	}

	void setSampleRate(float r) {
		rate = r;
		noiseScale = UNIFORM_TO_RMS * std::sqrt(rate / NOISE_RATE);
		skinFall = powerFall(SKIN_T60, rate);
		slapFall = powerFall(SLAP_T60, rate);
		bodyRise = 1.0f - std::exp(-1.0f / (BODY_RISE_SEC * rate));
		applyFilters();
		applyDecay();
	}

	void setTuneDecay(float t, float d) {
		if (d != decay) {
			// As Machine's: only the tail after the last pair follows the decay
			if (sounding && decay > 0.0f) {
				long pending = tailWait;
				for (const Pair& p : pairs) pending = std::max(pending, p.wait);
				if (silentAfter > pending) silentAfter = pending + long(double(silentAfter - pending) * double(d) / double(decay));
			}
			decay = d;
			applyDecay();
		}
		if (t != tune) { tune = t; applyFilters(); }
	}

	void setTone(float t) {
		if (t != tone) { tone = t; applyFilters(); }
	}

	void applyDecay() {
		bodyFall = powerFall(BODY_T60 * decay, rate);
		tailFall = powerFall(TAIL_T60 * decay, rate);
	}

	/// The noise. The resonators take Tune and Tone as each pair claps.
	void applyFilters() {
		const float shift = std::sqrt(tune);   // the noise follows the size of the hands half the way
		setFilter(colourLow, rack::dsp::BiquadFilter::HIGHPASS, COLOUR_LOW_HZ * shift, 0.707f, rate);
		setFilter(colourHigh, rack::dsp::BiquadFilter::LOWPASS, COLOUR_HIGH_HZ * shift * std::pow(2.0f, TONE_TOP * tone), 0.707f, rate);
		setFilter(finger, rack::dsp::BiquadFilter::BANDPASS, FINGER_HZ, 1.5f, rate);
		setFilter(slapLow, rack::dsp::BiquadFilter::HIGHPASS, SLAP_LOW_HZ, 0.707f, rate);
		setFilter(slapHigh, rack::dsp::BiquadFilter::LOWPASS, SLAP_HIGH_HZ, 0.707f, rate);
		setFilter(lowCut, rack::dsp::BiquadFilter::HIGHPASS, LOW_CUT_HZ * std::min(1.0f, tune), 0.707f, rate);
		toneSlap = std::pow(2.0f, TONE_SLAP * tone);
		level = heldGain(tone, TONE_DB_DOWN, TONE_DB_UP) * heldGain(std::max(-1.0f, std::min(1.0f, 0.5f * std::log2(tune))), TUNE_DB_DOWN, TUNE_DB_UP);
	}

	float between(float low, float high) {
		return low + (high - low) * (0.5f + 0.5f * noise.next());
	}

	void hit(float v) {
		velocity = v;
		setBright();
		clapped = 0.0f;
		const int people = std::max(1, std::min(MAX_PEOPLE, crowd.people));
		// When: half a bell curve, so most clap together and a few are late
		float when[MAX_PEOPLE], first = float(LATEST), power = 0.0f, mean = 0.0f;
		for (int p = 0; p < people; p++) {
			const float u = between(1e-6f, 1.0f), w = between(0.0f, 1.0f);
			when[p] = std::min(float(LATEST), std::fabs(std::sqrt(-2.0f * std::log(std::max(u, 1e-6f))) * std::cos(2.0f * PI_F * w)));
			first = std::min(first, when[p]);
			pairs[p].level = between(0.55f, 1.0f);
			power += pairs[p].level * pairs[p].level;
		}
		for (int p = 0; p < MAX_PEOPLE; p++) {
			pairs[p].wait = (p < people) ? long((when[p] - first) * crowd.spread * rate) : -1;
			if (p < people) {
				pairs[p].level /= std::sqrt(power);   // as loud together as one alone
				mean += float(pairs[p].wait) / float(people);
			}
		}
		tailWait = long(mean);
		const float lasts = TAIL_T60 * decay * 1.3f;
		silentAfter = long((LATEST * crowd.spread + lasts) * rate);
		sounding = true;
	}

	/// A late accent, as on Machine. The pairs that have clapped get the rest of their pulse and their noise louder; the
	/// others clap with the new velocity.
	void raiseVelocity(float v) {
		if (!sounding || v <= velocity + metal::RAISE_STEP) return;
		const float g = v / velocity, more = clapped * (v * v - velocity * velocity);
		for (Pair& p : pairs) if (p.pulse > 0) p.drive *= g;
		skin += more;
		slap += more;
		body += more;
		velocity = v;
		setBright();
	}

	void setBright() {
		bright = 1.0f + ACCENT_SLAP * std::max(0.0f, (velocity - PLAIN_VELOCITY) / (1.0f - PLAIN_VELOCITY));
	}

	/// One pair of hands claps
	void clapNow(Pair& p) {
		const float size = tune * std::pow(2.0f, between(-0.25f, 0.25f));
		const float hz[4] = {620.0f * size * std::pow(2.0f, between(-0.3f, 0.3f)), 1550.0f * size * std::pow(2.0f, between(-0.2f, 0.2f)),
			2550.0f * size * std::pow(2.0f, between(-0.15f, 0.15f)), 4500.0f * std::sqrt(tune) * std::pow(2.0f, between(-0.2f, 0.2f))};
		const float q[4] = {3.2f, 6.0f * between(0.8f, 1.3f), 4.0f, 2.5f};
		const float gain[4] = {6.90f, 8.21f, 4.29f, 2.29f};
		const float sign = (noise.next() < 0.0f) ? -1.0f : 1.0f;
		float_4 gains(0.0f);
		for (int k = 0; k < 4; k++) {
			const float relative = std::min(hz[k] / rate, TOP_LIMIT);
			const float w = 2.0f * PI_F * relative, alpha = std::sin(w) / (2.0f * q[k]), norm = 1.0f / (1.0f + alpha);
			p.b0[k] = alpha * norm;
			p.a1[k] = -2.0f * std::cos(w) * norm;
			p.a2[k] = (1.0f - alpha) * norm;
			gains[k] = gain[k] * std::pow(hz[k] / (1550.0f * tune), TONE_TILT * tone);
		}
		p.drive = gains * float_4(sign * p.level * velocity) * p.b0;
		p.pulseLength = std::max(2, int(PULSE_SEC * between(0.8f, 1.3f) * rate));
		p.pulse = p.pulseLength;
		p.ring = long(RING_SEC * std::max(1.0f, 1.0f / tune) * rate);
		const float share = p.level * p.level, power = share * velocity * velocity;
		clapped += share;
		skin += power;
		slap += power;
		body += power;
	}

	/// Turn what sounds by g (for BlendVoice: a hit during a choke)
	void scale(float g) {
		for (Pair& p : pairs) { p.s1 *= g; p.s2 *= g; p.drive *= g; }
		const float power = g * g;
		skin *= power;
		slap *= power;
		body *= power;
		tail *= power;
	}

	void clear() {
		for (Pair& p : pairs) { p.s1 = p.s2 = float_4(0.0f); p.wait = -1; p.pulse = 0; p.ring = 0; }
		skin = slap = body = tail = bodyGain = 0.0f;
		tailWait = -1;
		sounding = false;
	}

	inline float process() {
		float_4 sum(0.0f);
		bool ringing = false;
		for (Pair& p : pairs) {
			if (p.wait >= 0 && p.wait-- == 0) clapNow(p);
			if (p.ring <= 0) continue;
			ringing = true;
			float x = 0.0f;
			if (p.pulse > 0) {
				x = std::sin(PI_F * (float(p.pulseLength - p.pulse) + 0.5f) / float(p.pulseLength));
				p.pulse--;
			}
			const float_4 in = p.drive * float_4(x);
			const float_4 y = in + p.s1;
			p.s1 = p.s2 - p.a1 * y;
			p.s2 = -in - p.a2 * y;
			sum += y;
			if (--p.ring == 0) p.s1 = p.s2 = float_4(0.0f);
		}
		if (tailWait >= 0 && tailWait-- == 0) {
			const float t = velocity * TAIL_LEVEL;
			tail = std::max(tail, t * t);
		}
		bodyGain += (std::sqrt(body) - bodyGain) * bodyRise;
		const float x = noise.next() * noiseScale * (SKIN_LEVEL * std::sqrt(skin) + BODY_LEVEL * bodyGain + std::sqrt(tail));
		float out = colourHigh.process(colourLow.process(x)) + FINGER_LEVEL * finger.process(x);
		out += slapHigh.process(slapLow.process(noise.next() * noiseScale * SLAP_LEVEL * toneSlap * bright * std::sqrt(slap)));
		out += sum[0] + sum[1] + sum[2] + sum[3];
		skin *= skinFall;
		slap *= slapFall;
		body *= bodyFall;
		tail *= tailFall;
		out = lowCut.process(out);
		// Tuned far down the pairs can ring longer than the noise
		if (--silentAfter <= 0 && !ringing) clear();
		return out * level * GAIN;
	}
};

/// A voice, ready to play. Two seeds: two claps hit by the same trigger must not make the same noise.
struct Voice : metal::BlendVoice<Machine, Hands> {
	void init(float rate, uint32_t seedA, uint32_t seedB) {
		*this = Voice();
		a.noise.seed(seedA);
		b.noise.seed(seedB);
		setSampleRate(rate);
	}

	void setCrowd(const Crowd& c) {
		a.crowd = c;
		b.crowd = c;
	}
};

}