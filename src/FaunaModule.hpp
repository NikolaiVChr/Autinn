#pragma once

#include "FaunaPolyDSP.hpp"

#include <algorithm>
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

struct FaunaCoeffs {
	rack::simd::float_4 onePlusG = 0.0f;
	rack::simd::float_4 G = 0.0f;
	rack::simd::float_4 G2 = 0.0f;
	rack::simd::float_4 G3 = 0.0f;
	rack::simd::float_4 G4 = 0.0f;
	rack::simd::float_4 k = 0.0f;
	rack::simd::float_4 onePlusKG4 = 0.0f;

	void setLane(int lane, const faunapoly::FaunaVoiceIO &io) {
		onePlusG[lane] = io.onePlusG;
		G[lane] = io.G;
		G2[lane] = io.G2;
		G3[lane] = io.G3;
		G4[lane] = io.G4;
		k[lane] = io.k;
		onePlusKG4[lane] = io.onePlusKG4;
	}
};

struct Fauna : Module {
	enum ParamIds {
		CUTOFF_PARAM,
		CUTOFF_INFL_PARAM,
		RESONANCE_PARAM,
		RESONANCE_INFL_PARAM,
		DRIVE_PARAM,
		DRIVE_INFL_PARAM,
		NUM_PARAMS
	};
	enum InputIds {
		FAUNA_INPUT,
		CUTOFF_INPUT,
		RESONANCE_INPUT,
		DRIVE_INPUT,
		FAUNA_INPUT2,
		NUM_INPUTS
	};
	enum OutputIds {
		FAUNA_OUTPUT,
		FAUNA_OUTPUT2,
		NUM_OUTPUTS
	};
	enum LightIds {
		NUM_LIGHTS
	};

	static constexpr int MAX_VOICES = rack::engine::PORT_MAX_CHANNELS;
	static constexpr int SIMD_WIDTH = 4;
	static constexpr int BATCHES = (MAX_VOICES + SIMD_WIDTH - 1) / SIMD_WIDTH;
	static constexpr int STEPS = faunapoly::OVERSAMPLE;

	bool autoLevel = false;
	int channelMode = florapoly::CHANNEL_MODE_AUDIO;
	std::array<faunapoly::FaunaVoiceIO, MAX_VOICES> voiceIO;
	std::array<faunapoly::FaunaLadder4, BATCHES> ladderL;
	std::array<faunapoly::FaunaLadder4, BATCHES> ladderR;
	faunapoly::FaunaLadder4 smallLadder;
	bool smallMode = false;

	Fauna() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(CUTOFF_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff", " Hz", faunapoly::FREQ_MAX / faunapoly::FREQ_MIN, faunapoly::FREQ_MIN);
		configParam<Param4Digits>(CUTOFF_INFL_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff CV", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(RESONANCE_PARAM, 0.0f, faunapoly::RESONANCE_MAX, 0.0f, "Resonance", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(RESONANCE_INFL_PARAM, 0.0f, faunapoly::RESONANCE_MAX / 5.0f, 0.0f, "Resonance CV", "%", 0.0f, 500.0f);
		configParam<Param4Digits>(DRIVE_INFL_PARAM, 0.0f, faunapoly::DRIVE_MAX / 5.0f, 0.0f, "Drive CV", "%", 0.0f, 125.0f);
		configParam<Param3Digits>(DRIVE_PARAM, 0.0f, faunapoly::DRIVE_MAX, 1.00f, "Drive", " dB", -10, 20);
		configBypass(FAUNA_INPUT, FAUNA_OUTPUT);
		configBypass(FAUNA_INPUT2, FAUNA_OUTPUT2);

		configInput(CUTOFF_INPUT, "1V/Oct Cutoff CV");
		configInput(RESONANCE_INPUT, "Resonance CV");
		configInput(DRIVE_INPUT, "Drive CV");

		configInput(FAUNA_INPUT, "Left");
		configInput(FAUNA_INPUT2, "Right");
		configOutput(FAUNA_OUTPUT, "Left");
		configOutput(FAUNA_OUTPUT2, "Right");
	}

	int getAudioChannels() {
		return std::max(inputs[FAUNA_INPUT].getChannels(), inputs[FAUNA_INPUT2].getChannels());
	}

	int getCvChannels() {
		return std::max({inputs[CUTOFF_INPUT].getChannels(),
		                 inputs[RESONANCE_INPUT].getChannels(),
		                 inputs[DRIVE_INPUT].getChannels()});
	}

	int getOutputChannels() {
		return florapoly::selectOutputChannels(channelMode, getAudioChannels(), getCvChannels());
	}

	static void upsample(faunapoly::FaunaVoiceIO &io, bool right, float in, float *buf) {
		if (right)
			io.upsamplerR.process(in, buf);
		else
			io.upsamplerL.process(in, buf);
	}

	static float decimate(faunapoly::FaunaVoiceIO &io, bool right, float *buf) {
		return right ? io.decimatorR.process(buf) : io.decimatorL.process(buf);
	}

	void process(const ProcessArgs &args) override {
		const bool leftConnected = outputs[FAUNA_OUTPUT].isConnected();
		const bool rightConnected = outputs[FAUNA_OUTPUT2].isConnected();

		if (!leftConnected)
			outputs[FAUNA_OUTPUT].setChannels(0);
		if (!rightConnected)
			outputs[FAUNA_OUTPUT2].setChannels(0);
		if (!leftConnected && !rightConnected)
			return;

		const int channels = getOutputChannels();
		if (leftConnected)
			outputs[FAUNA_OUTPUT].setChannels(channels);
		if (rightConnected)
			outputs[FAUNA_OUTPUT2].setChannels(channels);

		const float F_s = args.sampleRate * float(faunapoly::OVERSAMPLE);
		const float cutoffBase = faunapoly::toExp(params[CUTOFF_PARAM].getValue());
		const float resonanceBase = params[RESONANCE_PARAM].getValue();
		const float driveBase = params[DRIVE_PARAM].getValue();
		const float cutoffAmount = params[CUTOFF_INFL_PARAM].getValue();
		const float resonanceAmount = params[RESONANCE_INFL_PARAM].getValue();
		const float driveAmount = params[DRIVE_INFL_PARAM].getValue();

		float inputL[MAX_VOICES][STEPS] = {};
		float inputR[MAX_VOICES][STEPS] = {};
		float outputL[MAX_VOICES][STEPS] = {};
		float outputR[MAX_VOICES][STEPS] = {};
		float invDrive[MAX_VOICES] = {};

		for (int c = 0; c < channels; c++) {
			const float drive = clamp(driveBase + inputs[DRIVE_INPUT].getPolyVoltage(c) * driveAmount, 0.0f, faunapoly::DRIVE_MAX);
			const float r = clamp(resonanceBase + inputs[RESONANCE_INPUT].getPolyVoltage(c) * resonanceAmount, 0.0f, faunapoly::RESONANCE_MAX);
			const float inputCutoff = std::exp2f(inputs[CUTOFF_INPUT].getPolyVoltage(c) * cutoffAmount);
			const float F_c = clamp(cutoffBase * inputCutoff, faunapoly::FREQ_MIN, faunapoly::FREQ_MAX);
			invDrive[c] = florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR
				* ((autoLevel && drive != 0.0f) ? clamp(drive, 0.10f, faunapoly::DRIVE_MAX) : 1.0f);

			faunapoly::FaunaVoiceIO &io = voiceIO[c];
			io.update(F_c, F_s, r);

			if (leftConnected) {
				const float in = inputs[FAUNA_INPUT].getPolyVoltage(c) * drive * florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR;
				upsample(io, false, in, inputL[c]);
			}
			if (rightConnected) {
				const float in = inputs[FAUNA_INPUT2].getPolyVoltage(c) * drive * florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR;
				upsample(io, true, in, inputR[c]);
			}
		}

		const bool useSmall = channels <= 2;
		if (useSmall != smallMode) {
			if (useSmall) {
				smallLadder.copyLaneFrom(ladderL[0], 0, 0);
				smallLadder.copyLaneFrom(ladderR[0], 0, 1);
				smallLadder.copyLaneFrom(ladderL[0], 1, 2);
				smallLadder.copyLaneFrom(ladderR[0], 1, 3);
			}
			else {
				ladderL[0].copyLaneFrom(smallLadder, 0, 0);
				ladderR[0].copyLaneFrom(smallLadder, 1, 0);
				ladderL[0].copyLaneFrom(smallLadder, 2, 1);
				ladderR[0].copyLaneFrom(smallLadder, 3, 1);
			}
			smallMode = useSmall;
		}

		if (useSmall) {
			FaunaCoeffs coeffs;
			for (int lane = 0; lane < SIMD_WIDTH; lane++) {
				const int c = lane / 2;
				if (c < channels)
					coeffs.setLane(lane, voiceIO[c]);
			}

			for (int i = 0; i < STEPS; i++) {
				rack::simd::float_4 inStep(0.0f);
				for (int lane = 0; lane < SIMD_WIDTH; lane++) {
					const int c = lane / 2;
					const bool right = (lane & 1) != 0;
					if (c < channels) {
						if (!right && leftConnected)
							inStep[lane] = inputL[c][i];
						if (right && rightConnected)
							inStep[lane] = inputR[c][i];
					}
				}
				const rack::simd::float_4 y = smallLadder.step(inStep, coeffs.onePlusG, coeffs.G,
					coeffs.G2, coeffs.G3, coeffs.G4, coeffs.k, coeffs.onePlusKG4);
				for (int lane = 0; lane < SIMD_WIDTH; lane++) {
					const int c = lane / 2;
					const bool right = (lane & 1) != 0;
					if (c < channels) {
						if (!right && leftConnected)
							outputL[c][i] = y[lane];
						if (right && rightConnected)
							outputR[c][i] = y[lane];
					}
				}
			}

			for (int c = 0; c < channels; c++) {
				if (leftConnected) {
					float out = decimate(voiceIO[c], false, outputL[c]) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						smallLadder.resetLane(2 * c);
					}
					outputs[FAUNA_OUTPUT].setVoltage(out, c);
				}
				if (rightConnected) {
					float out = decimate(voiceIO[c], true, outputR[c]) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						smallLadder.resetLane(2 * c + 1);
					}
					outputs[FAUNA_OUTPUT2].setVoltage(out, c);
				}
			}
			return;
		}

		const int batches = (channels + SIMD_WIDTH - 1) / SIMD_WIDTH;
		for (int b = 0; b < batches; b++) {
			const int base = b * SIMD_WIDTH;
			FaunaCoeffs coeffs;
			for (int lane = 0; lane < SIMD_WIDTH; lane++) {
				const int c = base + lane;
				if (c < channels)
					coeffs.setLane(lane, voiceIO[c]);
			}

			if (leftConnected) {
				for (int i = 0; i < STEPS; i++) {
					rack::simd::float_4 inStep(0.0f);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							inStep[lane] = inputL[c][i];
					}
					const rack::simd::float_4 y = ladderL[b].step(inStep, coeffs.onePlusG, coeffs.G,
						coeffs.G2, coeffs.G3, coeffs.G4, coeffs.k, coeffs.onePlusKG4);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							outputL[c][i] = y[lane];
					}
				}
			}

			if (rightConnected) {
				for (int i = 0; i < STEPS; i++) {
					rack::simd::float_4 inStep(0.0f);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							inStep[lane] = inputR[c][i];
					}
					const rack::simd::float_4 y = ladderR[b].step(inStep, coeffs.onePlusG, coeffs.G,
						coeffs.G2, coeffs.G3, coeffs.G4, coeffs.k, coeffs.onePlusKG4);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							outputR[c][i] = y[lane];
					}
				}
			}

			for (int lane = 0; lane < SIMD_WIDTH; lane++) {
				const int c = base + lane;
				if (c >= channels)
					continue;

				if (leftConnected) {
					float out = decimate(voiceIO[c], false, outputL[c]) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						ladderL[b].resetLane(lane);
					}
					outputs[FAUNA_OUTPUT].setVoltage(out, c);
				}
				if (rightConnected) {
					float out = decimate(voiceIO[c], true, outputR[c]) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						ladderR[b].resetLane(lane);
					}
					outputs[FAUNA_OUTPUT2].setVoltage(out, c);
				}
			}
		}
	}

	json_t *dataToJson() override {
		json_t *rootJ = json_object();
		json_object_set_new(rootJ, "autoLevel", json_boolean(autoLevel));
		json_object_set_new(rootJ, "channelMode", json_integer(channelMode));
		return rootJ;
	}

	void dataFromJson(json_t *rootJ) override {
		json_t *autoLevelJ = json_object_get(rootJ, "autoLevel");
		if (autoLevelJ)
			autoLevel = json_boolean_value(autoLevelJ);

		json_t *channelModeJ = json_object_get(rootJ, "channelMode");
		if (channelModeJ)
			channelMode = clamp(int(json_integer_value(channelModeJ)), int(florapoly::CHANNEL_MODE_AUDIO), int(florapoly::CHANNEL_MODE_CV));
	}

	void onReset(const ResetEvent &e) override {
		autoLevel = false;
		channelMode = florapoly::CHANNEL_MODE_AUDIO;
		for (faunapoly::FaunaVoiceIO &io : voiceIO)
			io.reset();
		for (faunapoly::FaunaLadder4 &ladder : ladderL)
			ladder.reset();
		for (faunapoly::FaunaLadder4 &ladder : ladderR)
			ladder.reset();
		smallLadder.reset();
		smallMode = false;
		Module::onReset(e);
	}
};


