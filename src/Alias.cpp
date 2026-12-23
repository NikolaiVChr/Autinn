#include "Autinn.hpp"
#include "Autinn-dsp.hpp"
#include <cmath>
#include <limits>

struct Alias : Module {
	enum ParamIds {
		START_BUTTON,
		SETTLE_KNOB,
		VCO_MODE_SWITCH,
		NUM_PARAMS
	};
	enum InputIds {
		RETURN_INPUT,
		NUM_INPUTS
	};
	enum OutputIds {
		TEST_OUTPUT,
		NUM_OUTPUTS
	};
	enum LightIds {
		NUM_LIGHTS
	};

	enum State {
		NOT_READY,
		READY,
		WORKING,
		WAIT_ZERO_CROSS,
		SETTLE,
		RECORD,
		FINISHED
	};

	State currentState = NOT_READY;
	dsp::SchmittTrigger startTrigger;

	float sweepPhase = 0.0f;// VCO mode: only a timer for WAIT_ZERO_CROSS (and the naive saw self test)
	float sweepFreq = 20.0f;
	int sweepBin = 2;// the bin of sweepFreq: FX mode's sine makes exactly this many cycles in a record
	int sweepPhaseIndex = 0;// FX mode: the sine's phase in 1/FFT_SIZE of a cycle, an integer, so it never rounds

	int currentStep = 0;
	int settleCounter = 0;
	float lastSampleRate = 0.0f;
	float activeSettleTime = 0.05f;
	volatile bool mode = false;

	static constexpr int FFT_SIZE = 32768;
	static constexpr int STEPS = 256;
	static constexpr int numBins = FFT_SIZE / 2;
	static constexpr float START_HZ = 50.0f;
	static constexpr float END_HZ = 20000.0f;

	// Graph Data
	float ratioCurve[STEPS];
	// The benchmarks. Being primes does not keep 997 and 9973 clear of anything: like every step they are snapped to an
	// FFT bin first, and only the bin decides where the aliases land.
	float targetFrequencies[3] = {100.0f, 997.0f, 9973.0f};
	std::string benchmarkLabels[3] = {"100 Hz", " 1K Hz", "10K Hz"};
	// A step or benchmark without a result: not measured yet, nothing (or NaN) came back from the module, or (VCO mode)
	// its aliases landed on its harmonics. It used to
	// be -210 dB, and that is the best score there is: a module that returned silence scored perfectly. Every use of
	// a result tests for NaN, as comparisons with it are always false. (-funsafe-math-optimizations, which Rack uses,
	// does not include -ffinite-math-only, so std::isnan works; the MetaModule build has no fast-math either.)
	static constexpr float NO_RESULT = std::numeric_limits<float>::quiet_NaN();
	float benchmarkScores[3] = {NO_RESULT, NO_RESULT, NO_RESULT};
	bool benchmarkRecorded[3] = {false, false, false};

	dsp::RealFFT fft;
	alignas(16) float windowArray[FFT_SIZE];
	float windowSum = 0.0f;// sum of windowArray, for removing the DC the window sees
	alignas(16) float audioBuffer[FFT_SIZE];
	alignas(16) float fftOutput[FFT_SIZE];
	alignas(16) float power[numBins] = {};
	int bufferIndex = 0;

	// Bins muted each side of the fundamental and each harmonic. The 7-term window's main lobe reaches bin 6 (-92 dB
	// for a tone right on a bin), so 6. Every muted bin is also a blind spot where an alias near a harmonic is not
	// counted (+-8.1 Hz at 44.1 kHz), and that matters most at the low end where harmonics are close: at 50 Hz 35 % of
	// the spectrum is muted (+-5: 30 %, +-8: 46 %). Simulated: +-8 read a naive saw 1-4 dB too clean at the low end.
	// With +-6, a VCO between bins still leaves its bin 7 (-134 dB) counted: its floor is about -135 dB.
	const int MUTE_RADIUS_BINS = 6;
	const int MINIMUM_FUNDAMENTAL_SEARCHRADIUS_BINS = 5;
	// Each harmonic is looked for within this many bins of h x the measured pitch. The pitch is known to a small fraction
	// of a bin (the lobe's centre), so +-1 is enough: a VCO 30 cents off reads the same as with the old +-10 % search.
	// The wide search found trouble: where a harmonic is missing (a square or a tanh has no even ones) or weak, the
	// loudest bin nearby is an alias, and that was muted as if it were the harmonic. Simulated, tanh in FX mode at
	// 44.1 kHz: 40 steps read more than 10 dB too clean, at worst 60 dB (-124.8 dB at 1191 Hz, truly -65.0); with +-1:
	// none, at worst 0.4 dB. A VCO that drifts during the 0.74 s recording may need 2.
	const int HARMONIC_SEARCHRADIUS_BINS = 1;
	// Where a step's aliases land. A tone on bin k has its harmonics every k bins, and the sample rate is FFT_SIZE bins,
	// so all aliases that folded at m x the sample rate land (m x FFT_SIZE mod k) bins from a harmonic. Within the
	// mute radius they are muted with the harmonic and counted as waveform: at the 86 Hz step (bin 64, which divides
	// 32768) every alias sat on a harmonic, and a hard clipper read -153.6 dB, truly -78. So each step takes, of the
	// bins within +-1 % of its ideal frequency (at least +-3), the one whose first three folds land farthest from the
	// harmonics. Simulated in FX mode, hard clip, asymmetric clip and tanh at 44.1 and 48 kHz: 7 to 12 steps used to
	// read more than 10 dB too clean (up to 75 dB); now none, and at worst 0.4 dB. It holds in VCO mode too while the
	// VCO is on pitch. At the low end above 88.2 kHz (up to bin 25) no nearby bin is clear, and those steps get no
	// result (see process()).
	static constexpr int ALIAS_FOLDS_CHECKED = 3;
	static constexpr float BIN_PICK_SPREAD = 0.01f;// +-1 %: steps are 2.4 % apart
	const int MINIMUM_BIN_PICK_SPREAD_BINS = 3;// at the low end 1 % is under a bin; 3 bins moves a step by at most 1.5 pixels
	// How far off the sweep's pitch a VCO's fundamental is looked for: 10 %, as the manual promises (a semitone is 6 %,
	// so a VCO with its coarse tune a semitone off still works). The loudest bin in that range is the fundamental, even
	// for a naive saw. In FX mode the tone is the meter's own sine, so it is always exactly on pitch.
	const float FUNDAMENTAL_SEARCHRADIUS = 0.10f;

	// debug
	//volatile float debugValue = 0.0f;

	Alias() : fft(FFT_SIZE) { // Initialize the FFT size in the constructor initialization list
		config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
		configParam(SETTLE_KNOB, 0.01f, 2.5f, 0.05f, "Settle Time", " s");
		configButton(START_BUTTON, "Start Sweep");
		configButton(VCO_MODE_SWITCH, "Toggle Mode");
		configInput(RETURN_INPUT, "Audio Return");
		configOutput(TEST_OUTPUT, "Test Send");

		clearResults();

		// 7-term Blackman-Harris window (Albrecht 2001, sidelobes -180 dB). It replaced the 4-term one (-92 dB
		// sidelobes): a VCO's tone lands between bins unless it is within about 0.001 cent of the sweep, and then the
		// 4-term sidelobes put -94 to -123 dB in every bin, which summed to a floor of about -90 dB for a VCO with no
		// aliasing at all. FX scans sit on bins and are unchanged. Worked out in double: in float the window itself
		// would be the floor. The price is a wider main lobe, see MUTE_RADIUS_BINS.
		constexpr int WINDOW_TERMS = 7;
		constexpr double WINDOW_COEFFS[WINDOW_TERMS] = {0.27105140069342, 0.43329793923448, 0.21812299954311,
			0.06592544638803, 0.01081174209837, 0.00077658482522, 0.00001388721735};

		for (int i = 0; i < FFT_SIZE; i++) {
			const double phase = double(i) / double(FFT_SIZE - 1);
			double w = 0.0;
			for (int k = 0; k < WINDOW_TERMS; k++) {
				w += ((k & 1) ? -1.0 : 1.0) * WINDOW_COEFFS[k] * std::cos(2.0 * M_PI * k * phase);
			}
			windowArray[i] = (float)w;
			windowSum += windowArray[i];
		}

		/*
		// Flat Top Window coefficients
		float a0 = 0.21557895;
		float a1 = 0.41663158;
		float a2 = 0.27726315;
		float a3 = 0.08357894;
		float a4 = 0.00694736;

		for (int i = 0; i < FFT_SIZE; i++) {
			windowArray[i] = a0
				- a1 * cos(2.0 * M_PI * (double)i / double(FFT_SIZE))
				+ a2 * cos(4.0 * M_PI * (double)i / double(FFT_SIZE))
				- a3 * cos(6.0 * M_PI * (double)i / double(FFT_SIZE))
				+ a4 * cos(8.0 * M_PI * (double)i / double(FFT_SIZE));
		}
		*/
	}

	void onReset(const ResetEvent& e) override {
		currentState = READY;
		sweepFreq = getFreqForStep(0);
		sweepBin = getBinOfFreq(sweepFreq);
		sweepPhase = 0.0f;
		sweepPhaseIndex = 0;
		mode = false;
		clearResults();
		Module::onReset(e);
	}

	/**
	 * Forget the graph and the benchmarks
	 */
	void clearResults() {
		for (int i = 0; i < 3; i++) {
			benchmarkScores[i] = NO_RESULT;
			benchmarkRecorded[i] = false;
		}
		for (int i = 0; i < STEPS; i++) ratioCurve[i] = NO_RESULT;
	}

	json_t *dataToJson() override {
		json_t *root = json_object();
		json_object_set_new(root, "mode", json_boolean(mode));
		return root;
	}

	void dataFromJson(json_t *rootJ) override {
		json_t *ext = json_object_get(rootJ, "mode");
		if (ext) {
			mode = json_boolean_value(ext);
			params[VCO_MODE_SWITCH].setValue(mode?1.0f:0.0f);
		}
	}

	/**
	 * The width of one FFT bin in Hz at the current sample rate
	 */
	float getBinResolution() const {
		const float sRate = (lastSampleRate > 0) ? lastSampleRate : 44100.0f;
		return sRate / float(FFT_SIZE);
	}

	/**
	 * The FFT bin of a frequency from getFreqForStep()
	 */
	int getBinOfFreq(const float freq) const {
		return (int)std::round(freq / getBinResolution());
	}

	/**
	 * Calculate the frequency for a specific pixel on the graph
	 *
	 */
	float getFreqForStep(const int step) const {
		const float binRes = getBinResolution();

		// Align start exactly to the bin nearest to START_HZ Hz
		const float startFreq = std::round(START_HZ / binRes) * binRes;
		constexpr float endFreq = END_HZ;

		// Base ideal frequency from pure log sweep
		const float logP = step / float(STEPS - 1);
		float idealFreq = startFreq * std::pow(endFreq / startFreq, logP);

		// Pin to exact benchmark targets if this is the closest step
		for (int i = 0; i < 3; i++) {
			const float target = targetFrequencies[i];
			const float targetLogP = std::log(target / startFreq) / std::log(endFreq / startFreq);
			const int targetStep = int(std::round(targetLogP * (STEPS - 1)));

			if (step == targetStep) {
				idealFreq = target;
			}
		}

		// Snap to an FFT bin (Synchronous Sampling). Don't let it be bin 0 (DC).
		const int idealBin = std::max(2, (int)std::round(idealFreq / binRes));

		// Of the bins near the ideal one, take the one whose aliases land farthest from its harmonics; on a tie the one
		// nearest the ideal (see ALIAS_FOLDS_CHECKED).
		const int spreadBins = std::max(MINIMUM_BIN_PICK_SPREAD_BINS, (int)std::ceil(idealBin * BIN_PICK_SPREAD));
		int bestBin = idealBin;
		int bestDistance = -1;
		for (int bin = std::max(2, idealBin - spreadBins); bin <= idealBin + spreadBins; bin++) {
			const int distance = getAliasDistanceBins(bin);
			if (distance > bestDistance || (distance == bestDistance && std::abs(bin - idealBin) < std::abs(bestBin - idealBin))) {
				bestDistance = distance;
				bestBin = bin;
			}
		}

		return bestBin * binRes;
	}

	/**
	 * How close, in bins, the aliases of a tone on this bin come to its harmonics: the nearest of the first
	 * ALIAS_FOLDS_CHECKED folds. Fold m holds the harmonics that folded at m x the sample rate, which is FFT_SIZE bins.
	 */
	static int getAliasDistanceBins(const int bin) {
		int distance = bin;
		for (int m = 1; m <= ALIAS_FOLDS_CHECKED; m++) {
			const int fromHarmonicBelow = (m * FFT_SIZE) % bin;
			distance = std::min(distance, std::min(fromHarmonicBelow, bin - fromHarmonicBelow));
		}
		return distance;
	}

	void process(const ProcessArgs &args) override {

		bool sampleRateChanged = false;
		if (args.sampleRate != lastSampleRate) {
			lastSampleRate = args.sampleRate;
			sampleRateChanged = true;
		}

		bool isPatched = inputs[RETURN_INPUT].isConnected() && outputs[TEST_OUTPUT].isConnected();

		if (!isPatched || sampleRateChanged) {
			// If a cable is pulled, abort everything.
			currentState = NOT_READY;
		} else if (currentState == NOT_READY) {
			currentState = READY;
			clearResults();
		}

		if (startTrigger.process(params[START_BUTTON].getValue())) {
			if (currentState == READY || currentState == FINISHED) {
				currentState = WAIT_ZERO_CROSS;
				currentStep = 0;
				sweepFreq = getFreqForStep(0);
				sweepBin = getBinOfFreq(sweepFreq);
				activeSettleTime = params[SETTLE_KNOB].getValue();
				mode = params[VCO_MODE_SWITCH].getValue() > 0.5f;
				sweepPhase = 0.0f;
				sweepPhaseIndex = 0;
				clearResults();
			}
		}

		float out = 0.0f;

		if (currentState == READY || currentState == NOT_READY) {
			activeSettleTime = params[SETTLE_KNOB].getValue();
			mode = params[VCO_MODE_SWITCH].getValue() > 0.5f;
		} else if (currentState != READY && currentState != FINISHED) {

			bool crossedZero = false;
			if (mode) {
				// 1V/Octave
				out = std::log2(sweepFreq / FREQ_C4);

				// The phase only times the zero-crossings here: the VCO makes the sound
				sweepPhase += sweepFreq * args.sampleTime;
				if (sweepPhase >= 1.0f) {
					sweepPhase -= 1.0f;
					crossedZero = true;
				}
			} else {
				// Generate pure sine (+/- 5V). The sine sits on bin sweepBin: exactly sweepBin cycles per FFT_SIZE
				// samples, so its phase steps sweepBin/FFT_SIZE of a cycle each sample. Counted as an integer that is
				// exact; a float phase rounded on every add, and the float sin added its own error. Those errors made
				// small unwanted tones that counted as aliasing: a plain cable read -110 dB at 5.75 kHz (44.1 kHz), and
				// 17 steps worse than -130 dB. Exact: -147 dB median, -143 dB at worst (simulated). Done in double, as
				// float sin is only good to about -140 dB.
				out = (float)(std::sin(2.0 * M_PI * double(sweepPhaseIndex) / double(FFT_SIZE)) * 5.0);
				sweepPhaseIndex += sweepBin;
				if (sweepPhaseIndex >= FFT_SIZE) {
					sweepPhaseIndex -= FFT_SIZE;
					crossedZero = true; // The wave wrapped around 0
				}
			}

			// state
			if (currentState == WAIT_ZERO_CROSS) {
				if (crossedZero) {
					if (currentStep >= STEPS) {
						// Sweep done: stop at 0.0V too, so the end doesn't click either (it used to stop mid-cycle)
						currentState = FINISHED;
					} else {
						// Snap to the new frequency precisely at 0.0V to prevent clicks
						sweepFreq = getFreqForStep(currentStep);
						sweepBin = getBinOfFreq(sweepFreq);
						currentState = SETTLE;
						settleCounter = 0;
					}
				}
			} else if (currentState == SETTLE) {
				settleCounter++;
				if ((settleCounter * args.sampleTime) >= activeSettleTime) {
					currentState = RECORD;
					bufferIndex = 0;
				}
			} else if (currentState == RECORD) {
				// Record the stable signal
				audioBuffer[bufferIndex] = inputs[RETURN_INPUT].getVoltage() * 0.2f;

				constexpr bool NAIVETEST = false;
				if (mode && NAIVETEST) {
					// make a naive saw for testing large amount of aliasing
					audioBuffer[bufferIndex] = (sweepPhase*2.0f)-1.0f;
				}

				bufferIndex++;

				// When buffer is full, do the fft
				if (bufferIndex >= FFT_SIZE) {
					// remove DC offset, this must be done before FFT

					// The DC as the window sees it (sum of x*w over sum of w), so the windowed record has no DC at all.
					// The plain mean is only right when the record holds whole periods, which FX mode always does (the
					// sweep snaps to bins). A VCO a little off its bin leaves part of a period in the record, the plain
					// mean is off, and what is left spreads into bins 1-4 and counts as noise. Measured with a simulation
					// of this code, a clean saw 1 cent off: -79 dB (median over the sweep) with the plain mean, -91 dB
					// with this. FX scans are unchanged. Bins from 1 up still count, so aliases near 0 Hz still show.
					float sumXW = 0.0f;
					for (int i = 0; i < FFT_SIZE; i++) sumXW += audioBuffer[i] * windowArray[i];
					const float dcOffset = sumXW / windowSum;

					// Subtract DC and then apply window
					for (int i = 0; i < FFT_SIZE; i++) {
						audioBuffer[i] -= dcOffset;
						audioBuffer[i] *= windowArray[i];
					}
					fft.rfft(audioBuffer, fftOutput);

					power[0] = 0.0f;
					for (int k = 1; k < numBins; k++) {
						const float re = fftOutput[2 * k];
						const float im = fftOutput[2 * k + 1];
						power[k] = (re * re) + (im * im);
					}

					float signalPower = 0.0f;
					const float binResolution = args.sampleRate / FFT_SIZE;

					// Find the fundamental
					const int expectedFundBin = (int)std::round(sweepFreq / binResolution);
					const int searchWidth = std::max(MINIMUM_FUNDAMENTAL_SEARCHRADIUS_BINS, (int)(expectedFundBin * FUNDAMENTAL_SEARCHRADIUS)); // Search +/- 10% around expected pitch

					int actualFundBin = expectedFundBin;
					float maxMag = 0.0f;

					for (int bin = std::max(1, expectedFundBin - searchWidth); bin <= std::min(numBins - 1, expectedFundBin + searchWidth); bin++) {
						if (power[bin] > maxMag) {
							maxMag = power[bin];
							actualFundBin = bin;
						}
					}

					// This is the actual frequency the VCO is outputting, between bins: the power-weighted middle of the
					// fundamental's main lobe (the window is symmetric, so that is where the tone is). A whole bin was not
					// enough: harmonic h is looked for at h x this, and a VCO 10 cents sharp at the 100 Hz step (bin 74.43)
					// put harmonic h 0.43 x h bins off. From harmonic 77 on that was outside the search, those harmonics
					// counted as noise, and an alias-free saw read -65 dB at 100 Hz. Measured with a simulation of this code:
					// an alias-free saw or square 3 to 30 cents off now reads -124 dB at its worst step (-35 to -52 before).
					// Only the fundamental is used, never the harmonics found: A square wave or a
					// tanh has no even harmonics, so the "peak" found for harmonic 2 is just whatever is loudest nearby; a
					// pitch worked out from that would send the search for every later harmonic to the wrong place.
					float lobePower = 0.0f;
					float lobeMoment = 0.0f;
					for (int bin = std::max(1, actualFundBin - MUTE_RADIUS_BINS); bin <= std::min(numBins - 1, actualFundBin + MUTE_RADIUS_BINS); bin++) {
						lobePower += power[bin];
						lobeMoment += power[bin] * bin;
					}
					float trueFundFreq = (lobePower > 0.0f ? lobeMoment / lobePower : (float)actualFundBin) * binResolution;

					// VCO mode: the VCO's own pitch, not the step's bin, decides where its aliases land (see
					// ALIAS_FOLDS_CHECKED). A VCO a little off pitch puts them on its harmonics on some steps, and there they
					// are muted with the harmonics and counted as waveform. Such a step can't be measured: no result. The
					// pitch is the one measured in this very recording, so drift between steps does not matter.
					bool aliasesOnHarmonics = false;
					if (mode && trueFundFreq > 0.0f) {
						for (int m = 1; m <= ALIAS_FOLDS_CHECKED; m++) {
							const double fromHarmonicBelow = std::fmod(double(m) * double(args.sampleRate), double(trueFundFreq));
							const double distanceBins = std::min(fromHarmonicBelow, double(trueFundFreq) - fromHarmonicBelow) / double(binResolution);
							if (distanceBins <= double(MUTE_RADIUS_BINS + HARMONIC_SEARCHRADIUS_BINS)) aliasesOnHarmonics = true;
						}
					}
					// FX mode: the step's bin was picked with its aliases as far from its harmonics as the nearby bins allow,
					// but at the low end above 88.2 kHz none is clear, so the bin gets the same test.
					if (!mode && getAliasDistanceBins(sweepBin) <= MUTE_RADIUS_BINS + HARMONIC_SEARCHRADIUS_BINS) aliasesOnHarmonics = true;

					// Mute Fundamental and Harmonics
					for (int h = 1; (h * trueFundFreq) < (args.sampleRate / 2.0f); h++) {
						const float expectedHz = h * trueFundFreq;
						const int expectedBin = (int)std::round(expectedHz / binResolution);
						// Find the actual peak for this harmonic (h=1, 2, 3 etc.), a bin either side of where it should be
						const int searchRadius = HARMONIC_SEARCHRADIUS_BINS;
						int peakBin = expectedBin;
						float maxMag2 = -1.0f;
						// Search the window for the loudest bin
						for (int i = expectedBin - searchRadius; i <= expectedBin + searchRadius; i++) {
							if (i > 0 && i < numBins) {
								if (power[i] > maxMag2) {
									maxMag2 = power[i];
									peakBin = i;
								}
							}
						}
						// Now scoop the window's main lobe, MUTE_RADIUS_BINS each side
						float currentHarmonicPower = 0.0f;

						for (int i = peakBin - MUTE_RADIUS_BINS; i <= peakBin + MUTE_RADIUS_BINS; i++) {
							if (i > 0 && i < numBins) {
								currentHarmonicPower += power[i];
								power[i] = 0.0f; // Mute this harmonic so only noise remains
							}
						}

						signalPower += currentHarmonicPower;
					}

					// Calculate noise and alias
					float noisePower = 0.0f;
					for (int k = 1; k < numBins; k++) noisePower += power[k];

					// No result if nothing came back, or the aliases sat on the harmonics. If something did, but every bin
					// left is exactly 0, it is a perfect
					// -inf dB (that used to read -210 dB too, the same as silence). A NaN from the module makes the sums NaN,
					// the test below false, and so no result as well.
					float currentRatio = NO_RESULT;
					if (signalPower > 1e-5f && !aliasesOnHarmonics) {
						// Signal to alias/noise ratio
						currentRatio = (noisePower > 1e-20f) ? 10.0f * std::log10(noisePower / signalPower) : -std::numeric_limits<float>::infinity();
					}

					//INFO("Ratio: %.2f dB, Signal Power: %.2f, Noise Power: %.2f, Sweep Freq: %.1f Hz, Fund Freq: %.1f Hz",currentThd, signalPower, noisePower, sweepFreq, trueFundFreq);

					// Save the score
					ratioCurve[currentStep] = currentRatio;

					// Catch the Benchmarks (Check the current step's frequency)
					float startFreq = std::round(START_HZ / binResolution) * binResolution;

					for (int i = 0; i < 3; i++) {
						const float target = targetFrequencies[i];
						const float targetLogP = std::log(target / startFreq) / std::log(END_HZ / startFreq);
						const int targetStep = int(std::round(targetLogP * (STEPS - 1)));

						if (currentStep >= targetStep - 1 && currentStep <= targetStep + 1) {
							// Keep the worst of the three steps that have a result; it stays NO_RESULT only if none of them
							// has one. (It used to test !benchmarkRecorded[i] for "first time", but that only turns true on
							// the last step, so all three steps passed and the display showed the last one, not the worst.)
							if (!std::isnan(currentRatio) && (std::isnan(benchmarkScores[i]) || currentRatio > benchmarkScores[i])) {
								benchmarkScores[i] = currentRatio;
							}
							if (currentStep == targetStep + 1) {
								benchmarkRecorded[i] = true;
							}
						}
					}

					// Advance to the next pixel. After the last one, WAIT_ZERO_CROSS ends the sweep at 0.0V.
					currentStep++;
					currentState = WAIT_ZERO_CROSS; // Prepare for the next pitch
				}
			}
		}

		outputs[TEST_OUTPUT].setVoltage(out);
	}
};

struct AliasDisplay : TransparentWidget {
	Alias* module;

	float panelHeight = 110.0f;
	float panelWidth = 128.0f;
	int frame = 0;

	const float DISPLAY_TOP_DB = 0.0f;
	const float DISPLAY_BOTTOM_DB = -144.0f;
	const float DISPLAY_STROKE = 0.5f;

	AliasDisplay() : module(nullptr) {
		box.size = Vec(panelWidth, panelHeight);
	}

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1 || !module) return;

		nvgBeginPath(args.vg);
		nvgRect(args.vg, 0, 0, panelWidth, panelHeight);
		nvgFillColor(args.vg, nvgRGBA(0x00, 0x10, 0x00, 0xFF));
		nvgFill(args.vg);

		std::shared_ptr<Font> font = APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));

		if (font) {
			nvgFontSize(args.vg, 12);
			nvgFontFaceId(args.vg, font->handle);
			nvgFillColor(args.vg, nvgRGBA(0, 255, 0, 255));

			// Status
			std::string statusText = "STATUS: ";
			if (module->currentState == Alias::NOT_READY) statusText += "NOT READY";
			else if (module->currentState == Alias::READY) statusText += "READY";
			else if (module->currentState == Alias::FINISHED) statusText += "FINISHED";
			else {
				statusText += "WORKING";
				if (frame > 45) statusText += ".";
				if (frame > 30) statusText += ".";
				if (frame > 15) statusText += ".";
			}
			nvgText(args.vg, 0, 10, statusText.c_str(), nullptr);

			// Benchmarks
			if (module->currentState != Alias::READY && module->currentState != Alias::NOT_READY) {
				for (int i = 0; i < 3; i++) {
					std::string label = module->benchmarkLabels[i];

					if (!module->benchmarkRecorded[i]) {
						nvgText(args.vg, 0, 25 + (i * 12), string::f("%s    --- dB", label.c_str()).c_str(), nullptr);
					} else if (std::isnan(module->benchmarkScores[i])) {
						// None of its three steps got anything back
						nvgText(args.vg, 0, 25 + (i * 12), string::f("%s    n/a", label.c_str()).c_str(), nullptr);
					} else if (std::isinf(module->benchmarkScores[i])) {
						// Perfect score (Noise was 0.0, so log10 hit negative infinity)
						nvgText(args.vg, 0, 25 + (i * 12), string::f("%s   -inf dB", label.c_str()).c_str(), nullptr);
					} else {
						nvgText(args.vg, 0, 25 + (i * 12), string::f("%s %+6.1f dB", label.c_str(), module->benchmarkScores[i]).c_str(), nullptr);
					}
				}
			}
			//nvgText(args.vg, 0, 25 + (3 * 12), string::f("%+6.1f / %+6.1f", module->debugValue, module->sweepFreq).c_str(), nullptr);

			// mode
			nvgFillColor(args.vg, nvgRGBA(0, 255, 0, 255));
			nvgTextAlign(args.vg, NVG_ALIGN_RIGHT | NVG_ALIGN_TOP );
			// The mode of the sweep running or shown (taken when it started), not the button
			std::string modeText = module->mode ? "VCO" : "FX";
			nvgText(args.vg, panelWidth, 55, modeText.c_str(), nullptr);

			// samplerate
			nvgFillColor(args.vg, nvgRGBA(0, 255, 0, 255));
			nvgTextAlign(args.vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP );
			std::string rateText = string::f("%.1fK Hz  %.2gs", std::round(module->lastSampleRate * 0.01f) * 0.1f, module->activeSettleTime);
			nvgText(args.vg, 0, 55, rateText.c_str(), nullptr);
		}

		// Line Graph
		if (module->currentState != Alias::READY && module->currentState != Alias::NOT_READY) {

			float graphX = 0.0f;
			float graphY = 65.0f;
			float graphWidth = panelWidth;
			float graphHeight = 45.0f;

			// Draw graph background bounding box
			nvgBeginPath(args.vg);
			nvgRect(args.vg, graphX, graphY, graphWidth, graphHeight);
			nvgFillColor(args.vg, nvgRGBA(0x00, 0x22, 0x00, 0xFF));
			nvgFill(args.vg);

			// Draw vertical grid lines
			const float sRate = (module->lastSampleRate > 0) ? module->lastSampleRate : 44100.0f;
			const float binRes = sRate / float(Alias::FFT_SIZE);
			const float startFreq = std::round(Alias::START_HZ / binRes) * binRes;

			nvgBeginPath(args.vg);
			for (int i = 0; i < 3; i++) {
				const float targetLogP = std::log(module->targetFrequencies[i] / startFreq) / std::log(Alias::END_HZ / startFreq);
				const float x = graphX + targetLogP * graphWidth;

				nvgMoveTo(args.vg, x, graphY);
				nvgLineTo(args.vg, x, graphY + graphHeight);
			}
			// draw horiz lines
			float sixty = (-60.f - DISPLAY_BOTTOM_DB) / (DISPLAY_TOP_DB - DISPLAY_BOTTOM_DB);
			sixty = graphY + graphHeight - (sixty * graphHeight);
			float hundredtwenty = (-120.f - DISPLAY_BOTTOM_DB) / (DISPLAY_TOP_DB - DISPLAY_BOTTOM_DB);
			hundredtwenty = graphY + graphHeight - (hundredtwenty * graphHeight);
			nvgMoveTo(args.vg, 0, sixty);
			nvgLineTo(args.vg, graphWidth, sixty);
			nvgMoveTo(args.vg, 0, hundredtwenty);
			nvgLineTo(args.vg, graphWidth, hundredtwenty);
			nvgStrokeColor(args.vg, nvgRGBA(0x00, 0x55, 0x00, 0xFF)); // Faint dark green
			nvgStrokeWidth(args.vg, DISPLAY_STROKE);
			nvgStroke(args.vg);

			// Draw the THD curve
			nvgSave(args.vg);
			nvgScissor(args.vg, graphX, graphY, graphWidth, graphHeight);
			nvgBeginPath(args.vg);
			bool penDown = false;
			for (int i = 0; i < Alias::STEPS; i++) {
				const float ratio = module->ratioCurve[i];
				if (std::isnan(ratio)) {
					// No result (not measured yet, or nothing came back): a gap. Left in, clamp() would put it at the top,
					// as fmin() and fmax() skip a NaN.
					penDown = false;
					continue;
				}
				float x = graphX + (i / float(Alias::STEPS-1)) * graphWidth;

				// Map -144dB (bottom) to 0dB (top)
				float normalizedY = (ratio - DISPLAY_BOTTOM_DB) / (DISPLAY_TOP_DB - DISPLAY_BOTTOM_DB);
				normalizedY = clamp(normalizedY, -100.0f, 1.0f);// 1.0 is top

				float y = graphY + graphHeight - (normalizedY * graphHeight);

				if (!penDown) nvgMoveTo(args.vg, x, y);
				else nvgLineTo(args.vg, x, y);
				penDown = true;
			}

			nvgStrokeColor(args.vg, nvgRGBA(0x44, 0xFF, 0x44, 0xFF)); 
			nvgStrokeWidth(args.vg, 0.8f);
			nvgStroke(args.vg);
			nvgRestore(args.vg);
		}
		frame++;
		if (frame >= 60) frame = 0;
	}
};

struct AliasWidget : ModuleWidget {
	AliasWidget(Alias* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/AliasModule.svg")));

		// 10 HP Wide
		if (box.size.x == 0) {
			box.size = Vec(10 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);
		}

		const float HP = RACK_GRID_WIDTH;
		const float centerX = box.size.x / 2.0f;

		addChild(createWidget<ScrewStarAutinn>(Vec(HP, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * HP, 0)));
		addChild(createWidget<ScrewStarAutinn>(Vec(HP, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * HP, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Display Screen
		AliasDisplay* display = new AliasDisplay();
		display->box.pos = Vec(11.0f, 50.0f);
		display->module = module;
		addChild(display);

		// Controls & Ports
		addParam(createParamCentered<RoundMediumAutinnKnob>(Vec(centerX*0.5f, 250.0f), module, Alias::SETTLE_KNOB));
		addParam(createParamCentered<RoundButtonSmallAutinn>(Vec(centerX, 200.0f), module, Alias::START_BUTTON));
		addParam(createParamCentered<RoundToggleButtonSmallAutinn>(Vec(centerX*1.5f, 250.0f), module, Alias::VCO_MODE_SWITCH));
		
		addOutput(createOutputCentered<OutPortAutinn>(Vec(centerX - 25.0f, 300.0f+HALF_PORT), module, Alias::TEST_OUTPUT));
		addInput(createInputCentered<InPortAutinn>(Vec(centerX + 25.0f, 300.0f+HALF_PORT), module, Alias::RETURN_INPUT));
	}
};

Model* modelAlias = createModel<Alias, AliasWidget>("Alias");