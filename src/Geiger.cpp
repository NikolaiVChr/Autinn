#include "Autinn.hpp"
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

/*
BACKGROUND RADIATION OPTION (added Dec 2026, Autinn 2.6.41)

  The knob's fully anti-clockwise position is the background radiation, 0.02 mR/h (about 26 clicks a minute), and the
  CV can't go below it. The context menu option "Background radiation" (on by default) can turn it off. Fully anti-clockwise is
  then silent, and near there the clicks thin out smoothly. The knob tooltip then shows 0 mR/h fully anti-clockwise.
*/

/*
EQUIPMENT: THE SOUND OF THE COUNTS (added Dec 2026, Autinn 2.6.41)

  The context menu "Equipment" picks how a count sounds. Each is modelled on a real kind of counter:
    50'ties Geiger-counter: the tube's pulse straight into a speaker, the simplest audio counter. The original sound,
      and the default, so older patches keep it.
    Civil Defence headphones (CD V-700 / DP-5): the same short pulse, amplified, into a small earpiece, as the US CD V-700
      and the Soviet DP-5 survey meters had. No bass (highpass), a dry ring at the diaphragm (bandpass).
    Modern Piezo-tube based: a pulse stretcher (about 1.5 ms, as in modern kits and handhelds, since the tube's own
      pulse is too short to hear) into a piezo element. It ticks at both edges of the pulse and rings at its own pitch.
    Beeper chirp models: a short beep per count (an oscillator gated by the count), as many handheld dosimeters do. A
      count during a beep starts it again, so fast counts merge into a tone.
    Dosimeter chirper: a personal radiation monitor that chirps once per CHIRP_COUNTS counts, 1.5 chirps a minute per
      mR/h, as worn near reactors. Very sparse at low levels (about one chirp per 33 minutes at background), as the
      real thing is. TRIG chirps at once, so the input stays playable.
  The pitches and ring times are design choices tuned by ear, not measurements of specific devices.
  Their gains are set by measuring one count (see
  below), so they are about as loud as the 50s counter and squash less than it does; the headphones are 3.7 dB quieter.
  Fix: The pulse, beep and chirp lengths are times, so every sound is now the same at any sample rate (tested 44.1 to 768 kHz).
*/

// Sounds other than the 50s counter (see EQUIPMENT above). The gains are set by measuring a single
// count: loudness (loudest 5 ms RMS) like the 50s counter's 0.91 V, and no more of the sound in the tanh's squashing
// range (input above 1) than the 50s counter's 18 % of its click.
static const float EAR_HIGHPASS_HZ = 400.0f;   // a small earpiece gives no bass
static const float EAR_RESONANCE_HZ = 2400.0f; // its diaphragm rings here
static const float EAR_Q = 2.5f;
static const float EAR_PULSE_S = 0.0001f;      // the tube pulse, amplified, 0.1 ms
static const float EAR_GAIN = 10.0f;        // 26 % squashed, 3.7 dB quieter: a small earpiece can't do more cleanly
static const float PIEZO_RESONANCE_HZ = 3900.0f;
static const float PIEZO_Q = 14.0f;
static const float PIEZO_PULSE_S = 0.0015f;    // pulse stretcher, 1.5 ms: a tick at each edge
static const float PIEZO_GAIN = 28.0f;      // 13 % squashed, as loud
static const float BEEP_HZ = 3200.0f;
static const float BEEP_Q = 8.0f;
static const float BEEP_S = 0.008f;            // one short beep per count
static const float BEEP_GAIN = 0.75f;       // clean, as loud
static const float CHIRP_START_HZ = 4400.0f;   // a chirp falls in pitch
static const float CHIRP_END_HZ = 3600.0f;
static const float CHIRP_Q = 5.0f;
static const float CHIRP_S = 0.03f;
static const float CHIRP_GAIN = 0.75f;      // clean, as loud
// Dosimeter chirper: one chirp per this many counts. 1 mR/h is 21.666 counts a second, 1300 a minute, and the chirper
// gives 1.5 chirps a minute per mR/h: 1300 / 1.5 = 867 counts per chirp.
static const int CHIRP_COUNTS = 867;

struct Geiger : Module {
    enum ParamIds {
        RAD_PARAM,
        /*HZ_LOW,
        HZ_HIGH,
        Q,*/
        NUM_PARAMS
    };
    enum InputIds {
        TRIG_INPUT,
        RAD_CV_INPUT,
        NUM_INPUTS
    };
    enum OutputIds {
        AUDIO_OUTPUT,
        NUM_OUTPUTS
    };
    enum LightIds {
        ACT_LIGHT,
        NUM_LIGHTS
    };

    dsp::SchmittTrigger triggers[16];
    dsp::BiquadFilter speakerFilter[16];
    dsp::BiquadFilter dcBlocker[16]; // Restores speaker to center

    int pulseTimer[16] = {};

    float lightDecay = 0.0f;
    int stepDivider = 33;
    float filter_f = 0.0f;
    float filter_hp_f = 0.0f;

    // 1 mR/h ~= 1300 CPM (SBM-20 tube) -> ~21.666 Hz
    const float HZ_PER_MRH = 21.666f;

    // Display Scaling
    // 0.02 mR/h (Background) to 50.0 mR/h
    const float DISP_BASE = 2500.0f;
    const float DISP_MULT = 0.02f;
    const float DISP_OFFSET = 0.0f;

    // Background radiation option (see BACKGROUND RADIATION OPTION at the top of the file). Set from the context menu
    // (UI thread), read by process().
    bool background = true;

    // Sound of the counts (see EQUIPMENT at the top of the file). Context menu index and saved value.
    enum Sounds {
        SOUND_50S,// 50'ties Geiger-counter: tube pulse straight into a speaker, as before
        SOUND_HEADPHONES,// Civil Defence headphones (CD V-700 / DP-5)
        SOUND_PIEZO,// Modern Piezo-tube based
        SOUND_BEEPER,// Beeper chirp models: a short beep per count
        SOUND_CHIRPER,// Dosimeter chirper: one chirp per CHIRP_COUNTS counts
        NUM_SOUNDS
    };
    int sound = SOUND_50S;

    // Per channel state of the other sounds.
    int toneTimer[16] = {};// samples left of the pulse, beep or chirp
    int toneLength[16] = {};// its length in samples
    float tonePhase[16] = {};// beep and chirp oscillator, 0..1
    int chirpCount[16] = {};// counts since the last chirp
    dsp::BiquadFilter resonator[16];
    dsp::BiquadFilter earHighpass[16];
    float voiceRate = 0.0f;// sample rate and sound the two filters above are set for
    int voiceSound = -1;

    /// Filters for the sound in use, at this sample rate.
    void setVoiceFilters(const float sampleRate) {
        const float st = 1.0f / sampleRate;
        float f = 0.0f, q = 1.0f;
        switch (sound) {
            case SOUND_HEADPHONES: f = EAR_RESONANCE_HZ; q = EAR_Q; break;
            case SOUND_PIEZO: f = PIEZO_RESONANCE_HZ; q = PIEZO_Q; break;
            case SOUND_BEEPER: f = BEEP_HZ; q = BEEP_Q; break;
            case SOUND_CHIRPER: f = 0.5f * (CHIRP_START_HZ + CHIRP_END_HZ); q = CHIRP_Q; break;
            default: break;
        }
        for (int c = 0; c < 16; c++) {
            resonator[c].setParameters(dsp::BiquadFilter::BANDPASS, std::min(f * st, 0.45f), q, 1.0f);
            earHighpass[c].setParameters(dsp::BiquadFilter::HIGHPASS, std::min(EAR_HIGHPASS_HZ * st, 0.45f), 0.707f, 1.0f);
        }
        voiceRate = sampleRate;
        voiceSound = sound;
    }

    /// One sample of a band-limited square-ish tone (first three odd harmonics), phase 0..1.
    static float beeperWave(const float phase) {
        const float w = 2.0f * float(M_PI) * phase;
        return std::sin(w) + std::sin(3.0f * w) / 3.0f + std::sin(5.0f * w) / 5.0f;
    }

    /// Turn background radiation on or off, and make the knob show the level it gives.
    void setBackground(const bool on) {
        background = on;
        paramQuantities[RAD_PARAM]->displayOffset = on ? DISP_OFFSET : DISP_OFFSET - DISP_MULT;
    }

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "background", json_boolean(background));
        json_object_set_new(rootJ, "sound", json_integer(sound));
        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        json_t* backgroundJ = json_object_get(rootJ, "background");
        setBackground(!backgroundJ || json_boolean_value(backgroundJ));
        json_t* soundJ = json_object_get(rootJ, "sound");
        sound = soundJ ? clamp((int) json_integer_value(soundJ), 0, NUM_SOUNDS - 1) : (int) SOUND_50S;
    }

    void fromJson(json_t* rootJ) override {
        // Older patches and presets have no data, and Rack calls dataFromJson() only when there is data: so the
        // defaults first.
        setBackground(true);
        sound = SOUND_50S;
        Module::fromJson(rootJ);
    }

#ifdef METAMODULE
    void load_state(std::string_view state_data) override {
        // The MetaModule never calls fromJson(). It loads patches, presets and resets through this, and calls
        // dataFromJson() only when there is data, so the same as fromJson() above.
        setBackground(true);
        sound = SOUND_50S;
        Module::load_state(state_data);
    }
#endif

    // Keeps Module::onReset(const ResetEvent&) visible next to the override below (else clang warns that it is hidden).
    using Module::onReset;
    void onReset() override {
        // Initialize turns background radiation back on, and the 50s sound. Rack calls this at the end of
        // Module::onReset(e).
        setBackground(true);
        sound = SOUND_50S;
    }

    Geiger() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        configParam<Param3Digits>(RAD_PARAM, 0.0f, 1.0f, 0.0f, "Radiation", "mR/h", DISP_BASE, DISP_MULT, DISP_OFFSET);

        /*
        configParam<Param3Digits>(HZ_LOW, 20.0f, 400.0f, 40.0f, "LOW", "Hz");
        configParam<Param3Digits>(HZ_HIGH, 750.0f, 5000.0f, 1250.0f, "HIGH", "Hz");
        configParam<Param3Digits>(Q, 0.5f, 3.0f, 2.0f, "Q", "");
        */

        configInput(TRIG_INPUT, "Manual Click Trigger");
        configInput(RAD_CV_INPUT, "Radiation Level CV");
        configOutput(AUDIO_OUTPUT, "Audio Out");
    }

    void process(const ProcessArgs &args) override {
        if (!outputs[AUDIO_OUTPUT].isConnected()) return;

        int channels = std::max(1, inputs[TRIG_INPUT].getChannels());
        channels = std::max(channels, inputs[RAD_CV_INPUT].getChannels());
        outputs[AUDIO_OUTPUT].setChannels(channels);

        float l = 150.0f;//params[HZ_LOW].getValue();//40
        float h = 1250.0f;//params[HZ_HIGH].getValue();//1250
        float qq = 2.25f;//params[Q].getValue();//2.0

        if (stepDivider++ >= 32) {
            stepDivider = 0;


            // Update Filter
            // 2.5kHz Bandpass with high Q gives that sharp plastic click sound.
            float freq = h;
            float q = 2.5f;

            // calculate normalized freq here.
            filter_f = freq * args.sampleTime;
            // If sample rate changes, we should update.

            // Highpass, the Spring restoring the speaker
            // This blocks the DC accumulation at high radiation levels
            filter_hp_f = l * args.sampleTime;

            // dsp::BiquadFilter::setParameters is relatively fast but let's do it safely.
        }

        bool lightActive = false;
        float knob = params[RAD_PARAM].getValue();
        const int snd = sound;
        if (snd != SOUND_50S && (args.sampleRate != voiceRate || snd != voiceSound)) {
            setVoiceFilters(args.sampleRate);
        }

        for (int c = 0; c < channels; c++) {
            bool triggered = false;
            bool counted = false;// a count from the radiation, not from TRIG (the dosimeter chirper needs to know)

            // Triggers
            if (triggers[c].process(inputs[TRIG_INPUT].getChannels() > c?inputs[TRIG_INPUT].getPolyVoltage(c):inputs[TRIG_INPUT].getVoltage())) {
                triggered = true;
            }
            const bool manual = triggered;

            // Stochastic Probability
            float cv = 0.0f;
            if (inputs[RAD_CV_INPUT].isConnected()) {
                cv = (inputs[RAD_CV_INPUT].getChannels() > c?inputs[RAD_CV_INPUT].getPolyVoltage(c):inputs[RAD_CV_INPUT].getVoltage()) * 0.1f;
            }
            float combined_input = clamp(knob + cv, 0.0f, 1.0f);
            float mRh = DISP_MULT * std::pow(DISP_BASE, combined_input) + DISP_OFFSET;
            if (!background) {
                // Only what is above background (see BACKGROUND RADIATION OPTION at the top of the file).
                mRh -= DISP_MULT;
            }

            // 2. Convert mR/h to Hz for the physics engine
            float densityHz = mRh * HZ_PER_MRH;
            float probability = densityHz * args.sampleTime;

            if (random::uniform() < probability) {
                triggered = true;
                counted = true;
            }

            if (snd != SOUND_50S) {
                float out = processVoice(snd, c, manual, counted, args.sampleRate, args.sampleTime);
                outputs[AUDIO_OUTPUT].setVoltage(out, c);
                if (std::abs(out) > 0.1f) lightActive = true;
                continue;
            }

            // Discharge Model
            // If triggered, we start a short current pulse.
            // 5 samples at 44.1kHz is ~0.1ms. This adds "weight" to the click.
            // Kept as that time at every sample rate, rounded to whole samples: exactly 5 samples at 44.1 and 48 kHz, as
            // before 2.6.41, and 10 to 11 at 88.2 and 96 kHz. (Until 2.6.40 it was 5 samples at any rate, so at 96 kHz
            // and up the click was shorter and weaker: -1.9 dB at 96 kHz, -4.7 dB at 192 kHz.)
            if (triggered) {
                pulseTimer[c] = std::max(1, (int) std::lround(5.0 * args.sampleRate / 44100.0));
            }

            float raw_pulse = 0.0f;
            if (pulseTimer[c] > 0) {
                pulseTimer[c]--;
                // A square pulse has harmonics that cut through
                raw_pulse = 1.0f;
            }

            // Speaker Physics
            // Update filter: Lowpass allows the low-end "pop" to pass through.
            // Q = 2.0 simulates the speaker cone ringing slightly after the hit.
            speakerFilter[c].setParameters(dsp::BiquadFilter::LOWPASS, filter_f, qq, 1.0f);

            // Drive the speaker hard
            float out = speakerFilter[c].process(raw_pulse * 10.0f);

            dcBlocker[c].setParameters(dsp::BiquadFilter::HIGHPASS, filter_hp_f, 0.707f, 1.0f);
            out = dcBlocker[c].process(out);

            // Output Transformer/Speaker Saturation
            // This compresses the loud click, making it sound solid rather than spikey.
            out = tanh_fast_high(out);

            // Hard clamp for safety
            out = clamp(out * 2.0f, -5.0f, 5.0f);

            outputs[AUDIO_OUTPUT].setVoltage(out, c);

            if (std::abs(out) > 0.1f) lightActive = true;
        }

        // Light decay animation
        if (lightActive) lightDecay = 1.0f;
        lightDecay *= (1.0f - args.sampleTime * 15.0f); // Fast decay
        lights[ACT_LIGHT].value = lightDecay;
    }

    /// One output sample of a sound other than the 50s counter (see EQUIPMENT at the top of the file).
    float processVoice(const int snd, const int c, const bool manual, const bool counted, const float sampleRate, const float sampleTime) {
        const bool count = manual || counted;
        float drive = 0.0f;
        float x = 0.0f;
        switch (snd) {
            case SOUND_HEADPHONES: {
                // The tube pulse, amplified, into a small earpiece: no bass, a dry ring at the diaphragm.
                if (count) toneTimer[c] = std::max(1, (int) (EAR_PULSE_S * sampleRate));
                if (toneTimer[c] > 0) {
                    toneTimer[c]--;
                    drive = 1.0f;
                }
                x = resonator[c].process(earHighpass[c].process(drive * EAR_GAIN));
            } break;
            case SOUND_PIEZO: {
                // A 1.5 ms pulse into a piezo: it ticks at both edges and rings at its own high pitch.
                if (count) toneTimer[c] = std::max(1, (int) (PIEZO_PULSE_S * sampleRate));
                if (toneTimer[c] > 0) {
                    toneTimer[c]--;
                    drive = 1.0f;
                }
                x = resonator[c].process(drive * PIEZO_GAIN);
            } break;
            case SOUND_BEEPER: {
                // A short beep per count. A count during a beep starts it again, so fast counts become a tone.
                if (count) toneTimer[c] = std::max(1, (int) (BEEP_S * sampleRate));
                if (toneTimer[c] > 0) {
                    toneTimer[c]--;
                    tonePhase[c] += BEEP_HZ * sampleTime;
                    tonePhase[c] -= std::floor(tonePhase[c]);
                    drive = beeperWave(tonePhase[c]);
                }
                x = resonator[c].process(drive * BEEP_GAIN);
            } break;
            case SOUND_CHIRPER: {
                // One chirp per CHIRP_COUNTS counts from the radiation. TRIG chirps at once, so it stays playable.
                bool chirp = manual;
                if (counted && ++chirpCount[c] >= CHIRP_COUNTS) {
                    chirpCount[c] = 0;
                    chirp = true;
                }
                if (chirp) toneTimer[c] = toneLength[c] = std::max(1, (int) (CHIRP_S * sampleRate));
                if (toneTimer[c] > 0) {
                    const float progress = 1.0f - (float) toneTimer[c] / (float) toneLength[c];
                    toneTimer[c]--;
                    tonePhase[c] += (CHIRP_START_HZ + (CHIRP_END_HZ - CHIRP_START_HZ) * progress) * sampleTime;
                    tonePhase[c] -= std::floor(tonePhase[c]);
                    drive = beeperWave(tonePhase[c]);
                }
                x = resonator[c].process(drive * CHIRP_GAIN);
            } break;
            default: break;
        }
        // The same output stage as the 50s counter.
        return clamp(tanh_fast_high(x) * 2.0f, -5.0f, 5.0f);
    }
};

struct GeigerWidget : ModuleWidget {
    GeigerWidget(Geiger *module) {
        setModule(module);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/RadModule.svg")));

        addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
        addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        // Knob
        //addParam(createParam<RoundMediumAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 150), module, Geiger::RAD_PARAM));
        auto radKnob = createParam<AutinnArcMidKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 150), module, Geiger::RAD_PARAM);
        radKnob->setModulation(Geiger::RAD_CV_INPUT, [](float cv, float val, float att) {
                            return clamp(val + cv*0.1f, 0.0f, 1.0f);
                        });
        addParam(radKnob);
        /*
        // debug knobs
        addParam(createParam<RoundSmallAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 180), module, Geiger::HZ_LOW));
        addParam(createParam<RoundSmallAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 220), module, Geiger::HZ_HIGH));
        addParam(createParam<RoundSmallAutinnKnob>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_KNOB_MED, 260), module, Geiger::Q));
        */

        // Light
        addChild(createLight<MediumLight<GreenLight>>(Vec(3 * RACK_GRID_WIDTH*0.5-9.378*0.5, 75), module, Geiger::ACT_LIGHT));

        // Inputs
        addInput(createInput<InPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 200), module, Geiger::TRIG_INPUT));
        addInput(createInput<InPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 115), module, Geiger::RAD_CV_INPUT));

        // Output
        addOutput(createOutput<OutPortAutinn>(Vec(3 * RACK_GRID_WIDTH*0.5-HALF_PORT, 300), module, Geiger::AUDIO_OUTPUT));
    }

    void appendContextMenu(Menu* menu) override {
        Geiger* a = dynamic_cast<Geiger*>(module);
        assert(a);

        menu->addChild(new MenuLabel());
        menu->addChild(createIndexSubmenuItem("Equipment",
            {"50'ties Geiger-counter", "Civil Defence headphones (CD V-700 / DP-5)", "Modern Piezo-tube based", "Beeper chirp models", "Dosimeter chirper"},
            [=]() { return size_t(a->sound); },
            [=](size_t s) { a->sound = (int) s; }));
        menu->addChild(createBoolMenuItem("Background radiation", "",
            [=]() { return a->background; },
            [=](bool on) { a->setBackground(on); }));
    }
};

Model *modelGeiger = createModel<Geiger, GeigerWidget>("Geiger");