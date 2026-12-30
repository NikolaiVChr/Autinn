#pragma once
#include <rack.hpp>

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
 * Drop-in replacements for Rack's dsp::Upsampler and dsp::Decimator (float), using the same kernel and giving the
 * same result. They are faster in exchange for using twice the memory for history, which matters when many
 * instances run per sample: measured 1.4x to 3.5x, more for longer kernels.
 *
 * Rack's versions keep a ring buffer and wrap its index for every tap, which keeps them simple. These keep their
 * history twice in a row, newest first, so every output is one contiguous dot product that the compiler can
 * vectorize.
 *
 * The output is the same as Rack's within float rounding (at most about 3e-7 of the signal's peak), as the
 * products get added in another order (the compiler vectorizes the sums).
 *
 * OVERSAMPLE: the factor. QUALITY: taps per phase (the kernel is OVERSAMPLE * QUALITY long).
 * cutoff: as Rack's, relative to the original Nyquist frequency (0.9 = 90 %, Rack's default). Set it when
 * constructing, or later with setCutoff() (not on the audio thread: it works the kernel out again, with sin/cos).
 */

template <int OVERSAMPLE, int QUALITY>
struct FastUpsampler {
	static constexpr int LENGTH = OVERSAMPLE * QUALITY;

	float phaseKernel[OVERSAMPLE][QUALITY];// kernel[OVERSAMPLE * j + i] as phaseKernel[i][j]
	float history[2 * QUALITY] = {};// history[pos + j]: the input j samples ago (times OVERSAMPLE), twice in a row
	int pos = 0;

	FastUpsampler(const float cutoff = 0.9f) {
		setCutoff(cutoff);
	}

	void setCutoff(const float cutoff) {
		float kernel[LENGTH];
		rack::dsp::boxcarLowpassIR(kernel, LENGTH, cutoff * 0.5f / OVERSAMPLE);
		rack::dsp::blackmanHarrisWindow(kernel, LENGTH);
		for (int i = 0; i < OVERSAMPLE; i++) {
			for (int j = 0; j < QUALITY; j++) {
				phaseKernel[i][j] = kernel[OVERSAMPLE * j + i];
			}
		}
	}

	void reset() {
		for (float& h : history) {
			h = 0.f;
		}
		pos = 0;
	}

	/** `out` must be length OVERSAMPLE */
	void process(const float in, float* out) {
		pos = (pos == 0) ? QUALITY - 1 : pos - 1;
		history[pos] = history[pos + QUALITY] = OVERSAMPLE * in;// zero-stuffed, as Rack's
		const float* h = &history[pos];
		for (int i = 0; i < OVERSAMPLE; i++) {
			float y = 0.f;
			for (int j = 0; j < QUALITY; j++) {
				y += phaseKernel[i][j] * h[j];
			}
			out[i] = y;
		}
	}
};

template <int OVERSAMPLE, int QUALITY>
struct FastDecimator {
	static constexpr int LENGTH = OVERSAMPLE * QUALITY;

	float kernel[LENGTH];
	float history[2 * LENGTH] = {};// history[pos + i]: the input i (oversampled) samples ago, twice in a row
	int pos = 0;

	FastDecimator(const float cutoff = 0.9f) {
		setCutoff(cutoff);
	}

	void setCutoff(const float cutoff) {
		rack::dsp::boxcarLowpassIR(kernel, LENGTH, cutoff * 0.5f / OVERSAMPLE);
		rack::dsp::blackmanHarrisWindow(kernel, LENGTH);
	}

	void reset() {
		for (float& h : history) {
			h = 0.f;
		}
		pos = 0;
	}

	/** `in` must be length OVERSAMPLE, oldest first */
	float process(const float* in) {
		for (int i = 0; i < OVERSAMPLE; i++) {
			pos = (pos == 0) ? LENGTH - 1 : pos - 1;
			history[pos] = history[pos + LENGTH] = in[i];
		}
		const float* h = &history[pos];
		float out = 0.f;
		for (int i = 0; i < LENGTH; i++) {
			out += kernel[i] * h[i];
		}
		return out;
	}
};

/**
 * A decimator by 2 as FastDecimator<2, Q> (Rack's kernel: windowed sinc), but one tap shorter, so that the drive's
 * whole chain (upsampler, ADAA, this) delays by a whole number of samples: measured with an impulse, 15.000 with
 * this and 15.250 with FastDecimator<2, 16>, symmetric about 15 to 5e-8. A dry signal can then be delayed to line
 * up with the driven one exactly, at all frequencies; no plain delay can match 15.25.
 * In 2x samples: upsampler 15.5, ADAA 0.5, this QUALITY - 1, and its newest input is half a sample after the
 * voice's, which takes one off: (15.5 + 0.5 + 15 - 1) / 2 = 15.
 */
template <int QUALITY>
struct OddDecimator2 {
	static constexpr int LENGTH = 2 * QUALITY - 1;

	float kernel[LENGTH];
	float history[2 * LENGTH] = {};// history[pos + i]: the input i (oversampled) samples ago, twice in a row
	int pos = 0;

	explicit OddDecimator2(const float cutoff) {
		rack::dsp::boxcarLowpassIR(kernel, LENGTH, cutoff * 0.25f);
		rack::dsp::blackmanHarrisWindow(kernel, LENGTH);
	}

	void reset() {
		for (float& h : history) h = 0.0f;
		pos = 0;
	}

	/// `in`: two oversampled samples, oldest first.
	float process(const float* in) {
		for (int i = 0; i < 2; i++) {
			pos = (pos == 0) ? LENGTH - 1 : pos - 1;
			history[pos] = history[pos + LENGTH] = in[i];
		}
		const float* h = &history[pos];
		float out = 0.0f;
		for (int i = 0; i < LENGTH; i++) out += kernel[i] * h[i];
		return out;
	}
};