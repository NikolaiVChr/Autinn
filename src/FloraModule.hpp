#pragma once

#include "FloraPolyOptDSP.hpp"

#include <algorithm>
#include <array>

/*
    FloraPolyOpt - CPU-optimized polyphonic fork of Autinn Flora.
    Original: Autinn VCV Rack Plugin, Copyright (C) 2021 Nikolai V. Chr.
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

struct Flora : Module {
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
		FLORA_INPUT,
		CUTOFF_INPUT,
		RESONANCE_INPUT,
		DRIVE_INPUT,
		FLORA_INPUT2,
		NUM_INPUTS
	};
	enum OutputIds {
		FLORA_OUTPUT,
		FLORA_OUTPUT2,
		NUM_OUTPUTS
	};
	enum LightIds {
		NUM_LIGHTS
	};

	static constexpr int MAX_VOICES = rack::engine::PORT_MAX_CHANNELS;
	static constexpr int SIMD_WIDTH = 4;
	static constexpr int BATCHES = (MAX_VOICES + SIMD_WIDTH - 1) / SIMD_WIDTH;

	bool autoLevel = false;
	int channelMode = florapoly::CHANNEL_MODE_AUDIO;
	std::array<florapoly::OptVoiceIO, MAX_VOICES> voiceIO;
	std::array<florapoly::OptLadder4, BATCHES> ladderL;
	std::array<florapoly::OptLadder4, BATCHES> ladderR;
	florapoly::OptLadder4 smallLadder;
	bool smallMode = false;
	florapoly::Voice monoVoice;
	bool monoMode = false;

	Flora() {
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(CUTOFF_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff", " Hz", florapoly::FREQ_MAX / florapoly::FREQ_MIN, florapoly::FREQ_MIN);
		configParam<Param4Digits>(CUTOFF_INFL_PARAM, 0.0f, 1.0f, 0.0f, "Cutoff CV", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(RESONANCE_PARAM, 0.0f, florapoly::RESONANCE_MAX, 0.0f, "Resonance", "%", 0.0f, 100.0f);
		configParam<Param4Digits>(RESONANCE_INFL_PARAM, 0.0f, florapoly::RESONANCE_MAX / 5.0f, 0.0f, "Resonance CV", "%", 0.0f, 500.0f);
		configParam<Param4Digits>(DRIVE_INFL_PARAM, 0.0f, florapoly::DRIVE_MAX / 5.0f, 0.0f, "Drive CV", "%", 0.0f, 125.0f);
		configParam<Param3Digits>(DRIVE_PARAM, 0.0f, florapoly::DRIVE_MAX, 1.00f, "Drive", " dB", -10, 20);
		configBypass(FLORA_INPUT, FLORA_OUTPUT);
		configBypass(FLORA_INPUT2, FLORA_OUTPUT2);

		configInput(CUTOFF_INPUT, "1V/Oct Cutoff CV");
		configInput(RESONANCE_INPUT, "Resonance CV");
		configInput(DRIVE_INPUT, "Drive CV");

		configInput(FLORA_INPUT, "Left");
		configInput(FLORA_INPUT2, "Right");
		configOutput(FLORA_OUTPUT, "Left");
		configOutput(FLORA_OUTPUT2, "Right");
	}

	int getAudioChannels() {
		return std::max(inputs[FLORA_INPUT].getChannels(), inputs[FLORA_INPUT2].getChannels());
	}

	int getCvChannels() {
		return std::max({inputs[CUTOFF_INPUT].getChannels(),
		                 inputs[RESONANCE_INPUT].getChannels(),
		                 inputs[DRIVE_INPUT].getChannels()});
	}

	int getOutputChannels() {
		return florapoly::selectOutputChannels(channelMode, getAudioChannels(), getCvChannels());
	}

	static float decimate(florapoly::OptVoiceIO &io, bool right, float *outBuf, int oversample) {
		if (oversample == florapoly::OVERSAMPLE2)
			return right ? io.decimatorR2.process(outBuf) : io.decimatorL2.process(outBuf);
		if (oversample == florapoly::OVERSAMPLE4)
			return right ? io.decimatorR4.process(outBuf) : io.decimatorL4.process(outBuf);
		if (oversample == florapoly::OVERSAMPLE8)
			return right ? io.decimatorR8.process(outBuf) : io.decimatorL8.process(outBuf);
		return outBuf[0];
	}

	static void upsample(florapoly::OptVoiceIO &io, bool right, float in, float *inBuf, int oversample) {
		if (oversample == florapoly::OVERSAMPLE2) {
			if (right) io.upsamplerR2.process(in, inBuf);
			else io.upsamplerL2.process(in, inBuf);
		}
		else if (oversample == florapoly::OVERSAMPLE4) {
			if (right) io.upsamplerR4.process(in, inBuf);
			else io.upsamplerL4.process(in, inBuf);
		}
		else if (oversample == florapoly::OVERSAMPLE8) {
			if (right) io.upsamplerR8.process(in, inBuf);
			else io.upsamplerL8.process(in, inBuf);
		}
		else {
			inBuf[0] = in;
		}
	}

	void process(const ProcessArgs &args) override {
		const bool leftConnected = outputs[FLORA_OUTPUT].isConnected();
		const bool rightConnected = outputs[FLORA_OUTPUT2].isConnected();

		if (!leftConnected)
			outputs[FLORA_OUTPUT].setChannels(0);
		if (!rightConnected)
			outputs[FLORA_OUTPUT2].setChannels(0);
		if (!leftConnected && !rightConnected)
			return;

		const int channels = getOutputChannels();
		if (leftConnected)
			outputs[FLORA_OUTPUT].setChannels(channels);
		if (rightConnected)
			outputs[FLORA_OUTPUT2].setChannels(channels);

		const int oversample = getOversampleAmount(args.sampleRate);
		const float F_s = args.sampleRate * float(oversample);

		const float cutoffBase = florapoly::toExp(params[CUTOFF_PARAM].getValue());
		const float resonanceBase = params[RESONANCE_PARAM].getValue();
		const float driveBase = params[DRIVE_PARAM].getValue();
		const float cutoffAmount = params[CUTOFF_INFL_PARAM].getValue();
		const float resonanceAmount = params[RESONANCE_INFL_PARAM].getValue();
		const float driveAmount = params[DRIVE_INFL_PARAM].getValue();

		const bool singleSideMono = channels == 1 && (leftConnected != rightConnected);
		if (singleSideMono != monoMode) {
			if (singleSideMono)
				monoVoice.reset();
			monoMode = singleSideMono;
		}

		if (singleSideMono) {
			// Scalar path: exactly the original single-filter cost, no wasted SIMD lanes.
			const float drive = clamp(driveBase + inputs[DRIVE_INPUT].getPolyVoltage(0) * driveAmount, 0.0f, florapoly::DRIVE_MAX);
			const float r = clamp(resonanceBase + inputs[RESONANCE_INPUT].getPolyVoltage(0) * resonanceAmount, 0.0f, florapoly::RESONANCE_MAX);
			const float inputCutoff = std::exp2f(inputs[CUTOFF_INPUT].getPolyVoltage(0) * cutoffAmount);
			const float F_c = clamp(cutoffBase * inputCutoff, florapoly::FREQ_MIN, florapoly::FREQ_MAX);
			const float invDrive = florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR
				* ((autoLevel && drive != 0.0f) ? clamp(drive, 0.10f, florapoly::DRIVE_MAX) : 1.0f);
			monoVoice.updateCoefficients(F_c, F_s);

			if (leftConnected) {
				const float in = inputs[FLORA_INPUT].getPolyVoltage(0) * drive * florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR;
				float out = monoVoice.left.process(in, monoVoice.g, monoVoice.Gres, r, invDrive, oversample);
				if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
					out = 0.0f;
					monoVoice.left.resetState();
				}
				outputs[FLORA_OUTPUT].setVoltage(out, 0);
			}
			else {
				const float in = inputs[FLORA_INPUT2].getPolyVoltage(0) * drive * florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR;
				float out = monoVoice.right.process(in, monoVoice.g, monoVoice.Gres, r, invDrive, oversample);
				if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
					out = 0.0f;
					monoVoice.right.resetState();
				}
				outputs[FLORA_OUTPUT2].setVoltage(out, 0);
			}
			return;
		}

		float inputL[MAX_VOICES][florapoly::OVERSAMPLE8] = {};
		float inputR[MAX_VOICES][florapoly::OVERSAMPLE8] = {};
		float outputL[MAX_VOICES][florapoly::OVERSAMPLE8] = {};
		float outputR[MAX_VOICES][florapoly::OVERSAMPLE8] = {};
		float invDrive[MAX_VOICES] = {};

		for (int c = 0; c < channels; c++) {
			const float drive = clamp(driveBase + inputs[DRIVE_INPUT].getPolyVoltage(c) * driveAmount, 0.0f, florapoly::DRIVE_MAX);
			const float inputCutoff = std::exp2f(inputs[CUTOFF_INPUT].getPolyVoltage(c) * cutoffAmount);
			const float F_c = clamp(cutoffBase * inputCutoff, florapoly::FREQ_MIN, florapoly::FREQ_MAX);
			invDrive[c] = florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR
				* ((autoLevel && drive != 0.0f) ? clamp(drive, 0.10f, florapoly::DRIVE_MAX) : 1.0f);

			florapoly::OptVoiceIO &io = voiceIO[c];
			io.updateCoefficients(F_c, F_s);

			if (leftConnected) {
				const float in = inputs[FLORA_INPUT].getPolyVoltage(c) * drive * florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR;
				upsample(io, false, in, inputL[c], oversample);
			}
			if (rightConnected) {
				const float in = inputs[FLORA_INPUT2].getPolyVoltage(c) * drive * florapoly::VCV_TO_MOOG * florapoly::INPUT_TO_CAPACITOR;
				upsample(io, true, in, inputR[c], oversample);
			}
		}

		const int steps = oversample > 1 ? oversample : 1;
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
			// Pack L/R of one or two voices into a single SIMD batch.
			rack::simd::float_4 gV(0.0f), GresV(0.0f), rV(0.0f);
			for (int lane = 0; lane < SIMD_WIDTH; lane++) {
				const int c = lane / 2;
				if (c < channels) {
					gV[lane] = voiceIO[c].g;
					GresV[lane] = voiceIO[c].Gres;
					rV[lane] = clamp(resonanceBase + inputs[RESONANCE_INPUT].getPolyVoltage(c) * resonanceAmount, 0.0f, florapoly::RESONANCE_MAX);
				}
			}

			for (int i = 0; i < steps; i++) {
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
				const rack::simd::float_4 y = smallLadder.step(inStep, gV, GresV, rV);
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
					float out = decimate(voiceIO[c], false, outputL[c], oversample) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						smallLadder.resetLane(2 * c);
					}
					outputs[FLORA_OUTPUT].setVoltage(out, c);
				}
				if (rightConnected) {
					float out = decimate(voiceIO[c], true, outputR[c], oversample) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						smallLadder.resetLane(2 * c + 1);
					}
					outputs[FLORA_OUTPUT2].setVoltage(out, c);
				}
			}
			return;
		}

		const int batches = (channels + SIMD_WIDTH - 1) / SIMD_WIDTH;

		for (int b = 0; b < batches; b++) {
			const int base = b * SIMD_WIDTH;
			rack::simd::float_4 gV(0.0f), GresV(0.0f), rV(0.0f);
			for (int lane = 0; lane < SIMD_WIDTH; lane++) {
				const int c = base + lane;
				if (c < channels) {
					gV[lane] = voiceIO[c].g;
					GresV[lane] = voiceIO[c].Gres;
					rV[lane] = clamp(resonanceBase + inputs[RESONANCE_INPUT].getPolyVoltage(c) * resonanceAmount, 0.0f, florapoly::RESONANCE_MAX);
				}
			}

			if (leftConnected) {
				for (int i = 0; i < steps; i++) {
					rack::simd::float_4 inStep(0.0f);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							inStep[lane] = inputL[c][i];
					}
					const rack::simd::float_4 y = ladderL[b].step(inStep, gV, GresV, rV);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							outputL[c][i] = y[lane];
					}
				}
			}

			if (rightConnected) {
				for (int i = 0; i < steps; i++) {
					rack::simd::float_4 inStep(0.0f);
					for (int lane = 0; lane < SIMD_WIDTH; lane++) {
						const int c = base + lane;
						if (c < channels)
							inStep[lane] = inputR[c][i];
					}
					const rack::simd::float_4 y = ladderR[b].step(inStep, gV, GresV, rV);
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
					float out = decimate(voiceIO[c], false, outputL[c], oversample) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						ladderL[b].resetLane(lane);
					}
					outputs[FLORA_OUTPUT].setVoltage(out, c);
				}
				if (rightConnected) {
					float out = decimate(voiceIO[c], true, outputR[c], oversample) / invDrive[c];
					if (!std::isfinite(out) || out > 100.0f || out < -100.0f) {
						out = 0.0f;
						ladderR[b].resetLane(lane);
					}
					outputs[FLORA_OUTPUT2].setVoltage(out, c);
				}
			}
		}
	}

	static int getOversampleAmount(float sampleRate) {
		if (sampleRate < 50000.0f) return 8;
		if (sampleRate < 100000.0f) return 4;
		if (sampleRate < 200000.0f) return 2;
		return 1;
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
		for (florapoly::OptVoiceIO &io : voiceIO)
			io.reset();
		for (florapoly::OptLadder4 &ladder : ladderL)
			ladder.reset();
		for (florapoly::OptLadder4 &ladder : ladderR)
			ladder.reset();
		smallLadder.reset();
		smallMode = false;
		monoVoice.reset();
		monoMode = false;
		Module::onReset(e);
	}
};


