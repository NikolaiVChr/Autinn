#pragma once
#include "Autinn-dsp.hpp"
#include "Autinn-resampler.hpp"
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdint>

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
 * Metal: the sound engines of the cymbal and rim drums. Two engines per drum, blended with an equal-power knob:
 *
 *  - MachineVoice: six square oscillators at a fixed inharmonic set of frequencies, multiplied, then three bands
 *    (band-pass into high-pass), each with its own decay. The classic drum machine metal.
 *  - ModalVoice: a bank of up to MAX_MODES resonators, each with its own decay, struck by a short noise burst (or a
 *    pulse, on the rims). It was made for the cymbals too, but there it was a bell. Plus a "bloom" (noise fed to the
 *    upper resonators after the strike, as the energy of a real cymbal spreads upwards), a filtered noise layer for
 *    density, and a stick tick.
 *    Soft hits are darker.
 *  - MetalNetwork: a feedback delay network, for the dense metal of a cymbal. It is the acoustic side of
 *    Clash and Cruise (NetworkEngine).
 *
 * After the blend, per voice: CHOKE (a fast fade, as a hand on the cymbal), DRIVE (an anti-aliased tanh) and a soft
 * limiter that keeps the output within +-5 V. BlendVoice holds them, and is what a module plays: CymbalVoice
 * (machine and network) and RimVoice (machine and modal rim).
 *
 * Everything is set in Hz and seconds, so it sounds the same at every sample rate. Noise has to be scaled two ways
 * for that: noise heard directly keeps its level per Hz (times sqrt(sr / 44.1 kHz), as in Stomp and Punch), while
 * noise that drives a resonator is scaled the other way (times sqrt(44.1 kHz / sr)), because a resonator sums one
 * input sample per output sample, so at twice the rate it collects twice the noise power over the same time.
 */
namespace metal {

using rack::simd::float_4;

static constexpr float PI_F = 3.14159265358979f;
static constexpr float LN_1000 = 6.907755279f;      // a T60 is the time it takes to fall by 1000, or 60 dB
static constexpr float REFERENCE_RATE = 44100.0f;   // the noise levels below are set for this rate
static constexpr int MAX_MODES = 100;               // resonators per voice; a multiple of 4
static constexpr int MODE_GROUPS = MAX_MODES / 4;
static constexpr float NYQUIST_FADE_START = 0.40f;  // resonators fade out from here to NYQUIST_FADE_END of the rate,
static constexpr float NYQUIST_FADE_END = 0.45f;    // so tuning up never puts one above Nyquist, where it would alias
static constexpr float SILENT_GAIN = 1e-4f;         // an engine blended below this does not run
static constexpr float BLEND_SMOOTHING_SEC = 0.005f;
// Levels, set at REFERENCE_RATE (the scaling in ModalVoice keeps them at every rate). They match the demos
// rendered at 192 kHz that the sound was chosen from.
static constexpr float NOISE_STRIKE_GAIN = 0.1f;    // noise burst into the resonators
static constexpr float PULSE_STRIKE_GAIN = 0.174f;  // pulse into the resonators: its area, not its power, counts
static constexpr float BLOOM_GAIN = 0.004f;         // noise fed to the resonators after the strike
static constexpr float DIRECT_NOISE_GAIN = 0.479f;  // noise heard directly: the residual layer and the tick
// Hits add to the bloom, as rolling on a cymbal builds it up, but only to this (in full hits). Without a limit a
// trigger on every sample charged it without end: 58617 V out in the fuzz test.
static constexpr float BLOOM_MAX_CHARGE = 2.0f;
// The character knobs (bloom, wash, ping) are gains up to this: +18 dB. A 0-to-1 knob with gain = (2 * knob)^3
// gives 1 (as designed) at noon, -18 dB at a quarter, +10.6 dB at three quarters.
static constexpr float MAX_AMOUNT = 8.0f;
// A raised velocity smaller than this is ignored: a CV that creeps up would otherwise work out the strike again on
// every sample (a pow per resonator).
static constexpr float RAISE_STEP = 0.01f;

inline float t60ToMultiplier(float t60, float sampleRate) {
	return std::exp(-LN_1000 / (t60 * sampleRate));
}

// ---------------------------------------------------------------------------------------------------- machine

/// How far TONE and TUNE reach, and what they do to the level.
struct ToneRange {
	float down, up;           // octaves, fully anti-clockwise and fully clockwise
	float stripes;            // how far the ringing goes along, of that: 0 stays and is only tilted (acoustic side)
	float tiltDown, tiltUp;   // how much the ringing is tilted at full, x 6 dB per octave
	float gainDown, gainUp;   // dB at full
};
struct TuneRange {
	float bands;              // octaves the bands move per octave (machine side; the acoustic's always follow)
	float top;                // octaves up, at most, and ever slower towards it. 0: as far as it goes
	float gainDown, gainUp;   // dB at two octaves down, and at the top
};
static constexpr ToneRange TONE_OCTAVE = {1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f};
static constexpr TuneRange TUNE_PLAIN = {0.0f, 0.0f, 0.0f, 0.0f};

inline float dBToGain(float dB) {
	return std::pow(10.0f, dB / 20.0f);
}
inline float toneGainFor(const ToneRange& r, float tone) {
	return dBToGain(tone < 0.0f ? -tone * r.gainDown : tone * r.gainUp);
}
/// Octaves of Tune as the bands take them: up, they ease off towards the top.
inline float tunedOctaves(const TuneRange& r, float octaves) {
	return (octaves > 0.0f && r.top > 0.0f) ? r.top * (1.0f - std::exp(-octaves / r.top)) : octaves;
}
inline float tuneGainFor(const TuneRange& r, float octaves) {
	if (octaves > 0.0f) return r.top > 0.0f ? dBToGain(r.gainUp * tunedOctaves(r, octaves) / r.top) : 1.0f;
	return dBToGain(r.gainDown * std::min(1.0f, -0.5f * octaves));
}

struct MachineSpec {
	float oscillatorHz[6];
	struct Band { float hz, q, t60, level; } bands[3];
	float outputGain;
	float noiseLevel;      // white noise added to the oscillators, ahead of the bands
	float hitGain, hitT60; // at the hit it is louder by this much of its own level; s: fading over this
	ToneRange tone;
	TuneRange tuning;
};

/**
 * Six square oscillators, multiplied, through three bands, each with its own fall: the classic drum machine cymbal,
 * where they are only added.
 *
 * Added, the six give few tones, and it was a bell: on the crash one tone had 12 % of the sound and the 14 strongest
 * 66 %. Multiplied (the first, fourth and sixth with each other, the second, third and fifth, and the two products
 * added) every sum and difference of their harmonics is a tone too: 5 % and 31 %. With the brighter bands and the
 * noise chosen by ear for the crash, 2 % and 14 %, as its acoustic side (3 % and 13 %).
 *
 * The squares are band-limited with Rack's MinBlep, run at 2x and decimated. A naive square jumps between two
 * samples, and that jump has harmonics far above Nyquist, which fold back as aliasing. At each edge MinBlep adds
 * the difference between a smooth step and the jump, placed at the edge's exact position between samples.
 *
 * 16 zero crossings and 32x: the size Oxcart and Fundamental's VCO use, and the only one that builds for
 * MetaModule. Its SDK has no minBlepImpulse(), only tables for a few sizes, and it plays <16, 32, float> with a
 * table of 4 zero crossings (to save CPU there).
 *
 * Aliasing re the squares (crash set), up to 90 % of Nyquist, at 2x:
 *                                     44.1 kHz   48 kHz   48 kHz tune x4   96 kHz tune x4
 *   Rack's MinBlep (desktop, 16)         -68.1    -76.5            -72.5            -76.8
 *   MetaModule's (4 zero crossings)      -66.3    -71.3            -65.5            -69.1
 *   (no correction at all: -30 dB at 48 kHz)
 * At 1x MetaModule's falls to -40 dB at 96 kHz, tune x4, and Rack's to -65, which is why it is 2x at every rate.
 * The windowed-sinc step table used before measured the same as Rack's within 1 dB at 2x; Rack's has no delay.
 * Multiplied, with Rack's: -67 to -76 dB at 44.1 to 96 kHz, tune x1 and x4; up to 16 kHz -72 dB or better.
 */
struct MachineVoice {
	static constexpr int DECIMATOR_QUALITY = 32;     // as Excavi: flat to 18 kHz, 4 samples of latency at 48 kHz
	static constexpr float DECIMATOR_CUTOFF = 0.95f;
	static constexpr int OVERSAMPLE = 2;
	static constexpr int BLEP_ZERO_CROSSINGS = 16;  // see above: no other size builds for MetaModule
	static constexpr int BLEP_OVERSAMPLE = 32;
	static constexpr float PRODUCT_LEVEL = 0.4f;    // about the power of the six added, over six
	static constexpr float REFERENCE_NOISE_RATE = 48000.0f;   // noiseLevel is set at this rate

	const MachineSpec* spec = nullptr;
	float sampleRate = 48000.0f;
	float phase[6] = {};
	float dt[6] = {};
	rack::dsp::MinBlepGenerator<BLEP_ZERO_CROSSINGS, BLEP_OVERSAMPLE, float> blep;   // one for all six: they add up
	FastDecimator<OVERSAMPLE, DECIMATOR_QUALITY> decimator {DECIMATOR_CUTOFF};
	rack::dsp::BiquadFilter bandPass[3], highPass[3];
	float envelope[3] = {};
	float envelopeMultiplier[3] = {};
	float hitEnvelope = 0.0f, hitFall = 0.0f;
	float square[6] = {};       // each square now, +-1
	WhiteNoise noise;
	float noiseScale = 1.0f;    // noise power per Hz the same at every rate
	float tune = 1.0f, decay = 1.0f, tone = 0.0f, toneGain = 1.0f;
	bool sounding = false;

	void init(const MachineSpec* s, float rate, uint32_t seed) {
		spec = s;
		noise.seed(seed);
		for (int i = 0; i < 6; i++) {
			phase[i] = 0.5f * (noise.next() + 1.0f);   // free-running oscillators: any start
			square[i] = (phase[i] < 0.5f) ? 1.0f : -1.0f;
		}
		setSampleRate(rate);
	}

	void setSampleRate(float rate) {
		sampleRate = rate;
		decimator.reset();
		noiseScale = std::sqrt(rate / REFERENCE_NOISE_RATE);
		hitFall = (spec->hitGain > 0.0f) ? t60ToMultiplier(spec->hitT60, rate) : 0.0f;
		setTune(tune);
		setDecay(decay);
		applyTone(tone);
	}

	void setTune(float t) {
		tune = t;
		const float internalRate = sampleRate * float(OVERSAMPLE);
		for (int i = 0; i < 6; i++) dt[i] = spec->oscillatorHz[i] * tune / internalRate;
		if (spec->tuning.bands > 0.0f) applyTone(tone);   // the bands go along
	}

	void setDecay(float d) {
		decay = d;
		for (int b = 0; b < 3; b++) envelopeMultiplier[b] = t60ToMultiplier(spec->bands[b].t60 * decay, sampleRate);
	}

	/// tone moves the bands: +-1 is as far as the spec's ToneRange says. Worked out again only when it changes (three
	/// filters: a module sets it every 33 samples).
	void setTone(float t) {
		if (t != tone) applyTone(t);
	}

	void applyTone(float t) {
		tone = t;
		const float octaves = tone * (tone < 0.0f ? spec->tone.down : spec->tone.up);
		float shift = std::pow(2.0f, octaves);
		toneGain = toneGainFor(spec->tone, tone);
		if (spec->tuning.bands > 0.0f) {
			const float tuned = std::log2(tune);
			shift *= std::pow(2.0f, tunedOctaves(spec->tuning, tuned * spec->tuning.bands));
			toneGain *= tuneGainFor(spec->tuning, tuned);
		}
		for (int b = 0; b < 3; b++) {
			const float hz = std::min(spec->bands[b].hz * shift, NYQUIST_FADE_END * sampleRate);
			bandPass[b].setParameters(rack::dsp::BiquadFilter::BANDPASS, hz / sampleRate, spec->bands[b].q, 1.0f);
			highPass[b].setParameters(rack::dsp::BiquadFilter::HIGHPASS, 0.7f * hz / sampleRate, 0.707f, 1.0f);
		}
	}

	/// As ModalVoice's.
	void setTuneDecay(float t, float d) {
		if (t != tune) setTune(t);
		if (d != decay) setDecay(d);
	}

	void hit(float velocity) {
		// Like the capacitor of an analog envelope: a hit charges it up to the new level, never down, so a soft hit
		// in a loud tail does not cut it off.
		for (int b = 0; b < 3; b++) envelope[b] = std::max(envelope[b], velocity);
		hitEnvelope = 1.0f;
		sounding = true;
	}

	/// A late accent (see ModalVoice::raiseVelocity): as a hit, the envelopes are raised, never lowered.
	void raiseVelocity(float velocity) {
		if (sounding) hit(velocity);
	}

	/// Turn what sounds down by g (a hit during a choke). The bands' filters carry the unscaled squares; the
	/// envelopes after them set the level.
	void scale(float g) {
		for (int b = 0; b < 3; b++) envelope[b] *= g;
	}

	void clear() {
		for (int b = 0; b < 3; b++) { envelope[b] = 0.0f; bandPass[b].reset(); highPass[b].reset(); }
		hitEnvelope = 0.0f;
		for (float& c : blep.buf) c = 0.0f;   // MinBlepGenerator has no reset()
		decimator.reset();
		sounding = false;
	}

	/// The squares multiplied three and three. In each group the tunings lie apart, so no two are near in pitch.
	inline float product() const {
		return square[0] * square[3] * square[5] + square[1] * square[2] * square[4];
	}

	/// One sample of the products at the internal rate, band-limited. A product jumps where one of its squares does, by
	/// as much as the others say at that moment, so edges in the same sample are taken in the order they came.
	inline float oscillators() {
		// When each edge was, as MinBlep wants it, -1 < p <= 0: minus the samples since it, here the phase past it / dt.
		// As Fundamental's VCO, the naive value at the end is taken after the jumps.
		float at[6];
		int which[6];
		int edges = 0;
		for (int i = 0; i < 6; i++) {
			const float before = phase[i];
			phase[i] += dt[i];
			float p;
			if (phase[i] >= 1.0f) {
				phase[i] -= 1.0f;
				p = -phase[i] / dt[i];
			}
			else if (before < 0.5f && phase[i] >= 0.5f) p = -(phase[i] - 0.5f) / dt[i];
			else continue;
			int k = edges++;
			for (; k > 0 && at[k - 1] > p; k--) {
				at[k] = at[k - 1];
				which[k] = which[k - 1];
			}
			at[k] = p;
			which[k] = i;
		}
		for (int k = 0; k < edges; k++) {
			const int i = which[k];
			const float before = product();
			square[i] = (phase[i] < 0.5f) ? 1.0f : -1.0f;
			const float jump = product() - before;
			blep.insertDiscontinuity(at[k], jump);
		}
		return (product() + blep.process()) * PRODUCT_LEVEL;
	}

	inline float process() {
		float in[OVERSAMPLE];
		for (int k = 0; k < OVERSAMPLE; k++) in[k] = oscillators();
		float squares = decimator.process(in);
		if (spec->noiseLevel > 0.0f) squares += spec->noiseLevel * noiseScale * noise.next();
		float out = 0.0f;
		for (int b = 0; b < 3; b++) {
			out += spec->bands[b].level * envelope[b] * highPass[b].process(bandPass[b].process(squares));
			envelope[b] *= envelopeMultiplier[b];
		}
		if (envelope[0] < 1e-5f && envelope[1] < 1e-5f && envelope[2] < 1e-5f) clear();
		if (spec->hitGain > 0.0f) {
			out *= 1.0f + spec->hitGain * hitEnvelope;
			hitEnvelope *= hitFall;
		}
		return out * spec->outputGain * toneGain;
	}
};

// ---------------------------------------------------------------------------------------------------- modal

struct ModalSpec {
	int numModes;                       // the spread modes, at equal density per Hz as on a plate
	float lowHz, highHz;
	float strikeHz, strikeOctaves, strikeFloor;   // where the strike puts its energy: a bump, plus a floor
	float t60At1k, t60Slope;            // t60 = t60At1k * (hz / 1 kHz)^-slope, at most t60At1k
	float burstSec;                     // the strike: a noise burst this long (a harder stick is shorter)
	bool pulseStrike;                   // or a plain pulse of that length, the same every hit
	float bloomLevel, bloomRiseSec, bloomT60, bloomHz, bloomOctaves;
	float residualLevel, residualT60, residualLowHz, residualHighHz;
	float tickLevel, tickT60, tickLowHz, tickHighHz;
	struct Ping { float hz, level, t60; } pings[4];
	int numPings;
	float drive;                        // tanh drive on the output, 0 for none
	float highPassHz;                   // on the output, 0 for none
	float outputGain;
	uint32_t seed;                      // the modes' spread: the same cymbal in every module
	float gateT60;                      // a VCA after the resonators, falling with this T60 from each hit; 0 for none
	float asymmetry;                    // the drive clips one half-wave harder than the other, as one transistor does
	bool drumDecay;                     // DECAY is not the same for every part: see decayOf
};

/// The modes of one drum, worked out once from its spec and shared by every voice.
struct ModalTable {
	int count = 0;
	int firstPing = 0;   // modes from here on are the pings (on the rim: the drum head)
	float hz[MAX_MODES] = {}, t60[MAX_MODES] = {}, strike[MAX_MODES] = {}, bloom[MAX_MODES] = {};
	float longestT60 = 0.0f;

	explicit ModalTable(const ModalSpec& s) {
		WhiteNoise r;
		r.seed(s.seed);
		auto uni = [&r]() { return 0.5f * (r.next() + 1.0f); };
		const float span = (s.highHz - s.lowHz) / float(s.numModes > 0 ? s.numModes : 1);
		for (int k = 0; k < s.numModes && count < MAX_MODES; k++, count++) {
			const float f = s.lowHz + span * (float(k) + 0.5f + 0.9f * (uni() - 0.5f));
			const float o = std::log2(f / s.strikeHz) / s.strikeOctaves;
			hz[count] = f;
			strike[count] = (s.strikeFloor + std::exp(-0.5f * o * o)) * (0.4f + 0.6f * uni());
			const float bo = (s.bloomOctaves > 0.0f) ? std::log2(f / s.bloomHz) / s.bloomOctaves : 0.0f;
			bloom[count] = std::exp(-0.5f * bo * bo) * (0.4f + 0.6f * uni());
			t60[count] = std::min(s.t60At1k, s.t60At1k * std::pow(f / 1000.0f, -s.t60Slope)) * (0.8f + 0.4f * uni());
		}
		firstPing = count;
		for (int p = 0; p < s.numPings && count < MAX_MODES; p++, count++) {
			hz[count] = s.pings[p].hz;
			strike[count] = s.pings[p].level;
			bloom[count] = 0.0f;
			t60[count] = s.pings[p].t60;
		}
		for (int k = 0; k < count; k++) longestT60 = std::max(longestT60, t60[k]);
	}
};

struct ModalVoice {
	// state and coefficients of the resonators, 4 at a time (float_4: SSE in Rack, NEON on MetaModule)
	alignas(16) float re[MAX_MODES] = {};
	alignas(16) float im[MAX_MODES] = {};
	alignas(16) float coefRe[MAX_MODES] = {};
	alignas(16) float coefIm[MAX_MODES] = {};
	alignas(16) float strikeGain[MAX_MODES] = {};
	alignas(16) float bloomGain[MAX_MODES] = {};
	float nyquistFade[MAX_MODES] = {};
	int groups = 0;

	const ModalSpec* spec = nullptr;
	const ModalTable* table = nullptr;
	float sampleRate = 48000.0f;
	float tune = 1.0f, decay = 1.0f, tone = 0.0f;
	// The character knobs, 1 = as the spec: bloom (the crash's build-up), wash (the noise layer: wash on the cymbals,
	// the snare wires on the rim) and ping (the ping modes: the rim's drum head).
	float bloomAmount = 1.0f, washAmount = 1.0f, pingAmount = 1.0f;
	WhiteNoise noise;
	float driveScale = 1.0f, directScale = 1.0f;   // see the note at the top
	float pulseScale = 1.0f;   // a pulse adds up coherently, so its height scales with 1 / rate to keep its area
	rack::dsp::BiquadFilter residualLow, residualHigh, tickLow, tickHigh, outHighPass;
	int burstLength = 1, burstLeft = 0;
	float burstLevel = 0.0f;
	float burstNorm = 1.0f;     // burstLevel per velocity: keeps the strike's strength when TONE changes its length
	float hitVelocity = 0.0f;   // of the last hit, as raised by raiseVelocity()
	float bloomCharge = 0.0f, bloomLevel = 0.0f, bloomRise = 0.0f, bloomFall = 0.0f;
	float residualEnvelope = 0.0f, residualFall = 0.0f;
	float tickEnvelope = 0.0f, tickFall = 0.0f;
	float gate = 0.0f, gateFall = 0.0f;
	long silentAfter = 0;   // samples until every resonator has died away; then the voice stops
	bool sounding = false;

	void init(const ModalSpec* s, const ModalTable* t, float rate, uint32_t seed) {
		spec = s;
		table = t;
		groups = (table->count + 3) / 4;
		noise.seed(seed);
		setSampleRate(rate);
	}

	void setSampleRate(float rate) {
		sampleRate = rate;
		driveScale = std::sqrt(REFERENCE_RATE / rate);
		directScale = std::sqrt(rate / REFERENCE_RATE);
		pulseScale = REFERENCE_RATE / rate;
		auto set = [rate](rack::dsp::BiquadFilter& f, rack::dsp::BiquadFilter::Type type, float hz) {
			f.setParameters(type, std::min(hz, NYQUIST_FADE_END * rate) / rate, 0.707f, 1.0f);
		};
		set(residualLow, rack::dsp::BiquadFilter::HIGHPASS, spec->residualLowHz);
		set(residualHigh, rack::dsp::BiquadFilter::LOWPASS, spec->residualHighHz);
		set(tickLow, rack::dsp::BiquadFilter::HIGHPASS, spec->tickLowHz);
		set(tickHigh, rack::dsp::BiquadFilter::LOWPASS, spec->tickHighHz);
		set(outHighPass, rack::dsp::BiquadFilter::HIGHPASS, spec->highPassHz > 0.0f ? spec->highPassHz : 10.0f);
		bloomRise = std::exp(-1.0f / (std::max(spec->bloomRiseSec, 1e-4f) * rate));
		tickFall = t60ToMultiplier(spec->tickT60, rate);
		applyTuneDecay(tune, decay);
	}

	/**
	 * Tune (a frequency ratio) and decay (a time ratio). They act at once, also on a ringing voice, as the knobs of
	 * Stomp and Punch do: a resonator keeps its state and only turns at another speed, so it bends without a click.
	 * Worked out again only when they change: a trig and an exp per resonator, measured 0.9 us for 96 (the first crash) on
	 * desktop. With a CV that moves all the time, read every 33 samples, that is 28 ns per sample per voice at 48 kHz.
	 */
	void setTuneDecay(float t, float d) {
		if (t != tune || d != decay) applyTuneDecay(t, d);
	}

	void applyTuneDecay(float t, float d) {
		const float before = tailSeconds();
		tune = t;
		decay = d;
		// A ringing hit lasts as much longer, or shorter, as its decay
		if (sounding && before > 0.0f) silentAfter = long(double(silentAfter) * double(tailSeconds()) / double(before));
		for (int k = 0; k < groups * 4; k++) {
			if (k >= table->count) { coefRe[k] = coefIm[k] = 0.0f; nyquistFade[k] = 0.0f; continue; }
			const float hz = table->hz[k] * tune;
			const float relative = hz / sampleRate;
			const float fade = (NYQUIST_FADE_END - relative) / (NYQUIST_FADE_END - NYQUIST_FADE_START);
			const float newFade = std::max(0.0f, std::min(1.0f, fade));
			// A ringing mode tuned up towards Nyquist fades as it would have been struck there, step by step as the
			// tune moves, instead of being cut when it gets past NYQUIST_FADE_END. Tuned back down it stays faded:
			// what is gone is gone.
			if (newFade < nyquistFade[k]) {
				const float g = newFade / nyquistFade[k];
				re[k] *= g;
				im[k] *= g;
			}
			nyquistFade[k] = newFade;
			if (relative >= NYQUIST_FADE_END) {   // would alias: silence it
				coefRe[k] = coefIm[k] = 0.0f;
				re[k] = im[k] = 0.0f;
				continue;
			}
			const float r = t60ToMultiplier(table->t60[k] * decayOf(k), sampleRate);
			const float w = 2.0f * PI_F * relative;
			coefRe[k] = r * std::cos(w);
			coefIm[k] = r * std::sin(w);
		}
		bloomFall = t60ToMultiplier(spec->bloomT60 * decay, sampleRate);
		residualFall = t60ToMultiplier(spec->residualT60 * residualDecay(), sampleRate);
		// The gate is how a gated sound ends, so it follows decay too (on the machine rim, decay is its gate length).
		gateFall = (spec->gateT60 > 0.0f) ? t60ToMultiplier(spec->gateT60 * decay, sampleRate) : 1.0f;
	}

	/**
	 * DECAY for resonator k. On Edgy's acoustic side it is not one thing. Up from 1x only the snare wires ring on: the
	 * head stays as it is, as four steady tones that ring for long sound like a synth, and the hoop gets a little
	 * shorter. Down, the head and the hoop get shorter and the wires stay.
	 */
	float decayOf(int k) const {
		if (!spec->drumDecay || decay <= 1.0f) return decay;
		return (k < table->firstPing) ? 1.0f / std::sqrt(decay) : 1.0f;
	}

	/// The same for the noise layer, the wires
	float residualDecay() const {
		return spec->drumDecay ? std::max(1.0f, decay) : 1.0f;
	}

	/// How long the longest part rings: the longest resonator, the bloom feeding the resonators (its own decay, then
	/// their ring), or the noise layer.
	float tailSeconds() const {
		const float bloomLasts = (spec->bloomLevel > 0.0f) ? spec->bloomT60 * decay + table->longestT60 * decay : 0.0f;
		return std::max(std::max(table->longestT60 * decay, bloomLasts), spec->residualT60 * residualDecay());
	}

	/**
	 * The character knobs, as gains: 0 to MAX_AMOUNT, 1 = as the spec. Bloom and wash act at once, ping at the next
	 * hit. They need the range: measured at 48 kHz (the crash as it was then, resonators), what each one adds is well
	 * under the whole sound, so 0 to 2 was barely heard (re the whole, in the first 200 ms, 60 ms for the rim, and
	 * 0.5 to 1 s later):
	 *   crash bloom -12 / -1 dB, crash wash -12 / -19, rim wires (wash) -4, rim body (ping) -3.
	 */
	void setAmounts(float bloom, float wash, float ping) {
		bloomAmount = clampAmount(bloom);
		washAmount = clampAmount(wash);
		pingAmount = clampAmount(ping);
	}

	static float clampAmount(float x) {
		return (x < 0.0f) ? 0.0f : (x > MAX_AMOUNT ? MAX_AMOUNT : x);
	}

	/// tone tilts the strike: +1 is brighter (and a harder, shorter burst), -1 darker
	void setTone(float t) { tone = t; }

	/**
	 * The strike's gain per resonator for this velocity. Soft hits are darker, as on a real cymbal: the strike's
	 * spectrum tilts down as the velocity drops; TONE tilts it too. The tilt only colours: the strike gains are scaled
	 * back to the energy they have untilted, so the level follows the velocity alone. Without that the tilt, which
	 * pivots at 2 kHz, lifted the low modes of soft hits: on the modal rim (body at 185 to 490 Hz) a hit at velocity
	 * 0.25 came out as loud as one at 1.
	 */
	void setStrike(float velocity) {
		const float tilt = 0.9f * (1.0f - velocity) - 0.8f * tone;
		float untilted = 0.0f, tilted = 0.0f;
		for (int k = 0; k < groups * 4; k++) {
			if (k >= table->count) { strikeGain[k] = bloomGain[k] = 0.0f; continue; }
			const float base = table->strike[k] * nyquistFade[k];
			const float g = base * std::pow(table->hz[k] * tune / 2000.0f, -tilt);
			untilted += base * base;
			tilted += g * g;
			strikeGain[k] = g;
			bloomGain[k] = table->bloom[k] * nyquistFade[k];
		}
		const float energy = (tilted > 0.0f) ? std::sqrt(untilted / tilted) : 0.0f;
		for (int k = 0; k < table->count; k++) {
			const float amount = (k >= table->firstPing) ? pingAmount : 1.0f;
			strikeGain[k] *= energy * amount;
		}
	}

	void hit(float velocity) {
		hitVelocity = velocity;
		setStrike(velocity);
		// TONE also shortens the burst (a harder, brighter strike) or lengthens it. Its level is set so the strike has
		// the same strength as at TONE 0 whatever its length (in whole samples, as used): a noise burst the same
		// energy (amplitude by the square root of the length ratio), a pulse the same area (by the length ratio).
		const float wantedLength = spec->burstSec * sampleRate;
		const int designedLength = std::max(1, int(wantedLength));
		burstLength = std::max(1, int(wantedLength * std::pow(2.0f, -tone)));
		const float lengthRatio = float(designedLength) / float(burstLength);
		burstNorm = spec->pulseStrike ? lengthRatio : std::sqrt(lengthRatio);
		burstLeft = burstLength;
		burstLevel = velocity * burstNorm;
		bloomCharge = std::min(bloomCharge + velocity, BLOOM_MAX_CHARGE);
		residualEnvelope = std::max(residualEnvelope, velocity);
		tickEnvelope = velocity;
		gate = 1.0f;
		silentAfter = long(tailSeconds() * 1.5f * sampleRate) + burstLength;
		sounding = true;
	}

	/**
	 * The hit turns out harder than it was struck: an accent that comes a sample or two after its trigger (every
	 * cable in Rack delays a sample). What has not been played of the strike plays at the new velocity, with its
	 * colour; the noise layers and the bloom are raised. A strike already over stays as it was: it lasts 0.25 to
	 * 2.2 ms, so an accent should come with its trigger.
	 */
	void raiseVelocity(float velocity) {
		if (!sounding || velocity <= hitVelocity + RAISE_STEP) return;
		if (burstLeft > 0) {
			setStrike(velocity);
			burstLevel = velocity * burstNorm;
		}
		bloomCharge = std::min(bloomCharge + (velocity - hitVelocity), BLOOM_MAX_CHARGE);
		residualEnvelope = std::max(residualEnvelope, velocity);
		tickEnvelope = std::max(tickEnvelope, velocity);
		hitVelocity = velocity;
	}

	/// Turn what sounds down by g (a hit during a choke): the resonators and the noise envelopes. The filters of the
	/// noise layers hold a few samples of unscaled noise; that much is not heard.
	void scale(float g) {
		for (int k = 0; k < MAX_MODES; k++) { re[k] *= g; im[k] *= g; }
		bloomCharge *= g;
		bloomLevel *= g;
		residualEnvelope *= g;
		tickEnvelope *= g;   // (not the gate: it multiplies the resonators, which are scaled already)
	}

	void clear() {
		for (int k = 0; k < MAX_MODES; k++) re[k] = im[k] = 0.0f;
		burstLeft = 0;
		bloomCharge = bloomLevel = residualEnvelope = tickEnvelope = 0.0f;
		residualLow.reset(); residualHigh.reset(); tickLow.reset(); tickHigh.reset(); outHighPass.reset();
		sounding = false;
	}

	inline float process() {
		// the strike: a raised-cosine burst of noise, or a pulse
		float strike = 0.0f;
		if (burstLeft > 0) {
			const float shape = 0.5f - 0.5f * std::cos(2.0f * PI_F * float(burstLength - burstLeft) / float(burstLength));
			const float source = spec->pulseStrike ? PULSE_STRIKE_GAIN * pulseScale : NOISE_STRIKE_GAIN * driveScale * noise.next();
			strike = source * shape * burstLevel;
			burstLeft--;
		}
		// the bloom: rises over bloomRiseSec, falls with bloomT60 (two one-poles)
		bloomLevel = bloomLevel * bloomRise + bloomCharge * (1.0f - bloomRise);
		bloomCharge *= bloomFall;
		const float feed = (spec->bloomLevel > 0.0f) ? noise.next() * spec->bloomLevel * bloomAmount * bloomLevel * BLOOM_GAIN * driveScale : 0.0f;

		const float_4 strike4(strike), feed4(feed);
		float_4 sum(0.0f);
		for (int g = 0; g < groups; g++) {
			const int k = 4 * g;
			const float_4 a = float_4::load(&re[k]), b = float_4::load(&im[k]);
			const float_4 cr = float_4::load(&coefRe[k]), ci = float_4::load(&coefIm[k]);
			float_4 newRe = a * cr - b * ci + strike4 * float_4::load(&strikeGain[k]) + feed4 * float_4::load(&bloomGain[k]);
			float_4 newIm = a * ci + b * cr;   // not const: Rack's store() is not marked const
			newRe.store(&re[k]);
			newIm.store(&im[k]);
			sum += newIm;
		}
		float out = sum[0] + sum[1] + sum[2] + sum[3];
		if (spec->gateT60 > 0.0f) {
			out *= gate;
			gate *= gateFall;
		}

		if (spec->residualLevel > 0.0f) {
			out += residualHigh.process(residualLow.process(noise.next())) * spec->residualLevel * washAmount * residualEnvelope * directScale * DIRECT_NOISE_GAIN;
			residualEnvelope *= residualFall;
		}
		if (spec->tickLevel > 0.0f) {
			out += tickHigh.process(tickLow.process(noise.next())) * spec->tickLevel * tickEnvelope * directScale * DIRECT_NOISE_GAIN;
			tickEnvelope *= tickFall;
		}
		if (spec->drive > 0.0f) {
			// tanh around an offset point, minus the offset's own value: one half-wave clips harder (the high-pass after
			// takes out the DC this leaves). With asymmetry 0 it is a plain tanh.
			const float a = spec->asymmetry;
			out = (tanh_fast_high(spec->drive * out + a) - tanh_fast_high(a)) / spec->drive;
		}
		if (spec->highPassHz > 0.0f) out = outHighPass.process(out);

		if (--silentAfter <= 0) clear();
		return out * spec->outputGain;
	}
};

// ---------------------------------------------------------------------------------------------------- network

static constexpr int NETWORK_LINES = 8;
static constexpr int NETWORK_RINGS = 10;

/// One stripe of the ringing: a window on the network.
struct Ring {
	float hz, widthHz, gain;
};

/// The delay network's design: see MetalNetwork.
struct NetworkSpec {
	float lengths[NETWORK_LINES];   // the delay lines, in samples at NETWORK_RATE and at Tune 0
	float t60;               // s: how long the network rings (DECAY scales it)
	float lowHz, highHz;     // the band the wash is heard in (TONE moves it, an octave each way)
	float strikeLevel;       // the noise at a hit, into the network: loud at once, as a real crash is from its first
	float strikeT60;         // millisecond; s: it fades out over this. (A 2 ms burst stood out as a click and hit the
	                         // limiter; a separate stick sound, of noise, a pulse, wood or a tink, did not sound right.)
	float bloomLevel;        // noise fed after the hit (BLOOM scales it)
	float bloomRiseSec, bloomT60;
	float direct;            // the excitation heard directly, besides the network: it covers the first ms, before
	                         // the shortest line has sounded
	float hitWash, hitRing;  // at the hit the wash and the ringing are louder by this much of their own level (PING
	float hitT60;            // scales it on Cruise); s: fading over this
	Ring ring[NETWORK_RINGS];// the ringing: see MetalNetwork
	float ringPickup[NETWORK_LINES];   // a gain per line: how the ringing hears the network, from Tune 0 and up
	float ringPickupDown[NETWORK_LINES];   // and tuned down PICKUP_CHANGE or more
	float ringPower;         // the ringing's power re the wash's, or as the ear weighs it, for WASH to keep the level with
	float plainVelocity;     // a hit above this is an accent: at velocity 1 the strike's treble, from BRIGHT_HZ up, is
	float accentBright;      // louder by this much of its own level, on top of the velocity
	float outputGain;
	ToneRange tone;
	TuneRange tuning;
	struct Loose { float lowHz, highHz, t60, level; } loose;   // the noise LOOSE adds from noon up, 0 level for none
	float narrow;            // the stripes' width with LOOSE fully down, of the designed
	float stroke;            // > 0: ping is the stroke, ATTACK on Shut (see setStroke), and this is its T60, s. 0: it scales hitWash and hitRing
};

static constexpr float NETWORK_RATE = 48000.0f;   // the lengths are in samples at this rate
static constexpr float NETWORK_UP = 2.0f;         // Tune moves the network this far up (an octave: above it most of
static constexpr float NETWORK_DOWN = 0.25f;      // the band would be past hearing), and this far down (two octaves)

/**
 * A crash's metal: eight delay lines that feed each other (a feedback delay network, mixed by an 8 x 8 Hadamard,
 * which keeps the energy). Together they ring as about 0.17 resonances per Hz: some 2000 sharp lines between 2 and
 * 16 kHz, each ringing as long as the whole. That is what a real crash has and a resonator bank cannot afford.
 * A noise burst strikes it and a bloom of noise keeps feeding it.
 *
 * It is heard twice:
 *  - the wash: everything in one wide band, louder at the hit (hitWash). That is the hit and the tail;
 *  - the ringing: ten narrow windows (band-passes) on the same network. A real crash has stripes of tones that stand
 *    out and ring from the hit through the tail. Each holds many close tones that beat against each other,
 *    where a bell has one pure tone; a window on the network gives just that, and its tones fade with the tail.
 *    The ringing hears the lines with signs of its own (ringPickup), found by trying all 128 with each window moved
 *    up to 100 Hz: the strongest tone of a stripe then holds 5 to 8 % of it. With the wash's signs it was 11 to 27 %,
 *    and one tone at 4163 Hz stood out as a bell. In the whole sound the strongest tone has 1.4 % of the power.
 * Tune moves the bands and the windows. Tuned up it also shortens the lines, by the same ratio. Tuned down they keep
 * their length: longer, the strike came back out of the longest line as an echo of its own (at -12 semitones after
 * 119 ms, at -9 after 100 ms: 3 dB up from the sound just before it, the mean of 40 hits). At Tune 0 that is 60 ms,
 * still a part of the hit.
 * The lengths are fractional, through a first-order allpass in each line (Thiran), so a line keeps its level
 * whatever the fraction (linear interpolation would have damped the highs on every pass, so the ring time
 * would have changed with the tune). Every line's loss is set from its length so all ring with the same T60.
 */
struct MetalNetwork {
	static constexpr float PICKUP_CHANGE = 0.25f;    // octaves: over this the pick-up goes from the one to the other
	static constexpr float BRIGHT_HZ = 6000.0f;
	static constexpr float LOOSE_METAL = 0.85f;        // LOOSE fully up keeps a little metal, 13 dB down
	static constexpr float STROKE_TICK = 6.0f;         // ATTACK fully up: the tick is louder by this much of the body,
	static constexpr float STROKE_BODY_UP = 0.35f;     // which gets this much softer
	static constexpr float STROKE_SOFT = 0.97f;        // fully down: this much of the attack is taken away,
	static constexpr float STROKE_BODY_DOWN = 1.35f;   // and the body gets louder
	static constexpr float STROKE_GLIDE_SEC = 0.0005f; // a hit in the tail of the last one: no jump, which would click
	static constexpr float RING_TILT_HZ = 6000.0f;   // TONE turns the ringing up above this and down below it
	const NetworkSpec* spec = nullptr;
	float sampleRate = 48000.0f;
	float tune = 1.0f, decay = 1.0f, tone = 0.0f, bloomAmount = 1.0f, pingAmount = 1.0f, washAmount = -1.0f;   // -1: not set yet
	float toneGain = 1.0f;
	float washKnob = 0.0f, hitWashGain = 1.0f, looseTarget = 0.0f, looseGain = 0.0f, looseEnvelope = 0.0f, looseFall = 0.0f;   // see setAmounts
	rack::dsp::BiquadFilter looseLow, looseHigh;
	float strokePing = 1.0f, strokeBody = 1.0f, strokeTick = 0.0f;   // see setStroke
	float strokeEnvelope = 0.0f, strokeFade = 0.0f, strokeLevel = 0.0f, strokeGlide = 0.0f;
	float washGain = 1.0f, ringGain = 1.0f, washTarget = 1.0f, ringTarget = 1.0f, smoothing = 0.0f;
	float hitEnvelope = 0.0f, hitFall = 0.0f;
	float bright = 0.0f, strikeLow = 0.0f, strikeLowCoefficient = 0.0f;
	rack::dsp::BiquadFilter ringWindow[NETWORK_RINGS];
	float ringLevel[NETWORK_RINGS] = {};
	float pickup[NETWORK_LINES] = {};
	std::vector<float> line[NETWORK_LINES];
	int pos[NETWORK_LINES] = {};
	int whole[NETWORK_LINES] = {};                  // the integer part of each delay
	float eta[NETWORK_LINES] = {};                  // its allpass coefficient: the fraction
	float apIn[NETWORK_LINES] = {}, apOut[NETWORK_LINES] = {};
	float loss[NETWORK_LINES] = {};
	rack::dsp::BiquadFilter inHigh, washLow1, washLow2, washLow3, washHigh;
	WhiteNoise noise;
	float noiseScale = 1.0f;                        // noise power per Hz the same at every rate
	float strikeEnvelope = 0.0f, strikeFall = 0.0f, hitVelocity = 0.0f;
	float bloomCharge = 0.0f, bloomLevel = 0.0f, bloomRise = 0.0f, bloomFall = 0.0f;
	long silentAfter = 0;
	bool sounding = false;

	void init(const NetworkSpec* s, float rate, uint32_t seed) {
		spec = s;
		noise.seed(seed);
		setSampleRate(rate);
	}

	/// Sizes the lines for this rate (they are longest at Tune 0): allocates, so not for every sample.
	void setSampleRate(float rate) {
		sampleRate = rate;
		for (int i = 0; i < NETWORK_LINES; i++) {
			line[i].assign(size_t(spec->lengths[i] * (rate / NETWORK_RATE)) + 4, 0.0f);
			pos[i] = 0;
			apIn[i] = apOut[i] = 0.0f;
		}
		noiseScale = std::sqrt(rate / NETWORK_RATE);
		bloomRise = std::exp(-1.0f / (spec->bloomRiseSec * rate));
		strikeFall = t60ToMultiplier(spec->strikeT60, rate);
		hitFall = t60ToMultiplier(spec->hitT60, rate);
		if (spec->stroke > 0.0f) strokeFade = t60ToMultiplier(spec->stroke, rate);
		strokeGlide = 1.0f - std::exp(-1.0f / (STROKE_GLIDE_SEC * rate));
		smoothing = std::exp(-1.0f / (BLEND_SMOOTHING_SEC * rate));
		strikeLowCoefficient = 1.0f - std::exp(-2.0f * PI_F * BRIGHT_HZ / rate);
		setAmounts(bloomAmount, washAmount < 0.0f ? 1.0f : washAmount, pingAmount);
		applyTuneDecay(tune, decay);
		applyTone(tone);
		sounding = false;
	}

	void setTuneDecay(float t, float d) {
		if (t != tune || d != decay) applyTuneDecay(t, d);
	}

	void applyTuneDecay(float t, float d) {
		const long before = tailSamples();
		tune = t;
		decay = d;
		// A ringing hit lasts as much longer, or shorter, as its decay
		if (sounding && before > 0) silentAfter = long(double(silentAfter) * double(tailSamples()) / double(before));
		// Tuned down the lines keep their length: see MetalNetwork
		const float ratio = std::max(1.0f, std::min(NETWORK_UP, t));
		for (int i = 0; i < NETWORK_LINES; i++) {
			const float length = spec->lengths[i] * (sampleRate / NETWORK_RATE) / ratio;
			// Thiran: the allpass is best with its fraction between 0.5 and 1.5
			whole[i] = std::max(1, int(length - 0.5f));
			const float fraction = length - float(whole[i]);
			eta[i] = (1.0f - fraction) / (1.0f + fraction);
			loss[i] = std::pow(10.0f, -3.0f * length / (spec->t60 * d * sampleRate));
		}
		bloomFall = t60ToMultiplier(spec->bloomT60 * d, sampleRate);
		if (spec->loose.level > 0.0f) looseFall = t60ToMultiplier(spec->loose.t60 * d, sampleRate);
		applyTone(tone);
	}

	void setTone(float t) {
		if (t != tone) applyTone(t);
	}

	void applyTone(float t) {
		tone = t;
		float ratio = std::max(NETWORK_DOWN, std::min(NETWORK_UP, tune));
		if (spec->tuning.top > 0.0f) ratio = std::max(NETWORK_DOWN, std::pow(2.0f, tunedOctaves(spec->tuning, std::log2(tune))));
		const float octaves = t * (t < 0.0f ? spec->tone.down : spec->tone.up);
		const float shift = ratio * std::pow(2.0f, octaves);
		const float stripeShift = std::pow(2.0f, octaves * spec->tone.stripes);
		toneGain = toneGainFor(spec->tone, t) * (spec->tuning.top > 0.0f ? tuneGainFor(spec->tuning, std::log2(tune)) : 1.0f);
		const float top = NYQUIST_FADE_END * sampleRate;
		const float low = std::min(spec->lowHz * shift, top), high = std::min(spec->highHz * shift, top);
		// The low cuts are on the wash alone, so the ringing can reach below its band. (They were in front of the
		// network; it is linear, so that is the same sound.)
		inHigh.setParameters(rack::dsp::BiquadFilter::LOWPASS, high / sampleRate, 0.707f, 1.0f);
		washLow1.setParameters(rack::dsp::BiquadFilter::HIGHPASS, low / sampleRate, 0.707f, 1.0f);
		washLow2.setParameters(rack::dsp::BiquadFilter::HIGHPASS, low / sampleRate, 0.707f, 1.0f);
		washLow3.setParameters(rack::dsp::BiquadFilter::HIGHPASS, std::min(0.8f * low, top) / sampleRate, 0.707f, 1.0f);
		washHigh.setParameters(rack::dsp::BiquadFilter::LOWPASS, std::min(1.2f * high, top) / sampleRate, 0.707f, 1.0f);
		// The ringing follows Tune. TONE tilts it, 6 dB per octave at full: the metal keeps its pitch. A window tuned up
		// towards Nyquist fades out. Tuned down on lines of the same length the windows get wider, by the square root of
		// the ratio: as narrow as their pitch they would hold a few tones only, and one of them would stand out as a
		// bell. The level takes that back, and keeps the ringing as strong re the wash, whose band gets narrower.
		const float widen = (ratio < 1.0f) ? 1.0f / std::sqrt(ratio) : ratio;
		const float downLevel = (ratio < 1.0f) ? std::pow(ratio, 0.75f) : 1.0f;
		// Tuned down the windows move over other tones, which another pick-up hears more evenly: over -24 to 0
		// semitones the strongest tone has 4.8 % of the sound at most, with one pick-up for all it was 6.2 %. Every line
		// is kept strong in it: with the short ones turned down, which sound first, the hit was weak for 30 ms.
		const float change = std::max(0.0f, std::min(1.0f, -std::log2(ratio) / PICKUP_CHANGE));
		const float up = std::cos(0.5f * PI_F * change), away = std::sin(0.5f * PI_F * change);
		float power = 0.0f;
		for (int i = 0; i < NETWORK_LINES; i++) {
			pickup[i] = up * spec->ringPickup[i] + away * spec->ringPickupDown[i];
			power += pickup[i] * pickup[i];
		}
		const float even = std::sqrt(float(NETWORK_LINES) / power);
		for (float& g : pickup) g *= even;
		// A steeper tilt keeps the ringing's power: at Tone 0 every window holds the same
		const float steep = t * (t < 0.0f ? spec->tone.tiltDown : spec->tone.tiltUp);
		// LOOSE down narrows the stripes, so they ring clearer (see setAmounts). Narrower lets less through: taken back.
		const float narrowed = 1.0f - (1.0f - spec->narrow) * std::max(0.0f, -washKnob);
		const float narrowLevel = (spec->narrow < 1.0f) ? 1.0f / std::sqrt(narrowed) : 1.0f;
		if (spec->loose.level > 0.0f) {
			looseLow.setParameters(rack::dsp::BiquadFilter::HIGHPASS, std::min(spec->loose.lowHz * shift, top) / sampleRate, 0.707f, 1.0f);
			looseHigh.setParameters(rack::dsp::BiquadFilter::LOWPASS, std::min(spec->loose.highHz * shift, top) / sampleRate, 0.707f, 1.0f);
		}
		float tilt[NETWORK_RINGS], tiltPower = 0.0f;
		for (int k = 0; k < NETWORK_RINGS; k++) {
			tilt[k] = std::pow(spec->ring[k].hz / RING_TILT_HZ, steep);
			tiltPower += tilt[k] * tilt[k];
		}
		const float tiltLevel = (spec->tone.tiltUp > 1.0f && t > 0.0f) ? std::sqrt(float(NETWORK_RINGS) / tiltPower) : 1.0f;
		for (int k = 0; k < NETWORK_RINGS; k++) {
			const Ring& r = spec->ring[k];
			const float hz = r.hz * ratio * stripeShift;
			const float fade = (NYQUIST_FADE_END - hz / sampleRate) / (NYQUIST_FADE_END - NYQUIST_FADE_START);
			ringLevel[k] = r.gain * downLevel * tilt[k] * tiltLevel * narrowLevel * std::max(0.0f, std::min(1.0f, fade));
			ringWindow[k].setParameters(rack::dsp::BiquadFilter::BANDPASS, std::min(hz, top) / sampleRate, hz / (r.widthHz * widen * narrowed), 1.0f);
		}
	}

	/**
	 * BLOOM and WASH, as gains (1 = as designed). WASH is the balance between the wash and the ringing: at 0 only the
	 * hit and the ringing are left, at full the wash covers the ringing. The level is held (equal power, ringPower),
	 * or +18 dB of wash would only have pushed the limiter. PING is how much louder the hit is than what rings on.
	 */
	void setAmounts(float bloom, float wash, float ping) {
		bloomAmount = bloom;
		if (spec->stroke > 0.0f) setStroke(ping);
		else pingAmount = ping;
		if (wash == washAmount) return;
		washAmount = wash;
		if (spec->loose.level > 0.0f) {
			// The hats: three sounds, by equal power. Noon is as designed; down only the stripes are left, and they get
			// narrower; up a noise of its own takes over from the metal: a loose hat, that goes on for longer.
			washKnob = std::cbrt(std::max(0.0f, wash)) - 1.0f;   // from the gain back to the knob: -1 to 1, noon 0
			const float turn = 0.5f * PI_F * std::fabs(washKnob);
			const float metal = (washKnob > 0.0f) ? std::cos(LOOSE_METAL * turn) : 1.0f;
			looseTarget = (washKnob > 0.0f) ? std::sin(turn) : 0.0f;
			washTarget = (washKnob > 0.0f) ? metal : std::cos(turn);
			ringTarget = metal * ((washKnob > 0.0f) ? 1.0f : std::sqrt(1.0f + std::sin(turn) * std::sin(turn) / spec->ringPower));
			hitWashGain = washTarget;
			if (sounding) silentAfter = std::max(silentAfter, tailSamples());   // turned up while it rings
			if (sampleRate > 0.0f) applyTone(tone);
			return;
		}
		ringTarget = std::sqrt((1.0f + spec->ringPower) / (wash * wash + spec->ringPower));
		washTarget = wash * ringTarget;
	}

	/**
	 * ATTACK on Shut. Up, a short tick stands out and the body steps back; down, the attack gets soft and the body fuller.
	 * The first 5 ms are 9 to 29 dB over the sound at 20 to 50 ms, and the loudness stays within 2 dB.
	 */
	void setStroke(float ping) {
		if (ping == strokePing) return;
		strokePing = ping;
		pingAmount = std::min(ping, 1.0f);
		const float knob = std::cbrt(std::max(0.0f, ping)) - 1.0f;   // from the gain back to the knob: -1 to 1, noon 0
		strokeBody = std::pow(knob > 0.0f ? STROKE_BODY_UP : STROKE_BODY_DOWN, std::fabs(knob));
		strokeTick = knob * (knob > 0.0f ? STROKE_TICK : STROKE_SOFT);
	}

	/// The accent's extra treble, for the strike of this hit
	void setBright() {
		const float accent = (hitVelocity - spec->plainVelocity) / std::max(0.01f, 1.0f - spec->plainVelocity);
		bright = spec->accentBright * std::max(0.0f, std::min(1.0f, accent));
	}

	/// How long a hit is run for. The loose noise counts only when LOOSE has it on: without it Shut took half the CPU.
	long tailSamples() const {
		const float loose = (looseTarget > SILENT_GAIN) ? spec->loose.t60 : 0.0f;
		return long((spec->t60 + spec->bloomT60 + loose) * decay * 1.5f * sampleRate);
	}

	void hit(float velocity) {
		if (!sounding) {   // from silence there is nothing to glide from
			washGain = washTarget;
			ringGain = ringTarget;
			strokeLevel = 1.0f;
			looseGain = looseTarget;
		}
		looseEnvelope = std::max(looseEnvelope, velocity);
		hitVelocity = velocity;
		hitEnvelope = strokeEnvelope = 1.0f;
		setBright();
		strikeEnvelope = std::max(strikeEnvelope, velocity);
		bloomCharge = std::min(bloomCharge + velocity, BLOOM_MAX_CHARGE);
		silentAfter = tailSamples();
		sounding = true;
	}

	void raiseVelocity(float velocity) {
		if (!sounding || velocity <= hitVelocity + RAISE_STEP) return;
		strikeEnvelope *= velocity / hitVelocity;
		bloomCharge = std::min(bloomCharge + (velocity - hitVelocity), BLOOM_MAX_CHARGE);
		hitVelocity = velocity;
		looseEnvelope = std::max(looseEnvelope, velocity);
		setBright();
	}

	/// A hit during a choke: everything ringing turned down by g
	void scale(float g) {
		for (int i = 0; i < NETWORK_LINES; i++) {
			for (float& v : line[i]) v *= g;
			apIn[i] *= g;
			apOut[i] *= g;
		}
		bloomCharge *= g;
		bloomLevel *= g;
		strikeEnvelope *= g;
		looseEnvelope *= g;
	}

	void clear() {
		for (int i = 0; i < NETWORK_LINES; i++) {
			std::fill(line[i].begin(), line[i].end(), 0.0f);
			apIn[i] = apOut[i] = 0.0f;
		}
		inHigh.reset(); washLow1.reset(); washLow2.reset(); washLow3.reset(); washHigh.reset();
		for (auto& w : ringWindow) w.reset();
		bloomCharge = bloomLevel = strikeEnvelope = hitEnvelope = looseEnvelope = 0.0f;
		looseLow.reset(); looseHigh.reset();
		sounding = false;
	}

	inline float process() {
		float x = noise.next();
		strikeLow += strikeLowCoefficient * (x - strikeLow);
		x = spec->strikeLevel * strikeEnvelope * (x + bright * (x - strikeLow));
		strikeEnvelope *= strikeFall;
		bloomLevel = bloomLevel * bloomRise + bloomCharge * (1.0f - bloomRise);
		bloomCharge *= bloomFall;
		x += spec->bloomLevel * bloomAmount * bloomLevel * noise.next();
		x = inHigh.process(x * noiseScale);

		float a[NETWORK_LINES];
		float heard = 0.0f, ringHeard = 0.0f;
		for (int i = 0; i < NETWORK_LINES; i++) {
			const int size = int(line[i].size());
			int r = pos[i] - whole[i];
			if (r < 0) r += size;
			const float in = line[i][r];
			const float out = eta[i] * in + apIn[i] - eta[i] * apOut[i];   // the fraction
			apIn[i] = in;
			apOut[i] = out;
			a[i] = out;
			heard += (i & 1) ? -out : out;
			ringHeard += pickup[i] * out;
		}
		// Hadamard 8, then 1 / sqrt(8): lossless mixing
		for (int h = 1; h < NETWORK_LINES; h *= 2)
			for (int i = 0; i < NETWORK_LINES; i += 2 * h)
				for (int j = i; j < i + h; j++) {
					const float u = a[j], v = a[j + h];
					a[j] = u + v;
					a[j + h] = u - v;
				}
		for (int i = 0; i < NETWORK_LINES; i++) {
			line[i][pos[i]] = loss[i] * a[i] * 0.35355339f + x;
			if (++pos[i] == int(line[i].size())) pos[i] = 0;
		}
		const float direct = spec->direct * x;
		const float wash = washHigh.process(washLow3.process(washLow2.process(washLow1.process(heard * 0.25f + direct))));
		ringHeard = ringHeard * 0.25f + direct;
		float ringing = 0.0f;
		for (int k = 0; k < NETWORK_RINGS; k++) ringing += ringLevel[k] * ringWindow[k].process(ringHeard);

		washGain = washTarget + (washGain - washTarget) * smoothing;
		ringGain = ringTarget + (ringGain - ringTarget) * smoothing;
		const float extra = pingAmount * hitEnvelope;
		float y = (wash * (washGain + spec->hitWash * hitWashGain * extra) + ringing * (ringGain + spec->hitRing * extra)) * spec->outputGain * toneGain;
		if (spec->loose.level > 0.0f) {
			looseGain = looseTarget + (looseGain - looseTarget) * smoothing;
			if (looseGain > SILENT_GAIN) y += looseGain * spec->loose.level * looseEnvelope * toneGain * looseHigh.process(looseLow.process(noiseScale * noise.next()));
			looseEnvelope *= looseFall;
		}
		if (spec->stroke > 0.0f) {
			strokeLevel += (strokeEnvelope - strokeLevel) * strokeGlide;
			y *= strokeBody * (1.0f + strokeTick * strokeLevel);
			strokeEnvelope *= strokeFade;
		}
		hitEnvelope *= hitFall;
		if (--silentAfter <= 0) clear();
		return y;
	}
};

// ---------------------------------------------------------------------------------------------------- limiter

/**
 * A soft peak limiter for one channel, to keep the output inside the +-5 V audio standard. Transparent up to KNEE_V
 * (the output is then the input, delayed); above it the peaks bend smoothly towards CEILING_V, never past it.
 * It turns the gain down instead of bending the waveform, so it adds no harmonics, which a waveshaper would on
 * cymbals, and which would alias. To have the gain down when a peak arrives it looks LOOKAHEAD_SEC ahead: the gain
 * is the lowest needed within the look-ahead, then averaged over it, so it moves smoothly and is low enough when
 * the peak comes out (every average that covers the peak's output time includes the peak's own gain). It recovers
 * over RELEASE_SEC. Costs LOOKAHEAD_SEC of latency.
 * Normal hits on Cruise and Edgy stay below the knee (see the output gains): it is for rolls with long decays and
 * other extremes, which reached 15 V without it. Clash's hit goes into it by 1 dB on average.
 */
struct SoftLimiter {
	static constexpr float KNEE_V = 4.0f;
	static constexpr float CEILING_V = 5.0f;
	static constexpr float LOOKAHEAD_SEC = 0.0005f;
	static constexpr float RELEASE_SEC = 0.08f;
	static constexpr int MAX_LOOKAHEAD = 512;   // samples: 0.5 ms up to 1 MHz

	float delay[MAX_LOOKAHEAD] = {};
	float averageRing[MAX_LOOKAHEAD] = {};
	float minValue[MAX_LOOKAHEAD] = {};   // the sliding minimum: a ring of candidates, increasing from head to tail
	long minIndex[MAX_LOOKAHEAD] = {};
	int length = 24, delayPos = 0, averagePos = 0, minHead = 0, minCount = 0;
	long n = 0;
	float averageSum = 24.0f, released = 1.0f, releaseMultiplier = 0.0f;
	int busy = 0;   // samples of delayed sound still to come out after the input went silent

	void setSampleRate(float rate) {
		int l = int(LOOKAHEAD_SEC * rate + 0.5f);
		length = (l < 1) ? 1 : (l > MAX_LOOKAHEAD ? MAX_LOOKAHEAD : l);
		releaseMultiplier = std::exp(-1.0f / (RELEASE_SEC * rate));
		reset();
	}

	void reset() {
		for (int i = 0; i < MAX_LOOKAHEAD; i++) { delay[i] = 0.0f; averageRing[i] = 1.0f; }
		delayPos = averagePos = minHead = minCount = 0;
		n = 0;
		averageSum = float(length);
		released = 1.0f;
		busy = 0;
	}

	/// The gain that brings a peak of this size to the soft curve: 1 up to the knee, then towards the ceiling.
	static inline float gainFor(float peak) {
		if (peak <= KNEE_V) return 1.0f;
		const float room = CEILING_V - KNEE_V;
		return (KNEE_V + room * tanh_fast_high((peak - KNEE_V) / room)) / peak;
	}

	inline float process(float in) {
		const float target = gainFor(std::fabs(in));
		// sliding minimum of the target over the last `length` samples
		while (minCount > 0 && minValue[(minHead + minCount - 1) % MAX_LOOKAHEAD] >= target) minCount--;
		const int tail = (minHead + minCount) % MAX_LOOKAHEAD;
		minValue[tail] = target;
		minIndex[tail] = n;
		minCount++;
		if (minIndex[minHead] <= n - length) { minHead = (minHead + 1) % MAX_LOOKAHEAD; minCount--; }
		const float held = minValue[minHead];
		// recover slowly, fall at once
		released = std::min(held, 1.0f - (1.0f - released) * releaseMultiplier);
		// average over the look-ahead
		averageSum += released - averageRing[averagePos];
		averageRing[averagePos] = released;
		averagePos = (averagePos + 1) % length;
		if (averagePos == 0) {
			// Add it up anew once per round: a running sum drifts with rounding, and after 10 s of brutal input it had
			// let 5.004 V through.
			averageSum = 0.0f;
			for (int i = 0; i < length; i++) averageSum += averageRing[i];
		}
		const float gain = averageSum / float(length);
		// the delayed signal: the input from length - 1 samples ago
		const float out = delay[delayPos] * gain;
		delay[delayPos] = in;
		delayPos = (delayPos + 1) % (length > 1 ? length - 1 : 1);
		n++;
		// Only rounding can bring it past the ceiling here, by a hair: make that exact.
		const float limited = (length > 1) ? out : in * gain;
		// (A ternary, not std::min/max: those take references, which in C++11 would need CEILING_V defined outside.)
		return limited > CEILING_V ? CEILING_V : (limited < -CEILING_V ? -CEILING_V : limited);
	}
};

// ---------------------------------------------------------------------------------------------------- drive

/**
 * DRIVE: a tanh, anti-aliased (first-order ADAA, ADAATanhMid from Autinn-dsp.hpp) and run at 2x.
 * Measured with sines, aliasing re the harmonics at 48 kHz, drive gain 2 / 6:
 *   10 kHz: plain tanh -15 / -9 dB, ADAA -25 / -18 dB, ADAA at 2x -69 / -45 dB (plain tanh at 4x: -72 / -43 dB)
 *    7 kHz: plain tanh -28 / -15 dB, ADAA -42 / -27 dB, ADAA at 2x -80 / -44 dB
 * Cymbals have their energy up there, so it takes both. Stomp and Punch use a plain tanh; on a kick it hardly shows.
 * The knob is as theirs, 0 to 5 with gain 1 + knob, except that 0 is clean here: from 0 to 1 the drive fades in.
 * The tanh tops out at CEILING_V, under the limiter's knee. Band-limited, high notes can still peak above it, as
 * the clipped wave's upper harmonics are gone: a 10 kHz sine at 4 V driven at 5 peaks 5.1 V (its fundamental
 * alone, as a square's, is 4 / pi of the clip). The limiter takes that.
 *
 * Only what the tanh adds goes through the resampling: d = tanh part - the input, run through the same 2x and
 * ADAA (the ADAA of a straight line is the average of two samples, so that is what is taken off). The output is
 * the dry signal, delayed to line up, plus wet * d. So:
 *  - at 0 the output is the input delayed by LATENCY samples (0.34 ms at 44.1 kHz), bit for bit: no treble taken
 *    off by the filters, and nothing but the delay runs. The delay keeps the last QUALITY inputs, which is all
 *    the upsampler remembers, so when drive comes on the upsampler is brought to the state it would have had;
 *  - the delay is the same at every setting, so turning the knob or a CV through 0 does not shift the sound;
 *  - driven, the dry signal's top keeps its level where the filters would have taken some off (at 44.1 kHz they
 *    lose 0.4 dB at 15 kHz and 3.3 dB at 18 kHz). What the drive adds is darker up there: the ADAA averages
 *    (-0.6 dB at 10 kHz at 44.1 kHz), and the filters. So small signals at drive 1 (gain 2), 44.1 kHz: +6.0 dB at
 *    1 kHz, +5.7 at 10 kHz, +5.2 at 15 kHz, +3.8 at 18 kHz; at 192 kHz +6.0 to +5.9 up to 20 kHz.
 * It runs at 2x at every rate. At 88.2 kHz and up 1x would do for the aliasing, but then the ADAA's half sample
 * would leave a delay no plain delay matches.
 */
struct Drive {
	static constexpr int QUALITY = 16;                    // taps per phase
	static constexpr float CUTOFF = 0.95f;
	static constexpr float CEILING_V = 4.0f;
	static constexpr int LATENCY = QUALITY - 1;           // samples, exactly (see OddDecimator2)
	static constexpr float SILENT_WET = 1e-5f;            // the smoothed amount snaps to 0 from here

	FastUpsampler<2, QUALITY> up {CUTOFF};
	OddDecimator2<QUALITY> down {CUTOFF};
	ADAATanhMid shaper;
	float dry[QUALITY] = {};   // the last QUALITY inputs; dry[dryPos] is the oldest
	int dryPos = 0;
	float gain = 1.0f, wet = 0.0f, targetGain = 1.0f, targetWet = 0.0f, smoothing = 0.0f;
	bool shaping = false;
	float lastU = 0.0f;   // the last upsampled sample, for the average

	void setSampleRate(float rate) {
		// Smoothed per sample: the module reads the knob and CV every 33 samples, and drive changes the waveform at
		// once, so a CV jumping from 0 to full would click.
		smoothing = std::exp(-1.0f / (BLEND_SMOOTHING_SEC * rate));
		reset();
	}

	void reset() {
		up.reset();
		down.reset();
		shaper.reset();
		for (float& d : dry) d = 0.0f;
		dryPos = 0;
		shaping = false;
		lastU = 0.0f;
		gain = targetGain;
		wet = targetWet;
	}

	/// The knob, 0 to 5.
	void setDrive(float knob) {
		targetWet = (knob < 0.0f) ? 0.0f : (knob > 1.0f ? 1.0f : knob);
		targetGain = 1.0f + ((knob < 0.0f) ? 0.0f : knob);
	}

	/// To the settings at once, without the glide: for a hit from silence, where there is nothing to click.
	void snap() {
		gain = targetGain;
		wet = targetWet;
	}

	inline float process(float x) {
		wet = targetWet + (wet - targetWet) * smoothing;
		gain = targetGain + (gain - targetGain) * smoothing;
		if (wet < SILENT_WET && targetWet == 0.0f) wet = 0.0f;

		static_assert(LATENCY == QUALITY - 1, "the delayed sample is the one after the oldest");
		const int next = (dryPos + 1 == QUALITY) ? 0 : dryPos + 1;
		const float delayed = dry[next];
		if (wet == 0.0f) {
			shaping = false;
			dry[dryPos] = x;
			dryPos = next;
			return delayed;
		}
		if (!shaping) {
			// Coming on. The upsampler from the last QUALITY inputs, oldest first. The ADAA works on the step from its
			// last input, so it starts from the last of those. The decimator's history is from the last time (or
			// empty); it is scaled by a wet near 0, so it is not heard.
			up.reset();
			float u[2] = {0.0f, 0.0f};
			for (int i = 0; i < QUALITY; i++) up.process(dry[(dryPos + i) % QUALITY], u);
			lastU = u[1];
			shaper.reset();
			shaper.process(gain * lastU / CEILING_V);
			down.reset();
			shaping = true;
		}
		dry[dryPos] = x;
		dryPos = next;
		float u[2];
		up.process(x, u);
		float d[2];
		for (int i = 0; i < 2; i++) {
			d[i] = CEILING_V * shaper.process(gain * u[i] / CEILING_V) - 0.5f * (u[i] + lastU);
			lastU = u[i];
		}
		return delayed + wet * down.process(d);
	}
};

// ---------------------------------------------------------------------------------------------------- blend

/**
 * Two engines and an equal-power blend between them: 0 is all A, 1 is all B, the middle both at -3 dB, so the
 * level holds across the knob. An engine blended out does not run, and its sound is cleared, so turning it back in
 * does not bring back an old tail. A hit only starts the engines that are blended in.
 */
template <typename A, typename B>
struct BlendVoice {
	static constexpr float CHOKE_T60 = 0.02f;   // a choked voice is gone in this, as a cymbal grabbed by the hand

	A a;
	B b;
	Drive drive;
	SoftLimiter limiter;
	float gainA = 1.0f, gainB = 0.0f, targetA = 1.0f, targetB = 0.0f, smoothing = 0.0f;
	float chokeGain = 1.0f, chokeFall = 1.0f;
	bool choking = false;
	// Samples left where blend and drive follow their settings at once instead of gliding: from a hit on silence,
	// until its first sound comes out of the drive. A silent voice does not run, so its glides stand still, and the
	// hit would play them: the first hit of every channel faded over from engine a to b, 17 dB down in its first
	// millisecond on Clash. More than one sample, so an accent that comes a sample or two late (drive) counts as on time.
	int startLeft = 0;

	/// After a.init() and b.init(). Sets the engines' rate too, so it is also the call for a new sample rate.
	void setSampleRate(float rate) {
		a.setSampleRate(rate);
		b.setSampleRate(rate);
		smoothing = std::exp(-1.0f / (BLEND_SMOOTHING_SEC * rate));
		chokeFall = t60ToMultiplier(CHOKE_T60, rate);
		drive.setSampleRate(rate);
		limiter.setSampleRate(rate);
	}

	/// Tune (a frequency ratio) and decay (a time ratio), for both engines, at once.
	void setTuneDecay(float tune, float decay) {
		a.setTuneDecay(tune, decay);
		b.setTuneDecay(tune, decay);
	}

	void setTone(float tone) {
		a.setTone(tone);
		b.setTone(tone);
	}

	/// The character knobs, each 0 to MAX_AMOUNT (1 = as designed). Only engine b has them: the modal cymbal, the
	/// modal rim. (On the machine rim every mode is a ping, so a ping amount would only have been its volume.)
	void setAmounts(float bloom, float wash, float ping) {
		b.setAmounts(bloom, wash, ping);
	}

	/// The DRIVE knob, 0 to 5.
	void setDrive(float knob) {
		drive.setDrive(knob);
	}

	/// Fade out what rings, then stop it. The next hit plays as usual.
	void choke() {
		if (a.sounding || b.sounding) choking = true;
	}

	void setBlend(float blend) {
		blend = std::max(0.0f, std::min(1.0f, blend));
		targetA = std::cos(0.5f * PI_F * blend);
		targetB = std::sin(0.5f * PI_F * blend);
	}

	void hit(float velocity) {
		if (chokeGain < 1.0f) {
			// Hit during a choke: what the hand took out of the cymbal stays out. The engines' own sound is turned down
			// by the choke so far, so the tail carries on where it was (no jump), and the new hit adds to it.
			if (a.sounding) a.scale(chokeGain);
			if (b.sounding) b.scale(chokeGain);
			chokeGain = 1.0f;
		}
		choking = false;
		if (!sounding()) startLeft = Drive::LATENCY;
		if (targetA > SILENT_GAIN) a.hit(velocity);
		if (targetB > SILENT_GAIN) b.hit(velocity);
	}

	/// A late accent: see ModalVoice::raiseVelocity.
	void raiseVelocity(float velocity) {
		if (targetA > SILENT_GAIN) a.raiseVelocity(velocity);
		if (targetB > SILENT_GAIN) b.raiseVelocity(velocity);
	}

	bool sounding() const { return a.sounding || b.sounding || limiter.busy > 0; }

	inline float process() {
		if (startLeft > 0) {
			startLeft--;
			gainA = targetA;
			gainB = targetB;
			drive.snap();
		}
		else {
			gainA = targetA + (gainA - targetA) * smoothing;
			gainB = targetB + (gainB - targetB) * smoothing;
		}
		float out = 0.0f;
		if (gainA > SILENT_GAIN) { if (a.sounding) out += gainA * a.process(); }
		else if (a.sounding) a.clear();
		if (gainB > SILENT_GAIN) { if (b.sounding) out += gainB * b.process(); }
		else if (b.sounding) b.clear();
		if (choking) {
			chokeGain *= chokeFall;
			if (chokeGain < SILENT_GAIN) {   // gone: stop it, and the next hit starts on silence at full gain
				if (a.sounding) a.clear();
				if (b.sounding) b.clear();
				choking = false;
				chokeGain = 1.0f;
				out = 0.0f;
			}
		}
		out *= chokeGain;
		// keep the drive and the limiter running until their delayed sound is out
		if (a.sounding || b.sounding) limiter.busy = limiter.length + Drive::LATENCY;
		else if (limiter.busy > 0) limiter.busy--;
		return limiter.process(drive.process(out));
	}
};

// ---------------------------------------------------------------------------------------------------- the drums
// Cruise takes its accent as velocity (chosen by ear): a plain hit is struck at this velocity, darker, and a full
// accent at 1. Its output gains are raised by as much, so a plain hit is at the level below. An accented one is heard
// 5 to 6 dB louder on both sides, and on the acoustic it is brighter too (accentBright).
static constexpr float RIDE_PLAIN_VELOCITY = 0.55f;
// TONE, with the level held as it is heard. An octave up was 7 dB quieter on the acoustic side and 10 on the machine.
static constexpr ToneRange TONE_RIDE = {1.0f, 0.6f, 0.0f, 1.0f, 2.0f, 0.0f, 4.0f};
static constexpr ToneRange TONE_RIDE_MACHINE = {1.0f, 0.6f, 0.0f, 1.0f, 1.0f, -4.5f, 6.0f};

// The output gains make both engines of a drum equally loud, so the blend knob does not change the level. A plain
// hit (velocity 1; Cruise RIDE_PLAIN_VELOCITY) with DRIVE at 0 is 0.3 V RMS over its first 200 ms for the ride, and
// 0.50 V over 60 ms for the rim (modal: the mean of 20 hits). Its peaks then stay at about 4 V, the limiter's knee
// (see SoftLimiter): the highest are ride 3.0 V, rim 4.00 V. The crash is louder, into the limiter: see
// CRASH_NETWORK_GAIN. The rim is set by the machine rim's peak: gated, it is so short that matching the others' RMS would have
// peaked at 5.7 V. Accents and DRIVE go above this, into the limiter.

// The machine metal: the classic set of six inharmonic oscillator frequencies, multiplied (see MachineVoice).
// Chosen by ear from five steps away from the bell: the low band 6 dB down and the high one 6 dB up, a little noise,
// the hit 4 dB up. The level is a compromise: 1.15 V RMS over the first 200 ms at drive 0.5, against 1.4 V for the
// acoustic side. Louder, the limiter takes the hit away (1.1 dB on average there; at 1.4 V 3.8 dB).
inline const MachineSpec& machineCrashSpec() {
	static const MachineSpec s = {
		{205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f},
		{{3440.0f, 1.4f, 2.6f, 0.451f}, {7100.0f, 1.4f, 1.9f, 0.8f}, {11000.0f, 0.9f, 1.3f, 0.998f}},
		9.55f, 0.2f, 0.585f, 0.25f, TONE_OCTAVE, TUNE_PLAIN};   // hit +4 dB
	return s;
}
// The machine ride: a set of its own. With the crash's a semitone lower, multiplied the same way, the two sounded
// alike. Chosen by ear beside the crash from four: the noisy one, along the lines of the acoustic side. Two bands,
// without the crash's low one at 3.4 kHz and its high one at 11 (centre 7.3 against 9.1 kHz). As loud as the
// acoustic side.
inline const MachineSpec& machineRideSpec() {
	static const MachineSpec s = {
		{221.3f, 317.9f, 433.1f, 568.7f, 709.3f, 941.9f},
		{{4600.0f, 1.2f, 2.5f, 0.6f}, {7200.0f, 1.4f, 2.2f, 1.1f}, {12000.0f, 0.9f, 0.018f, 0.0f}},   // the last is silent
		1.698f / RIDE_PLAIN_VELOCITY, 0.35f, 0.7783f, 0.12f, TONE_RIDE_MACHINE, TUNE_PLAIN};   // hit +5 dB
	return s;
}

// The machine rim, as the classic analog circuit: two resonators (bridged-T networks) at 455 and 1667 Hz struck by
// the trigger pulse, then a one-transistor VCA with a short envelope that chops them after a few cycles (the gate),
// clipping one half-wave harder than the other (the asymmetry), then a high-pass. The gate's 25 ms was chosen by
// ear from 6, 12 and 25 ms.
inline const ModalSpec& machineRimSpec() {
	static const ModalSpec s = {0, 0.0f, 0.0f, 1000.0f, 1.0f, 0.0f, 0.05f, 0.0f, 0.0003f, true,
		0.0f, 0.01f, 0.01f, 1000.0f, 0.0f, 0.0f, 0.01f, 3000.0f, 12000.0f, 0.0f, 0.01f, 3000.0f, 9000.0f,
		{{455.0f, 0.5f, 0.06f}, {1667.0f, 1.0f, 0.05f}, {}, {}}, 2,
		3.0f, 400.0f, 9.340f, 0x5eed9abcu, 0.025f, 0.3f, false};
	return s;
}
inline const ModalSpec& modalRimSpec() {
	// An acoustic rimshot: the stick hits the hoop and the head at once. A pulse strike (the same every hit) rings
	// the hoop (24 resonators from 0.9 to 7 kHz, gone within tens of ms) and the head (the pings: a membrane's
	// first modes, 1 : 1.59 : 2.14 : 2.65 above 185 Hz); the tick is the stick's crack and the noise layer the snare
	// wires. A little drive for the crack. Chosen by ear from three balances (crack, body, dry): this is "body",
	// about half head and half crack in its first 30 ms, with the wires behind.
	static const ModalSpec s = {24, 900.0f, 7000.0f, 2500.0f, 1.0f, 0.2f, 0.09f, 0.5f, 0.00025f, true,
		0.0f, 0.01f, 0.01f, 1000.0f, 0.0f, 5.0f, 0.22f, 2500.0f, 9000.0f, 2.5f, 0.003f, 1000.0f, 12000.0f,
		{{185.0f, 1.3f, 0.16f}, {295.0f, 0.9f, 0.12f}, {396.0f, 0.7f, 0.09f}, {490.0f, 0.6f, 0.07f}}, 4,
		1.5f, 60.0f, 1.407f, 0x5eeddef0u, 0.0f, 0.0f, true};
	return s;
}

inline const ModalTable& machineRimTable() { static const ModalTable t(machineRimSpec()); return t; }
inline const ModalTable& modalRimTable() { static const ModalTable t(modalRimSpec()); return t; }

// Clash's acoustic side: the delay network alone, chosen by ear in steps. A resonator bank under it, at 15 % of the
// power, brought the bell back; the network alone, with its lines as long as at Tune 0 and only its band moved up 10
// semitones, did not (shortening the lines to tune up thins the resonances: at +10, 1413 against 1866). Then a strike
// that is loud at once: the first hit sounded right, hits after it vary, as each strike is new noise (kept so: a real
// cymbal never sounds the same twice; over 8 hits 1 dB in level, up to 7 dB in single third-octave bands).
// Then, against a reference crash: 5 dB louder, the hit 6 dB louder still, and the ringing, which was missing
// completely. A separate layer from 350 Hz up for the hit was tried and did not sound like a cymbal at all. Ringing
// chosen by ear from -4 to +2 dB re the wash: the lightest, and then with even tones (see MetalNetwork). Then, by ear
// in Rack, WASH 6 dB down and DRIVE at 0.5: built in, so WASH at noon gives it.
static constexpr float CRASH_BAND_UP = 1.7817974f;   // +10 semitones
// The level: as loud as the +-5 V allow, for the hit has to stand up to the other drums. A plain hit at drive 0 (12
// hits) is 1.23 V RMS over its first 200 ms at 44.1 and 48 kHz, 1.21 at 96, 1.19 at 192 kHz; the limiter takes off
// 0.8 dB on average there, 3.1 dB at most (48 kHz). At drive 0.5, the default, 1.43 V, 0.5 and 1.8 dB.
// It was 0.57 V, and measured as the ear hears it (A-weighted, first 30 ms) 12 dB under Cruise and under the reference crash.
static constexpr float CRASH_NETWORK_GAIN = 9.179f;

inline const NetworkSpec& networkCrashSpec() {
	// Lengths: primes, about 8700 samples in all, from 5.6 to 60 ms
	static const NetworkSpec s = {
		{167.0f * 1.6f, 293.0f * 1.6f, 461.0f * 1.6f, 659.0f * 1.6f, 887.0f * 1.6f, 1151.0f * 1.6f, 1451.0f * 1.6f, 1787.0f * 1.6f},
		3.3f,                                          // T60
		3500.0f * CRASH_BAND_UP, 9500.0f * CRASH_BAND_UP,
		1.0f, 0.06f,                                   // strike: level, T60
		0.04f, 0.002f, 2.5f,                           // bloom: level, rise, T60
		0.3f,                                          // direct
		1.3532f, 0.0f, 0.25f,                          // hit: wash +7.4 dB, T60
		{{3490.0f, 150.0f, 1.8262f}, {4050.0f, 130.0f, 5.3600f}, {5090.0f, 150.0f, 2.8493f}, {5460.0f, 110.0f, 2.5691f},
		 {5810.0f, 130.0f, 3.4180f}, {6390.0f, 110.0f, 4.2905f}, {6930.0f, 120.0f, 3.8079f}, {7800.0f, 150.0f, 1.9950f},
		 {9400.0f, 190.0f, 2.9036f}, {11350.0f, 150.0f, 1.6737f}},
		{1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f},
		{0.97f, 0.74f, -1.24f, 0.74f, -0.76f, -1.28f, 0.74f, -1.29f},   // found by search, over -24 to -3 semitones
		1.584f,                                        // ringPower: the ringing 2 dB over the wash
		1.0f, 0.0f,                                    // no accent by velocity
		CRASH_NETWORK_GAIN, TONE_OCTAVE, TUNE_PLAIN, {0.0f, 0.0f, 0.0f, 0.0f}, 1.0f, 0.0f};
	return s;
}

// Cruise's acoustic side: a network with delay lines of its own. With the crash's lines the two sounded like the same
// piece of metal, hit differently. Chosen by ear in steps, each time beside the crash: the noisy one that keeps
// sizzling. The ringing is 9 dB under the wash and does not get louder at the hit; when it did, or with short tones
// added, the ride had too much ping. A narrower, lower band than the crash's (centre 6.9 against 9.2 kHz).
// Softer than the crash, as a ride is: a plain hit is 0.46 V RMS over its first 200 ms at drive 0.
inline const NetworkSpec& networkRideSpec() {
	static const NetworkSpec s = {
		// Lines of 3.4 to 27 ms. With up to 61 ms, and one even slope after the hit, it sounded like a room. Now it falls in
		// two stages: the metal, and a thin sizzle under it. Primes by search, for no tone that stands out: the strongest
		// has 3.2 % of the sound.
		{163.0f, 191.0f, 271.0f, 347.0f, 479.0f, 647.0f, 1087.0f, 1301.0f},
		1.1f,                                          // T60 of the metal
		4200.0f, 8500.0f,
		1.0f, 0.02f,                                   // strike: level, T60
		0.08f, 0.002f, 3.0f,                           // bloom, the sizzle: level, rise, T60
		0.5f,                                          // direct
		2.0f, 0.5f, 0.15f,                             // hit: wash +9.5 dB, ringing +3.5 dB, T60
		{{1850.0f, 165.0f, 0.3856f}, {2250.0f, 180.0f, 0.4801f}, {2750.0f, 180.0f, 0.5986f}, {3470.0f, 195.0f, 0.6298f},
		 {4070.0f, 195.0f, 0.5426f}, {4600.0f, 210.0f, 0.4469f}, {5680.0f, 225.0f, 0.3842f}, {6720.0f, 240.0f, 0.3364f},
		 {7860.0f, 255.0f, 0.2954f}, {9640.0f, 285.0f, 0.2513f}},
		{1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
		{1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
		0.126f,                                        // ringPower: the ringing 9 dB under the wash
		RIDE_PLAIN_VELOCITY, 0.9f,                     // an accent's treble +5.6 dB, besides the +5.2 dB of its velocity
		5.370f / RIDE_PLAIN_VELOCITY, TONE_RIDE, TUNE_PLAIN, {0.0f, 0.0f, 0.0f, 0.0f}, 1.0f, 0.0f};
	return s;
}
// Unshut (open hi-hat) and Shut (closed): one piece of metal. They share the acoustic side's stripes of tones.
// Their accent is velocity and drive together.
static constexpr float HAT_PLAIN_VELOCITY = 0.55f;
static constexpr float SHUT_PLAIN_VELOCITY = 0.5f;
// The hats sound so high that an octave up with TONE or TUNE took them past what a grown-up ear hears: 7 dB quieter at
// full, though as loud as before up to 20 kHz. So both move less up, and the gains hold the level as it is heard (A
// weighted, and 12 dB down at 12.5 kHz): within 2 dB over every knob.
static constexpr ToneRange TONE_HAT = {1.5f, 0.25f, 0.5f, 0.2f, 1.2f, -3.5f, 3.0f};
static constexpr ToneRange TONE_HAT_MACHINE = {1.2f, 0.35f, 0.0f, 1.0f, 1.0f, -7.5f, 4.0f};
static constexpr TuneRange TUNE_HAT = {1.0f, 0.4f, -4.5f, 0.0f};
static constexpr TuneRange TUNE_HAT_MACHINE = {0.5f, 0.35f, -2.0f, 1.0f};

inline const MachineSpec& machineUnshutSpec() {
	static const MachineSpec s = {
		{271.3f, 379.7f, 487.1f, 641.9f, 797.3f, 1103.9f},   // a set of its own, as Cruise's
		{{7200.0f, 1.3f, 0.88f, 0.7f}, {10200.0f, 1.2f, 0.8f, 1.0f}, {12000.0f, 0.9f, 0.01f, 0.0f}},   // the last is silent
		2.670f / HAT_PLAIN_VELOCITY, 0.15f, 0.4125f, 0.1f, TONE_HAT_MACHINE, TUNE_HAT_MACHINE};   // hit +3 dB
	return s;
}
// A machine of its own, not Unshut's: with that, the two sides of BLEND were the same kind of short burst. High
// oscillators and no noise, so a few hard tones stand out: the strongest has 15 % of the sound, where Unshut's has 2.
inline const MachineSpec& machineShutSpec() {
	static const MachineSpec s = {
		{732.5f, 1025.2f, 1315.2f, 1733.1f, 2152.7f, 2980.5f},
		{{5600.0f, 1.3f, 0.15f, 0.8f}, {8400.0f, 1.3f, 0.135f, 1.0f}, {12000.0f, 0.9f, 0.01f, 0.0f}},   // the last is silent
		2.163f / SHUT_PLAIN_VELOCITY, 0.0f, 0.4125f, 0.02f,   // hit +3 dB
		{1.2f, 0.35f, 0.0f, 1.0f, 1.0f, -4.5f, 3.5f}, {0.5f, 0.35f, 0.0f, 4.0f}};   // TONE and TUNE, level as heard
	return s;
}
inline const NetworkSpec& networkUnshutSpec() {
	static const NetworkSpec s = {
		// Short lines, 1.4 to 14 ms. With up to 34 ms it sounded like a room: softer at the hit, loudest 20 ms later, and
		// then one even slope. Now it is loudest at the hit, and falls in two stages: the metal, and a thin sizzle under it.
		// Primes by search, for no tone that stands out: the strongest has 2.4 % of the sound.
		{67.0f, 97.0f, 139.0f, 181.0f, 227.0f, 311.0f, 449.0f, 661.0f},
		0.3f,                                          // T60 of the metal
		6500.0f, 14000.0f,
		1.0f, 0.01f,                                   // strike: level, T60
		0.05f, 0.002f, 1.5f,                           // bloom, the sizzle: level, rise, T60
		0.6f,                                          // direct
		2.0f, 1.0f, 0.1f,                              // hit: wash +9.5 dB, ringing +6 dB, T60
		{{4730.0f, 213.1f, 1.4238f}, {5390.0f, 227.5f, 1.3312f}, {6010.0f, 240.2f, 1.4060f}, {6870.0f, 256.8f, 1.6870f},
		 {7480.0f, 268.0f, 1.4890f}, {8290.0f, 282.1f, 1.5420f}, {9170.0f, 296.7f, 1.4464f}, {10350.0f, 315.2f, 1.5760f},
		 {11700.0f, 335.1f, 1.2159f}, {13100.0f, 354.6f, 1.2673f}},
		{1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, -1.0f, -1.0f},
		{1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, -1.0f, -1.0f},
		2.2f,                                          // ringPower as the ear weighs it: LOOSE down turns the ringing up by it
		HAT_PLAIN_VELOCITY, 0.9f,                      // an accent's treble, besides its velocity: as the ride
		5.524f / HAT_PLAIN_VELOCITY, TONE_HAT, TUNE_HAT, {3000.0f, 9000.0f, 1.4f, 1.9f}, 0.55f, 0.0f};
	return s;
}
inline const NetworkSpec& networkShutSpec() {
	static const NetworkSpec s = {
		// Short lines, 1.4 to 12.5 ms. With up to 34 ms the sound stood still for 40 ms, until the longest had played,
		// and then dropped. Primes from a search of 400 sets, for the one without a tone that stands out.
		{67.0f, 83.0f, 137.0f, 167.0f, 227.0f, 359.0f, 463.0f, 601.0f},
		0.1125f,                                       // T60
		6500.0f, 14000.0f,
		1.0f, 0.008f,                                  // strike: level, T60
		0.03f, 0.002f, 0.09f,                          // bloom: level, rise, T60
		0.5f,                                          // direct
		1.0f, 0.0f, 0.03f,                             // hit: wash +6 dB, T60
		{{4730.0f, 213.1f, 3.0380f}, {5390.0f, 227.5f, 2.6880f}, {6010.0f, 240.2f, 2.8593f}, {6870.0f, 256.8f, 2.4077f},
		 {7480.0f, 268.0f, 2.3829f}, {8290.0f, 282.1f, 1.8955f}, {9170.0f, 296.7f, 2.6852f}, {10350.0f, 315.2f, 3.0645f},
		 {11700.0f, 335.1f, 3.5971f}, {13100.0f, 354.6f, 2.4288f}},   // Unshut's stripes
		{1.0f, -1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
		{1.0f, -1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
		4.0f,                                          // ringPower, as Unshut
		SHUT_PLAIN_VELOCITY, 0.9f,
		5.369f / SHUT_PLAIN_VELOCITY, TONE_HAT, TUNE_HAT, {3000.0f, 9000.0f, 0.45f, 2.5f}, 0.6f, 0.015f};
	return s;
}

/// The acoustic side of the cymbals and hi-hats, as an engine of BlendVoice: the delay network.
struct NetworkEngine {
	MetalNetwork network;
	bool sounding = false;

	void init(const NetworkSpec* s, float rate, uint32_t seed) { network.init(s, rate, seed); }
	void setSampleRate(float rate) { network.setSampleRate(rate); }
	void setTuneDecay(float t, float d) { network.setTuneDecay(t, d); }
	void setTone(float t) { network.setTone(t); }
	void setAmounts(float bloom, float wash, float ping) { network.setAmounts(bloom, wash, ping); }
	void hit(float velocity) { network.hit(velocity); sounding = true; }
	void raiseVelocity(float velocity) { network.raiseVelocity(velocity); }
	void scale(float g) { network.scale(g); }
	void clear() { network.clear(); sounding = false; }
	inline float process() {
		const float y = network.process();
		sounding = network.sounding;
		return y;
	}
};

using CymbalVoice = BlendVoice<MachineVoice, NetworkEngine>;   // Cruise, Unshut, Shut
using ClashVoice = CymbalVoice;
using RimVoice = BlendVoice<ModalVoice, ModalVoice>;

// A voice of each drum, ready to play. Two seeds: the machine's oscillator phases (or the machine rim's noise) and
// the modal engine's noise.
inline void initClash(ClashVoice& v, float rate, uint32_t seedA, uint32_t seedB) {
	v.a.init(&machineCrashSpec(), rate, seedA);
	v.b.init(&networkCrashSpec(), rate, seedB);
	v.setSampleRate(rate);
}
inline void initCruise(CymbalVoice& v, float rate, uint32_t seedA, uint32_t seedB) {
	v.a.init(&machineRideSpec(), rate, seedA);
	v.b.init(&networkRideSpec(), rate, seedB);
	v.setSampleRate(rate);
}
inline void initUnshut(CymbalVoice& v, float rate, uint32_t seedA, uint32_t seedB) {
	v.a.init(&machineUnshutSpec(), rate, seedA);
	v.b.init(&networkUnshutSpec(), rate, seedB);
	v.setSampleRate(rate);
}
inline void initShut(CymbalVoice& v, float rate, uint32_t seedA, uint32_t seedB) {
	v.a.init(&machineShutSpec(), rate, seedA);
	v.b.init(&networkShutSpec(), rate, seedB);
	v.setSampleRate(rate);
}
inline void initEdgy(RimVoice& v, float rate, uint32_t seedA, uint32_t seedB) {
	v.a.init(&machineRimSpec(), &machineRimTable(), rate, seedA);
	v.b.init(&modalRimSpec(), &modalRimTable(), rate, seedB);
	v.setSampleRate(rate);
}

} // namespace metal