#pragma once

#include <rack.hpp>
#include <cmath>
#include <cstring>

/*
    FloraPoly - polyphonic fork of Autinn Flora
    Original: Autinn VCV Rack Plugin, Copyright (C) 2021 Nikolai V. Chr.
    Modified 2026 by Vospi: per-voice filter state, polyphonic channel routing.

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

static constexpr float VCV_TO_MOOG = 0.18f;
static constexpr float INPUT_TO_CAPACITOR = 0.05f;
static constexpr float DRIVE_MAX = 4.0f;
static constexpr float FREQ_MIN = 20.0f;
static constexpr float FREQ_MAX = 18000.0f;
static constexpr float RESONANCE_MAX = 1.0f;
static constexpr float V_T = 2.0f * 0.026f;
static constexpr float INV_VT = 1.0f / V_T;

static constexpr int OVERSAMPLE2 = 2;
static constexpr int OVERSAMPLE4 = 4;
static constexpr int OVERSAMPLE8 = 8;

enum ChannelMode {
	CHANNEL_MODE_AUDIO = 0,
	CHANNEL_MODE_CV = 1,
};

inline int clampChannelCount(int channels) {
	if (channels < 1)
		return 1;
	if (channels > rack::engine::PORT_MAX_CHANNELS)
		return rack::engine::PORT_MAX_CHANNELS;
	return channels;
}

/** Number of output channels selected by the module's context-menu mode. */
inline int selectOutputChannels(int mode, int audioChannels, int cvChannels) {
	return clampChannelCount(mode == CHANNEL_MODE_CV ? cvChannels : audioChannels);
}

inline float toExp(float x) {
	static const float LOG_FREQ_RANGE = logf(FREQ_MAX / FREQ_MIN);
	return FREQ_MIN * expf(x * LOG_FREQ_RANGE);
}

inline float tanh_fast_high(float x) {
	// 7 divisions in Lambert's continued fraction series expansion
	x = rack::clamp(x, -4.97f, 4.97f);
	const float x2 = x * x;
	const float a = x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)));
	const float b = 135135.0f + x2 * (62370.0f + x2 * (3150.0f + x2 * 28.0f));
	return a / b;
}

/** One independent 4-pole transistor ladder filter (one voice, one side). */
struct LadderChannel {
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

	rack::dsp::Upsampler<OVERSAMPLE2, 16> upsampler2;
	rack::dsp::Decimator<OVERSAMPLE2, 16> decimator2;
	rack::dsp::Upsampler<OVERSAMPLE4, 16> upsampler4;
	rack::dsp::Decimator<OVERSAMPLE4, 16> decimator4;
	rack::dsp::Upsampler<OVERSAMPLE8, 16> upsampler8;
	rack::dsp::Decimator<OVERSAMPLE8, 16> decimator8;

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
			// x is the voltage over the capacitor in the first stage:
			float x = inInter[i] - float(2.0 * r * Gres * (y_d_prev + y_d_prev_prev)) + 1e-9f;

			// 1st transistor stage:
			y_a = y_a_prev + g * (tanh_fast_high(x * INV_VT) - W_a_prev);
			W_a = tanh_fast_high(float(y_a * INV_VT));
			// 2nd transistor stage:
			y_b = y_b_prev + g * (W_a - W_b_prev);
			W_b = tanh_fast_high(float(y_b * INV_VT));
			// 3rd transistor stage:
			y_c = y_c_prev + g * (W_b - W_c_prev);
			W_c = tanh_fast_high(float(y_c * INV_VT));
			// 4th transistor stage:
			y_d = y_d_prev + g * (W_c - tanh_fast_high(float(y_d_prev * INV_VT)));

			// record stuff for next step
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

/** One polyphonic voice: independent ladder filter per audio port (L/R). */
struct Voice {
	LadderChannel left;
	LadderChannel right;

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
			// new auto tuned g for cutoff 4th order
			g = float(V_T * (0.0008116984 + w_c * (0.9724111 + w_c * (-0.5077766 + w_c * 0.1534058))));
			Gres = float(1.037174 + w_c * (3.606925 + w_c * (7.074555 + w_c * (-18.14674 + w_c * 9.364587))));
		}
		F_c_prev = F_c;
		F_s_prev = F_s;
	}
};

} // namespace florapoly
