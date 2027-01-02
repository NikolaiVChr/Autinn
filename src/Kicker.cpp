#include "Autinn.hpp"
#include "Autinn-dsp.hpp"
#include "Autinn-drumhead.hpp"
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

struct Kicker : Module {
    enum ParamIds {
        FREQ_PARAM,
        VOL_DECAY_PARAM,
        SWEEP_PARAM, // Pitch Envelope Depth
        CLICK_PARAM, // Transient Level
        DRIVE_PARAM,
        PITCH_DECAY_PARAM,
        BLEND_PARAM, // Machine to acoustic
        NUM_PARAMS
    };
    enum InputIds {
        TRIG_INPUT,
        VOCT_INPUT,
        ACCENT_INPUT,
        DECAY_CV_INPUT,
        SWEEP_CV_INPUT,
        CLICK_CV_INPUT,
        PITCH_DECAY_CV_INPUT,
        DRIVE_CV_INPUT,
        BLEND_CV_INPUT,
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

    static constexpr int MAX_CHANNELS = 16;

    // Polyphonic State
    float phase[MAX_CHANNELS] = {};
    float ampEnv[MAX_CHANNELS] = {};
    float pitchEnv[MAX_CHANNELS] = {};
    dsp::SchmittTrigger triggers[MAX_CHANNELS];
    float lightDecay = 0.0f;
    WhiteNoise noise[16];
    float lastClickFilter[16] = {};
    bool activeState[MAX_CHANNELS] = {};

    // The accent CV of a hit. Each voice keeps reading it for CATCH_TIME after its trigger, then holds it for the rest
    // of the hit: in Rack every cable delays a sample, so a sequencer's accent can come a sample or two after its
    // trigger, and an accent moving later must not bend the tail.
    static constexpr float CATCH_TIME = 0.003f;
    float catchLeft[MAX_CHANNELS] = {};   // seconds left to catch this hit's accent
    float accent[MAX_CHANNELS] = {};      // 0 to 1: the max seen in the catch time
    float decayCv[MAX_CHANNELS] = {};     // V
    float sweepCv[MAX_CHANNELS] = {};     // V
    float clickCv[MAX_CHANNELS] = {};     // V
    float pitchDecayCv[MAX_CHANNELS] = {};// V
    float driveCv[MAX_CHANNELS] = {};     // V
    float blendCv[MAX_CHANNELS] = {};     // V

    float vcaDecayCoeff[MAX_CHANNELS] = {};
    float envBlend[MAX_CHANNELS] = {};
    float sweepDepthOct[MAX_CHANNELS] = {};
    float clickLevel[MAX_CHANNELS] = {};
    float pitchDecayCoeff[MAX_CHANNELS] = {};
    float drive[MAX_CHANNELS] = {};

    // The acoustic side. It only runs with BLEND above 0; at 0 the sums are the same as before there was a BLEND.
    drumhead::Morph morph[MAX_CHANNELS];
    drumhead::KickHead head[MAX_CHANNELS];
    float sweepAmount[MAX_CHANNELS] = {};   // SWEEP with its CV

    static constexpr float DECAY_MIN = 0.1f;
    static constexpr float DECAY_MAX = 0.8f;
    static constexpr float SWEEP_MAX = 1.4f;
    static constexpr float CLICK_MAX = 1.0f;
    static constexpr float DRIVE_MAX = 5.0f;          // 0 to 5: gain 1 to 6
    static constexpr float PITCH_DECAY_MIN = 0.005f;  // s
    static constexpr float PITCH_DECAY_MAX = 0.1f;

    int stepDivider = 33;
    float noiseGain = 1.0f;
    float baseFreq = 60.0f;
    // The knobs, read every 33 samples
    float sweepKnob = 0.0f;
    float clickKnob = 0.0f;
    float driveKnob = 0.0f;
    float decayKnob = 0.2f;
    float pitchDecayKnob = 0.035f;
    float blendKnob = 0.0f;
    float sampleRate = 44100.0f;
    float clickAlpha = 0.0f;

    Kicker() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        configParam(FREQ_PARAM, 30.0f, 200.0f, dsp::FREQ_C4/4.0f, "Tune", " Hz");
        configParam<Param3Digits>(VOL_DECAY_PARAM, DECAY_MIN, DECAY_MAX, 0.2f, "Vol Decay", " s");
        configParam<Param4Digits>(SWEEP_PARAM, 0.0f, SWEEP_MAX, 0.35f, "Sweep", "%",0, 100);
        configParam<Param4Digits>(CLICK_PARAM, 0.0f, CLICK_MAX, 0.5f, "Click", "%",0, 100);
        configParam<Param3Digits>(DRIVE_PARAM, 0.0f, DRIVE_MAX, 1.0f, "Drive", ""); // 0 to 5x gain
        configParam<Param3Digits>(PITCH_DECAY_PARAM, PITCH_DECAY_MIN, PITCH_DECAY_MAX, 0.035f, "Pitch Decay", " ms",0,1000);

        configParam(BLEND_PARAM, 0.0f, 1.0f, 0.0f, "Blend", "% acoustic", 0.0f, 100.0f)
            ->description = "0 % = drum machine. 100 % = acoustic.";

        configInput(TRIG_INPUT, "Trigger");
        configInput(VOCT_INPUT, "V/Oct");
        configInput(ACCENT_INPUT, "Accent amount");
        configInput(DECAY_CV_INPUT, "Vol Decay CV");
        configInput(SWEEP_CV_INPUT, "Sweep CV");
        configInput(CLICK_CV_INPUT, "Click CV");
        configInput(PITCH_DECAY_CV_INPUT, "Pitch Decay CV");
        configInput(DRIVE_CV_INPUT, "Drive CV");
        configInput(BLEND_CV_INPUT, "Blend CV");
        configOutput(AUDIO_OUTPUT, "Audio");

        for (int i = 0; i < 16; i++) {
            // A seed of its own for every channel and every module: with fixed seeds, two Stomp modules hit by the
            // same trigger made exactly the same noise, as the noise only runs while the drum sounds.
            noise[i].seed(random::u32());
        }
        for (int i = 0; i < MAX_CHANNELS; i++) {
            head[i].noise.seed(random::u32());
        }
    }

    void onReset(const ResetEvent& e) override {
        Module::onReset(e);
        for (int c = 0; c < MAX_CHANNELS; c++) {
            phase[c] = 0.0f;
            ampEnv[c] = 0.0f;
            pitchEnv[c] = 0.0f;
            activeState[c] = false;
            catchLeft[c] = 0.0f;
            accent[c] = 0.0f;
            decayCv[c] = 0.0f;
            sweepCv[c] = 0.0f;
            clickCv[c] = 0.0f;
            pitchDecayCv[c] = 0.0f;
            driveCv[c] = 0.0f;
            blendCv[c] = 0.0f;
            head[c].clear();
            outputs[AUDIO_OUTPUT].setVoltage(0.0f, c);
        }
    }

    /// A port's voltage for channel c, or 0 when it is not finite (NaN from a misbehaving module)
    float finitePolyVoltage(int id, int c) {
        const float v = inputs[id].getPolyVoltage(c);
        return std::isfinite(v) ? v : 0.0f;
    }

    /// Done here and not in the per-sample code, so the per-sample sums are the same as before the CVs: at 0 V, or
    /// unplugged, every value here is exactly the knob's.
    void voiceSettings(int c) {
        const float decayValVca = knobPlusCv(decayKnob, decayCv[c], DECAY_MIN, DECAY_MAX);
        // vca envelope decay
        vcaDecayCoeff[c] = std::exp(-1.0f / (decayValVca * sampleRate));
        // Adaptive envelope blend
        envBlend[c] = clamp((decayValVca - 0.4f) * 5.0f, 0.0f, 1.0f);

        const float sweep = knobPlusCv(sweepKnob, sweepCv[c], 0.0f, SWEEP_MAX);
        sweepDepthOct[c] = sweep * 5.0f;//since we allow up to 140%, we allow up to 7 octaves

        clickLevel[c] = knobPlusCv(clickKnob, clickCv[c], 0.0f, CLICK_MAX);
        drive[c] = 1.0f + knobPlusCv(driveKnob, driveCv[c], 0.0f, DRIVE_MAX);

        // Pitch envelope creates the thump - needs to be faster than amp envelope
        const float decayValPitch = knobPlusCv(pitchDecayKnob, pitchDecayCv[c], PITCH_DECAY_MIN, PITCH_DECAY_MAX);
        pitchDecayCoeff[c] = std::exp(-1.0f / (decayValPitch * sampleRate));
    }

    /// The machine's vca envelope, as in process()
    float machineEnvelope(int c) const {
        const float squared = ampEnv[c] * ampEnv[c];
        return squared + (ampEnv[c] - squared) * envBlend[c];
    }

    /// BLEND and what the acoustic side needs of the other knobs
    void blendSettings(int c) {
        const bool wasMachine = !(morph[c].amount > 0.0f);
        morph[c].set(knobPlusCv(blendKnob, blendCv[c], 0.0f, 1.0f), drumhead::KickHead::BODY_LEVEL);
        if (morph[c].amount > 0.0f) {
            const float decay = knobPlusCv(decayKnob, decayCv[c], DECAY_MIN, DECAY_MAX);
            sweepAmount[c] = knobPlusCv(sweepKnob, sweepCv[c], 0.0f, SWEEP_MAX);
            head[c].setSampleRate(sampleRate);
            // The machine's body falls with its vca envelope, or with that squared: twice as fast
            head[c].setTimes(morph[c], decay, decay * (0.5f + 0.5f * envBlend[c]),
                    knobPlusCv(pitchDecayKnob, pitchDecayCv[c], PITCH_DECAY_MIN, PITCH_DECAY_MAX));
            // The head's own envelope only starts at a hit
            if (wasMachine && activeState[c] && !head[c].sounding()) head[c].takeOver(machineEnvelope(c));
        }
        else if (head[c].sounding()) head[c].clear();   // or its tail would come back when BLEND does
    }

    /// Every CV of channel c, then voice
    void readCvs(int c) {
        decayCv[c] = finitePolyVoltage(DECAY_CV_INPUT, c);
        sweepCv[c] = finitePolyVoltage(SWEEP_CV_INPUT, c);
        clickCv[c] = finitePolyVoltage(CLICK_CV_INPUT, c);
        pitchDecayCv[c] = finitePolyVoltage(PITCH_DECAY_CV_INPUT, c);
        driveCv[c] = finitePolyVoltage(DRIVE_CV_INPUT, c);
        blendCv[c] = finitePolyVoltage(BLEND_CV_INPUT, c);
        voiceSettings(c);
        blendSettings(c);
    }

    float blended(int c, float dt);
    void process(const ProcessArgs &args) override;
};

/// One sample of a voice with BLEND above 0. The first part is the machine as in process(), which is kept apart and
/// as it was: with this in the middle of it, the compiler ordered its sums differently, and old patches came out
/// different, 96 dB down. Now they are the same bit for bit with clang, and to the last bit (-154 dB) with gcc.
float Kicker::blended(int c, float dt) {
    ampEnv[c] *= vcaDecayCoeff[c];
    pitchEnv[c] *= pitchDecayCoeff[c];

    if (ampEnv[c] <= 0.001f && pitchEnv[c] <= 0.001f && !head[c].sounding()) {
        ampEnv[c] = 0.0f;
        pitchEnv[c] = 0.0f;
        activeState[c] = false;
        return 0.0f;
    }

    const float voct = inputs[VOCT_INPUT].getPolyVoltage(c);
    const float sweepOctaves = head[c].pitch(morph[c], pitchEnv[c] * pitchEnv[c] * sweepDepthOct[c], sweepAmount[c]);
    const float freq = baseFreq * std::exp2f(voct + sweepOctaves);
    phase[c] += freq * dt;
    if (phase[c] >= 1.0f) phase[c] -= 1.0f;
    const float body = sin(phase[c] * 2.0f * M_PI);

    const float white = noise[c].next() * noiseGain;
    lastClickFilter[c] += clickAlpha * (white - lastClickFilter[c]);
    const float pEnv2 = pitchEnv[c] * pitchEnv[c];
    const float clickAmount = clickLevel[c] * (1.0f + 0.5f * accent[c]);
    const float click = (white - lastClickFilter[c]) * pEnv2 * pEnv2 * clickAmount;

    // From here the head: see Autinn-drumhead.hpp
    const float mix = head[c].process(morph[c], body, freq, click, clickAmount);
    return tanh_fast_low(mix * drive[c] * (1.0f + accent[c])) * 5.0f;
}

void Kicker::process(const ProcessArgs &args) {
    if (!outputs[AUDIO_OUTPUT].isConnected()) return;

    int channels = std::max(1, inputs[TRIG_INPUT].getChannels());
    outputs[AUDIO_OUTPUT].setChannels(channels);

    float dt = args.sampleTime;

    if (stepDivider++ >= 32) {
        stepDivider = 0;

        // As rate goes up, we boost the noise to maintain constant Power Density
        noiseGain = std::sqrt(args.sampleRate / 44100.0f);

        baseFreq = params[FREQ_PARAM].getValue();
        sweepKnob = params[SWEEP_PARAM].getValue();
        clickKnob = params[CLICK_PARAM].getValue();
        driveKnob = params[DRIVE_PARAM].getValue();
        decayKnob = params[VOL_DECAY_PARAM].getValue();
        pitchDecayKnob = params[PITCH_DECAY_PARAM].getValue();
        blendKnob = params[BLEND_PARAM].getValue();
        sampleRate = args.sampleRate;

        float clickCutoffFreq = 1750.0f;// 1000=wood/knock, 2500=synth click.
        clickAlpha = 1.0f - std::exp(-2.0f * M_PI * clickCutoffFreq * dt);

        // The knobs plus the CVs, per voice. Only the voices in use.
        for (int c = 0; c < channels; c++) {
            readCvs(c);
        }
    }


    bool lightActive = false;

    for (int c = 0; c < channels; c++) {
        // Trigger Logic
        float trigVoltage = inputs[TRIG_INPUT].getPolyVoltage(c);
        if (triggers[c].process(trigVoltage)) {
            ampEnv[c] = 1.0f;
            pitchEnv[c] = 1.0f;
            phase[c] = 0.25f; // Reset phase for consistent punch
            activeState[c] = true;
            lightActive = true;
            catchLeft[c] = CATCH_TIME;
            accent[c] = 0.0f;
            // The hit starts with the CVs as they are now
            readCvs(c);
            if (morph[c].amount > 0.0f) {
                phase[c] *= 1.0f - morph[c].amount;   // a head starts from rest, with the beater's slap for the punch
                head[c].hit();
            }
        }
        if (catchLeft[c] > 0.0f) {
            catchLeft[c] -= dt;
            // Accent: 0 V (or unplugged) a hit as always, 10 V full accent; the max seen in the catch time
            accent[c] = std::max(accent[c], clamp(finitePolyVoltage(ACCENT_INPUT, c) * 0.1f, 0.0f, 1.0f));
        }

        if (!activeState[c]) {
            outputs[AUDIO_OUTPUT].setVoltage(0.0f, c);
            continue;
        }
        if (morph[c].amount > 0.0f) {
            outputs[AUDIO_OUTPUT].setVoltage(blended(c, dt), c);
            continue;
        }

        // Envelopes
        ampEnv[c] *= vcaDecayCoeff[c];
        pitchEnv[c] *= pitchDecayCoeff[c];

        // If both envelopes are effectively zero, go to sleep.
        if (ampEnv[c] <= 0.001f && pitchEnv[c] <= 0.001f) {
            // Also prevents denormals
            ampEnv[c] = 0.0f;
            pitchEnv[c] = 0.0f;
            activeState[c] = false;
            outputs[AUDIO_OUTPUT].setVoltage(0.0f, c);
            continue;
        }

        // Oscillator
        // Pitch = Base + V/Oct + SweepEnvelope
        float voct = inputs[VOCT_INPUT].getPolyVoltage(c);
        float mod = pitchEnv[c] * pitchEnv[c] * sweepDepthOct[c];
        float freq = baseFreq * std::exp2f(voct + mod);


        float deltaPhase = freq * dt;
        phase[c] += deltaPhase;
        if (phase[c] >= 1.0f) phase[c] -= 1.0f;

        // Sound Generation

        // We use a sine for body with the freq from knob and apply the pitch sweep onto it plus the vca envelope.
        // The vca envelope is linear at high decay knob settings, and squared at low settings.
        // We make a click from filtered noise.
        // Then we apply some drive gain to it all.

        float body = sin(phase[c] * 2.0f * M_PI);

        // Click (Short burst of noise)
        float white = noise[c].next();
        white *= noiseGain;

        //Adaptive Envelope
        // If decay is short (< 0.5s), square the env to make it "Dry/Tight".
        // If decay is long, keep it linear to preserve the "Boom".
        float linearEnv = ampEnv[c];              // Boomy (Linear)
        float squaredEnv = ampEnv[c] * ampEnv[c]; // Dry/Tight (Squared)

        // mix factor based on knob position
        // When Knob < 0.4, factor is 0.0 (Pure Squared/Dry)
        // When Knob > 0.6, factor is 1.0 (Pure Linear/Boomy)
        // Between 0.4 and 0.6, it blends smoothly.
        // So no clicking when turn the knob.
        float finalVcaEnv = squaredEnv + (linearEnv - squaredEnv) * envBlend[c];

        // click
        float filteredClick = lastClickFilter[c] + clickAlpha * (white - lastClickFilter[c]);
        lastClickFilter[c] = filteredClick;
        float highPass = white - filteredClick;// reverse the filter, cause to lazy to change the code
        float pEnv2 = pitchEnv[c] * pitchEnv[c];
        float clickEnv = pEnv2 * pEnv2;
        // Accent hits harder, as on analog drums: more click, and up to twice the drive into the saturation
        float click = highPass * clickEnv * clickLevel[c] * (1.0f + 0.5f * accent[c]);

        // Mix & Saturate
        float signal = (body * finalVcaEnv + click) * drive[c] * (1.0f + accent[c]);
        float x = tanh_fast_low(signal);

        outputs[AUDIO_OUTPUT].setVoltage(x * 5.0f, c);
    }

    // light if any drum triggered
    if (lightActive) lightDecay = 1.0f;
    float lightLambda = 1.0f - (args.sampleTime / 0.2f);
    lightDecay *= std::max(0.0f, lightLambda);
    lights[ACT_LIGHT].value = lightDecay;
}

struct KickerWidget : ModuleWidget {
    KickerWidget(Kicker *module) {
        using namespace drumPanel;
        setModule(module);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/KickerModule.svg")));

        addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
        addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        // Top: TUNE and DECAY, the activity light between them
        addParam(createParamCentered<RoundMediumAutinnKnob>(Vec(BIG_KNOB_X[0], BIG_KNOB_Y), module, Kicker::FREQ_PARAM));
        auto* decayKnob = createParamCentered<AutinnArcMidKnob>(Vec(BIG_KNOB_X[1], BIG_KNOB_Y), module, Kicker::VOL_DECAY_PARAM);
        decayKnob->setModulation(Kicker::DECAY_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, Kicker::DECAY_MIN, Kicker::DECAY_MAX);
                });
        addParam(decayKnob);
        addChild(createLightCentered<SmallLight<GreenLight>>(Vec(LIGHT_X, BIG_KNOB_Y), module, Kicker::ACT_LIGHT));

        // Row 1: SWEEP, CLICK, P.DECAY, DRIVE (each with a CV, so each shows it)
        auto* sweepKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[0], ROW_Y[0]), module, Kicker::SWEEP_PARAM);
        sweepKnob->setModulation(Kicker::SWEEP_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, Kicker::SWEEP_MAX);
                });
        addParam(sweepKnob);
        auto* clickKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[1], ROW_Y[0]), module, Kicker::CLICK_PARAM);
        clickKnob->setModulation(Kicker::CLICK_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, Kicker::CLICK_MAX);
                });
        addParam(clickKnob);
        auto* pitchDecayKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[2], ROW_Y[0]), module, Kicker::PITCH_DECAY_PARAM);
        pitchDecayKnob->setModulation(Kicker::PITCH_DECAY_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, Kicker::PITCH_DECAY_MIN, Kicker::PITCH_DECAY_MAX);
                });
        addParam(pitchDecayKnob);
        auto* driveKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[3], ROW_Y[0]), module, Kicker::DRIVE_PARAM);
        driveKnob->setModulation(Kicker::DRIVE_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, Kicker::DRIVE_MAX);
                });
        addParam(driveKnob);

        // Row 2: TRIG, ACCENT, BLEND
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[1]), module, Kicker::TRIG_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[1]), module, Kicker::ACCENT_INPUT));
        auto* blendKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[3], ROW_Y[1]), module, Kicker::BLEND_PARAM);
        blendKnob->setModulation(Kicker::BLEND_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, 1.0f);
                });
        addParam(blendKnob);

        // Row 3: CVs for SWEEP, CLICK, P.DECAY and BLEND, under their knobs
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[2]), module, Kicker::SWEEP_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[2]), module, Kicker::CLICK_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[2], ROW_Y[2]), module, Kicker::PITCH_DECAY_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[3], ROW_Y[2]), module, Kicker::BLEND_CV_INPUT));

        // Row 4: V/OCT, DECAY CV, and DRIVE CV under its knob
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[3]), module, Kicker::VOCT_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[3]), module, Kicker::DECAY_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[3], ROW_Y[3]), module, Kicker::DRIVE_CV_INPUT));

        addOutput(createOutputCentered<OutPortAutinn>(Vec(COLUMN_X[3], OUT_Y), module, Kicker::AUDIO_OUTPUT));
    }
};

Model *modelKicker = createModel<Kicker, KickerWidget>("Kicker");