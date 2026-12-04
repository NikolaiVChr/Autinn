#pragma once

#include "FloraPolyOptDSP.hpp"

#include <array>

/*
    FaunaPoly - polyphonic fork of Autinn Fauna
    Original: Autinn VCV Rack Plugin, Copyright (C) 2026 Nikolai V. Chr.
    Polyphonic fork and SIMD optimization: Copyright (C) 2026 Vospi.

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

namespace faunapoly {

static constexpr float FREQ_MIN = 20.0f;
static constexpr float FREQ_MAX = 20000.0f;
static constexpr float DRIVE_MAX = 4.0f;
static constexpr float RESONANCE_MAX = 1.0f;
static constexpr float V_T = 2.0f * 0.026f;
static constexpr float INV_VT = 1.0f / V_T;
static constexpr int OVERSAMPLE = 2;

inline float toExp(float x) {
	static const float LOG_FREQ_RANGE = logf(FREQ_MAX / FREQ_MIN);
	return FREQ_MIN * expf(x * LOG_FREQ_RANGE);
}

/** Four independent zero-delay-feedback ladder filters, one per SIMD lane. */
struct FaunaLadder4 {
	rack::simd::float_4 s1 = 0.0f, s2 = 0.0f, s3 = 0.0f, s4 = 0.0f;

	void reset() {
		s1 = 0.0f;
		s2 = 0.0f;
		s3 = 0.0f;
		s4 = 0.0f;
	}

	void resetLane(int lane) {
		s1[lane] = 0.0f;
		s2[lane] = 0.0f;
		s3[lane] = 0.0f;
		s4[lane] = 0.0f;
	}

	void copyLaneFrom(const FaunaLadder4 &source, int sourceLane, int destLane) {
		s1[destLane] = source.s1[sourceLane];
		s2[destLane] = source.s2[sourceLane];
		s3[destLane] = source.s3[sourceLane];
		s4[destLane] = source.s4[sourceLane];
	}

	rack::simd::float_4 step(const rack::simd::float_4 &in,
		const rack::simd::float_4 &onePlusG,
		const rack::simd::float_4 &G,
		const rack::simd::float_4 &G2,
		const rack::simd::float_4 &G3,
		const rack::simd::float_4 &G4,
		const rack::simd::float_4 &k,
		const rack::simd::float_4 &onePlusKG4) {
		const rack::simd::float_4 S1 = s1 / onePlusG;
		const rack::simd::float_4 S2 = s2 / onePlusG;
		const rack::simd::float_4 S3 = s3 / onePlusG;
		const rack::simd::float_4 S4 = s4 / onePlusG;

		const rack::simd::float_4 driveIn = in * INV_VT;

		const rack::simd::float_4 feedbackLinear =
			(G4 * driveIn + G3 * S1 + G2 * S2 + G * S3 + S4) / onePlusKG4;
		const rack::simd::float_4 feedback = rack::simd::clamp(feedbackLinear, -2.0f, 2.0f);
		const rack::simd::float_4 x = driveIn - k * feedback;

		const rack::simd::float_4 y0 = florapoly::tanh4(x);
		const rack::simd::float_4 v1 = (y0 - s1) * G;
		const rack::simd::float_4 y1 = s1 + v1;
		s1 = 2.0f * y1 - s1;

		const rack::simd::float_4 y1Sat = florapoly::tanh4(y1);
		const rack::simd::float_4 v2 = (y1Sat - s2) * G;
		const rack::simd::float_4 y2 = s2 + v2;
		s2 = 2.0f * y2 - s2;

		const rack::simd::float_4 y2Sat = florapoly::tanh4(y2);
		const rack::simd::float_4 v3 = (y2Sat - s3) * G;
		const rack::simd::float_4 y3 = s3 + v3;
		s3 = 2.0f * y3 - s3;

		const rack::simd::float_4 y3Sat = florapoly::tanh4(y3);
		const rack::simd::float_4 v4 = (y3Sat - s4) * G;
		const rack::simd::float_4 y4 = s4 + v4;
		s4 = 2.0f * y4 - s4;

		return y4 * V_T;
	}
};

/** Per-voice resamplers and coefficients for the SIMD Fauna. */
struct FaunaVoiceIO {
	rack::dsp::Upsampler<OVERSAMPLE, 8> upsamplerL;
	rack::dsp::Decimator<OVERSAMPLE, 8> decimatorL;
	rack::dsp::Upsampler<OVERSAMPLE, 8> upsamplerR;
	rack::dsp::Decimator<OVERSAMPLE, 8> decimatorR;

	float g = 0.0f;
	float G = 0.0f;
	float G2 = 0.0f;
	float G3 = 0.0f;
	float G4 = 0.0f;
	float k = 0.0f;
	float onePlusG = 1.0f;
	float onePlusKG4 = 1.0f;
	float F_c_prev = 0.0f;
	float F_s_prev = 0.0f;

	void reset() {
		upsamplerL.reset();
		decimatorL.reset();
		upsamplerR.reset();
		decimatorR.reset();
		g = G = G2 = G3 = G4 = k = 0.0f;
		onePlusG = onePlusKG4 = 1.0f;
		F_c_prev = 0.0f;
		F_s_prev = 0.0f;
	}

	void update(float F_c, float F_s, float r) {
		if (F_c != F_c_prev || F_s != F_s_prev) {
			g = std::tan(float(M_PI) * F_c / F_s);
			G = g / (1.0f + g);
			G2 = G * G;
			G3 = G2 * G;
			G4 = G3 * G;
		}
		k = 4.0f * r;
		onePlusG = 1.0f + g;
		onePlusKG4 = 1.0f + k * G4;
		F_c_prev = F_c;
		F_s_prev = F_s;
	}
};

} // namespace faunapoly
