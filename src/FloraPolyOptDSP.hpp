#pragma once

#include "FloraPolyDSP.hpp"

#include <array>
#include <cstring>

/*
    FloraPolyOpt - CPU-optimized DSP core for the polyphonic Flora filter.
    Based on Autinn Flora, Copyright (C) 2021 Nikolai V. Chr.
    Optimizations Copyright (C) 2026 Vospi.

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
*/

namespace florapoly {

/**
 * Experimental scalar optimization, not used by the shipping SIMD module:
 * the original tanh_fast_high() is a rational approximation with a float
 * division, which is the most expensive operation in the oversampled ladder.
 * This table stores the exactly same polynomial function and interpolates it
 * linearly. With 4096 intervals the maximum approximation error is below
 * 1e-6, i.e. far below audio resolution, while removing the division.
 * Benchmarks showed no meaningful speedup over the polynomial on x86_64, so
 * FloraPolyOpt uses the vectorized polynomial instead.
 */
struct TanhLUT {
	static constexpr int SIZE = 4096;
	static constexpr float MIN = -4.97f;
	static constexpr float MAX = 4.97f;
	float values[SIZE + 1];

	TanhLUT() {
		const float range = MAX - MIN;
		for (int i = 0; i <= SIZE; i++) {
			values[i] = tanh_fast_high(MIN + range * float(i) / float(SIZE));
		}
	}

	float eval(float x) const {
		if (x != x)
			return x;
		if (x <= MIN)
			return values[0];
		if (x >= MAX)
			return values[SIZE];
		const float pos = (x - MIN) * (float(SIZE) / (MAX - MIN));
		int index = int(pos);
		if (index < 0)
			index = 0;
		if (index >= SIZE)
			index = SIZE - 1;
		const float frac = pos - float(index);
		return values[index] + frac * (values[index + 1] - values[index]);
	}
};

inline float tanh_fast_high_lut(float x) {
	static const TanhLUT table;
	return table.eval(x);
}

/**
 * Resampler kernels are identical for every voice, so compute them once and
 * share them. The original Rack classes store a private copy per instance.
 */
template <int OVERSAMPLE, int QUALITY>
struct OptKernels {
	static std::array<float, OVERSAMPLE * QUALITY> makeKernel() {
		std::array<float, OVERSAMPLE * QUALITY> kernel;
		rack::dsp::boxcarLowpassIR(kernel.data(), OVERSAMPLE * QUALITY, 0.9f * 0.5f / OVERSAMPLE);
		rack::dsp::blackmanHarrisWindow(kernel.data(), OVERSAMPLE * QUALITY);
		return kernel;
	}

	static const std::array<float, OVERSAMPLE * QUALITY> &kernel() {
		static const std::array<float, OVERSAMPLE * QUALITY> kernel = makeKernel();
		return kernel;
	}

	static std::array<std::array<float, QUALITY>, OVERSAMPLE> makePhases() {
		std::array<std::array<float, QUALITY>, OVERSAMPLE> phases;
		const auto &kernel = OptKernels::kernel();
		for (int i = 0; i < OVERSAMPLE; i++) {
			for (int j = 0; j < QUALITY; j++) {
				phases[i][j] = kernel[OVERSAMPLE * j + i];
			}
		}
		return phases;
	}

	static const std::array<std::array<float, QUALITY>, OVERSAMPLE> &phases() {
		static const std::array<std::array<float, QUALITY>, OVERSAMPLE> phases = makePhases();
		return phases;
	}
};

/** Bit-exact replacement for rack::dsp::Upsampler with the modulo loop removed. */
template <int OVERSAMPLE, int QUALITY>
struct OptUpsampler {
	float inBuffer[QUALITY] = {};
	int inIndex = 0;

	void reset() {
		inIndex = 0;
		std::memset(inBuffer, 0, sizeof(inBuffer));
	}

	void process(float in, float *out) {
		inBuffer[inIndex] = OVERSAMPLE * in;
		inIndex++;
		if (inIndex >= QUALITY)
			inIndex = 0;

		const auto &phases = OptKernels<OVERSAMPLE, QUALITY>::phases();
		const unsigned mask = unsigned(QUALITY - 1);
		for (int i = 0; i < OVERSAMPLE; i++) {
			float y = 0.0f;
			unsigned index = unsigned(inIndex) - 1u;
			const auto &phase = phases[i];
			for (int j = 0; j < QUALITY; j++) {
				y += phase[j] * inBuffer[index & mask];
				index--;
			}
			out[i] = y;
		}
	}
};

/** Bit-exact replacement for rack::dsp::Decimator with the modulo loop removed. */
template <int OVERSAMPLE, int QUALITY>
struct OptDecimator {
	float inBuffer[OVERSAMPLE * QUALITY] = {};
	int inIndex = 0;

	void reset() {
		inIndex = 0;
		std::memset(inBuffer, 0, sizeof(inBuffer));
	}

	float process(float *in) {
		std::memcpy(&inBuffer[inIndex], in, OVERSAMPLE * sizeof(float));
		inIndex += OVERSAMPLE;
		if (inIndex >= OVERSAMPLE * QUALITY)
			inIndex -= OVERSAMPLE * QUALITY;

		const auto &kernel = OptKernels<OVERSAMPLE, QUALITY>::kernel();
		const unsigned mask = unsigned(OVERSAMPLE * QUALITY - 1);
		float out = 0.0f;
		unsigned index = unsigned(inIndex) - 1u;
		for (int i = 0; i < OVERSAMPLE * QUALITY; i++) {
			out += kernel[i] * inBuffer[index & mask];
			index--;
		}
		return out;
	}
};

/** One independent 4-pole ladder filter with LUT tanh and shared kernels. */
struct OptLadderChannel {
	double y_a = 0.0;
	double y_b = 0.0;
	double y_c = 0.0;
	double y_d = 0.0;
	float W_a = 0.0f;
	float W_b = 0.0f;
	float W_c = 0.0f;

	double y_a_prev = 0.0;
	double y_b_prev = 0.0;
	double y_c_prev = 0.0;
	double y_d_prev = 0.0;
	double y_d_prev_prev = 0.0;

	float W_a_prev = 0.0f;
	float W_b_prev = 0.0f;
	float W_c_prev = 0.0f;

	OptUpsampler<OVERSAMPLE2, 16> upsampler2;
	OptDecimator<OVERSAMPLE2, 16> decimator2;
	OptUpsampler<OVERSAMPLE4, 16> upsampler4;
	OptDecimator<OVERSAMPLE4, 16> decimator4;
	OptUpsampler<OVERSAMPLE8, 16> upsampler8;
	OptDecimator<OVERSAMPLE8, 16> decimator8;

	void resetState() {
		y_a = 0.0; y_b = 0.0; y_c = 0.0; y_d = 0.0;
		W_a = 0.0f; W_b = 0.0f; W_c = 0.0f;
		y_a_prev = 0.0; y_b_prev = 0.0; y_c_prev = 0.0;
		y_d_prev = 0.0; y_d_prev_prev = 0.0;
		W_a_prev = 0.0f; W_b_prev = 0.0f; W_c_prev = 0.0f;
	}

	void reset() {
		resetState();
		upsampler2.reset(); decimator2.reset();
		upsampler4.reset(); decimator4.reset();
		upsampler8.reset(); decimator8.reset();
	}

	float process(float in, float g, float Gres, float r, float inv_drive, int oversample) {
		float inInter[OVERSAMPLE8];
		float outBuf[OVERSAMPLE8];

		if (oversample == OVERSAMPLE2) {
			upsampler2.process(in, inInter);
		}
		else if (oversample == OVERSAMPLE4) {
			upsampler4.process(in, inInter);
		}
		else if (oversample == OVERSAMPLE8) {
			upsampler8.process(in, inInter);
		}
		else {
			inInter[0] = in;
		}

		const int steps = oversample > 1 ? oversample : 1;
		for (int i = 0; i < steps; i++) {
			float x = inInter[i] - float(2.0 * r * Gres * (y_d_prev + y_d_prev_prev)) + 1e-9f;

			y_a = y_a_prev + g * (tanh_fast_high_lut(x * INV_VT) - W_a_prev);
			W_a = tanh_fast_high_lut(float(y_a * INV_VT));
			y_b = y_b_prev + g * (W_a - W_b_prev);
			W_b = tanh_fast_high_lut(float(y_b * INV_VT));
			y_c = y_c_prev + g * (W_b - W_c_prev);
			W_c = tanh_fast_high_lut(float(y_c * INV_VT));
			y_d = y_d_prev + g * (W_c - tanh_fast_high_lut(float(y_d_prev * INV_VT)));

			y_d_prev_prev = y_d_prev;
			y_a_prev = y_a;
			y_b_prev = y_b;
			y_c_prev = y_c;
			y_d_prev = y_d;

			W_a_prev = W_a;
			W_b_prev = W_b;
			W_c_prev = W_c;

			outBuf[i] = (float)y_d;
		}

		float out;
		if (oversample == OVERSAMPLE2) {
			out = decimator2.process(outBuf);
		}
		else if (oversample == OVERSAMPLE4) {
			out = decimator4.process(outBuf);
		}
		else if (oversample == OVERSAMPLE8) {
			out = decimator8.process(outBuf);
		}
		else {
			out = outBuf[0];
		}

		if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
			out = 0.0f;
			resetState();
		}
		return out / inv_drive;
	}
};

struct OptVoice {
	OptLadderChannel left;
	OptLadderChannel right;

	float g = 0.0f;
	float Gres = 1.0f;
	float F_c_prev = 0.0f;
	float F_s_prev = 0.0f;

	void reset() {
		left.reset();
		right.reset();
		g = 0.0f;
		Gres = 1.0f;
		F_c_prev = 0.0f;
		F_s_prev = 0.0f;
	}

	void updateCoefficients(float F_c, float F_s) {
		if (F_c != F_c_prev || F_s != F_s_prev) {
			const double w_c = double(2.0 * M_PI * F_c / F_s);
			g = float(V_T * (0.0008116984 + w_c * (0.9724111 + w_c * (-0.5077766 + w_c * 0.1534058))));
			Gres = float(1.037174 + w_c * (3.606925 + w_c * (7.074555 + w_c * (-18.14674 + w_c * 9.364587))));
		}
		F_c_prev = F_c;
		F_s_prev = F_s;
	}
};

/** Vectorized tanh_fast_high over 4 voices. */
inline rack::simd::float_4 tanh4(rack::simd::float_4 x) {
	x = rack::simd::clamp(x, -4.97f, 4.97f);
	const rack::simd::float_4 x2 = x * x;
	const rack::simd::float_4 a = x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)));
	const rack::simd::float_4 b = 135135.0f + x2 * (62370.0f + x2 * (3150.0f + x2 * 28.0f));
	return a / b;
}

/** Four independent ladder filters processed in parallel, one per SIMD lane. */
struct OptLadder4 {
	rack::simd::float_4 y_a = 0.0f, y_b = 0.0f, y_c = 0.0f, y_d = 0.0f;
	rack::simd::float_4 W_a = 0.0f, W_b = 0.0f, W_c = 0.0f;

	rack::simd::float_4 y_a_prev = 0.0f, y_b_prev = 0.0f, y_c_prev = 0.0f;
	rack::simd::float_4 y_d_prev = 0.0f, y_d_prev_prev = 0.0f;
	rack::simd::float_4 W_a_prev = 0.0f, W_b_prev = 0.0f, W_c_prev = 0.0f;

	void reset() {
		y_a = 0.0f; y_b = 0.0f; y_c = 0.0f; y_d = 0.0f;
		W_a = 0.0f; W_b = 0.0f; W_c = 0.0f;
		y_a_prev = 0.0f; y_b_prev = 0.0f; y_c_prev = 0.0f;
		y_d_prev = 0.0f; y_d_prev_prev = 0.0f;
		W_a_prev = 0.0f; W_b_prev = 0.0f; W_c_prev = 0.0f;
	}

	void resetLane(int lane) {
		y_a[lane] = 0.0f; y_b[lane] = 0.0f; y_c[lane] = 0.0f; y_d[lane] = 0.0f;
		W_a[lane] = 0.0f; W_b[lane] = 0.0f; W_c[lane] = 0.0f;
		y_a_prev[lane] = 0.0f; y_b_prev[lane] = 0.0f; y_c_prev[lane] = 0.0f;
		y_d_prev[lane] = 0.0f; y_d_prev_prev[lane] = 0.0f;
		W_a_prev[lane] = 0.0f; W_b_prev[lane] = 0.0f; W_c_prev[lane] = 0.0f;
	}

	void copyLaneFrom(const OptLadder4 &source, int sourceLane, int destLane) {
		y_a[destLane] = source.y_a[sourceLane];
		y_b[destLane] = source.y_b[sourceLane];
		y_c[destLane] = source.y_c[sourceLane];
		y_d[destLane] = source.y_d[sourceLane];
		W_a[destLane] = source.W_a[sourceLane];
		W_b[destLane] = source.W_b[sourceLane];
		W_c[destLane] = source.W_c[sourceLane];
		y_a_prev[destLane] = source.y_a_prev[sourceLane];
		y_b_prev[destLane] = source.y_b_prev[sourceLane];
		y_c_prev[destLane] = source.y_c_prev[sourceLane];
		y_d_prev[destLane] = source.y_d_prev[sourceLane];
		y_d_prev_prev[destLane] = source.y_d_prev_prev[sourceLane];
		W_a_prev[destLane] = source.W_a_prev[sourceLane];
		W_b_prev[destLane] = source.W_b_prev[sourceLane];
		W_c_prev[destLane] = source.W_c_prev[sourceLane];
	}

	rack::simd::float_4 step(const rack::simd::float_4 &in, const rack::simd::float_4 &g,
		const rack::simd::float_4 &Gres, const rack::simd::float_4 &r) {
		const rack::simd::float_4 invVt = INV_VT;
		rack::simd::float_4 x = in - (2.0f * r * Gres * (y_d_prev + y_d_prev_prev)) + 1e-9f;

		y_a = y_a_prev + g * (tanh4(x * invVt) - W_a_prev);
		W_a = tanh4(y_a * invVt);
		y_b = y_b_prev + g * (W_a - W_b_prev);
		W_b = tanh4(y_b * invVt);
		y_c = y_c_prev + g * (W_b - W_c_prev);
		W_c = tanh4(y_c * invVt);
		y_d = y_d_prev + g * (W_c - tanh4(y_d_prev * invVt));

		y_d_prev_prev = y_d_prev;
		y_a_prev = y_a;
		y_b_prev = y_b;
		y_c_prev = y_c;
		y_d_prev = y_d;

		W_a_prev = W_a;
		W_b_prev = W_b;
		W_c_prev = W_c;

		return y_d;
	}
};

/** Per-voice resamplers and filter coefficients for the SIMD module. */
struct OptVoiceIO {
	rack::dsp::Upsampler<OVERSAMPLE2, 16> upsamplerL2, upsamplerR2;
	rack::dsp::Decimator<OVERSAMPLE2, 16> decimatorL2, decimatorR2;
	rack::dsp::Upsampler<OVERSAMPLE4, 16> upsamplerL4, upsamplerR4;
	rack::dsp::Decimator<OVERSAMPLE4, 16> decimatorL4, decimatorR4;
	rack::dsp::Upsampler<OVERSAMPLE8, 16> upsamplerL8, upsamplerR8;
	rack::dsp::Decimator<OVERSAMPLE8, 16> decimatorL8, decimatorR8;

	float g = 0.0f;
	float Gres = 1.0f;
	float F_c_prev = 0.0f;
	float F_s_prev = 0.0f;

	void reset() {
		upsamplerL2.reset(); upsamplerR2.reset();
		decimatorL2.reset(); decimatorR2.reset();
		upsamplerL4.reset(); upsamplerR4.reset();
		decimatorL4.reset(); decimatorR4.reset();
		upsamplerL8.reset(); upsamplerR8.reset();
		decimatorL8.reset(); decimatorR8.reset();
		g = 0.0f;
		Gres = 1.0f;
		F_c_prev = 0.0f;
		F_s_prev = 0.0f;
	}

	void updateCoefficients(float F_c, float F_s) {
		if (F_c != F_c_prev || F_s != F_s_prev) {
			const double w_c = double(2.0 * M_PI * F_c / F_s);
			g = float(V_T * (0.0008116984 + w_c * (0.9724111 + w_c * (-0.5077766 + w_c * 0.1534058))));
			Gres = float(1.037174 + w_c * (3.606925 + w_c * (7.074555 + w_c * (-18.14674 + w_c * 9.364587))));
		}
		F_c_prev = F_c;
		F_s_prev = F_s;
	}
};

} // namespace florapoly
