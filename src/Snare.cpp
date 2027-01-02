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

struct Snare : Module {
    enum ParamIds {
        FREQ_PARAM,
        DECAY_PARAM,
        SWEEP_PARAM,
        SNAP_PARAM,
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
        SNAP_CV_INPUT,
        SWEEP_CV_INPUT,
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

    static const int MAX_CHANNELS = 16;

    float phase[MAX_CHANNELS] = {};
    float ampEnv[MAX_CHANNELS] = {};
    float noiseEnv[MAX_CHANNELS] = {}; // Separate envelope for noise tail
    float pitchEnv[MAX_CHANNELS] = {};
    dsp::SchmittTrigger triggers[MAX_CHANNELS];
    float lightDecay = 0.0f;

    // Highpass filter state for the noise (Simple 1-pole)
    float noiseHp[MAX_CHANNELS] = {};
    dsp::BiquadFilter wireFilter[MAX_CHANNELS];
    WhiteNoise noise[16];

    int stepDivider = 33;
    float baseFreq;
    float noiseGain;
    // The knobs, read every 33 samples
    float snapKnob = 0.25f;
    float decayKnob = 0.2f;
    float sweepKnob = 0.2f;
    float driveKnob = 1.0f;
    float pitchDecayKnob = 0.04f;
    float blendKnob = 0.0f;
    float sampleTime = 1.0f / 44100.0f;

    // The accent CV of a hit. Each voice keeps reading it for CATCH_TIME after its trigger, then holds it for the rest
    // of the hit: in Rack every cable delays a sample, so a sequencer's accent can come a sample or two after its
    // trigger, and an accent moving later must not bend the tail.
    static constexpr float CATCH_TIME = 0.003f;
    float catchLeft[MAX_CHANNELS] = {};   // seconds left to catch this hit's accent
    float accent[MAX_CHANNELS] = {};      // 0 to 1: the max seen in the catch time
    float decayCv[MAX_CHANNELS] = {};     // V
    float snapCv[MAX_CHANNELS] = {};      // V
    float sweepCv[MAX_CHANNELS] = {};     // V
    float pitchDecayCv[MAX_CHANNELS] = {};// V
    float driveCv[MAX_CHANNELS] = {};     // V
    float blendCv[MAX_CHANNELS] = {};     // V

    // What each voice plays with: the knobs plus its CVs, from voiceSettings().
    float bodyCoeff[MAX_CHANNELS] = {};
    float noiseCoeff[MAX_CHANNELS] = {};
    float snapLevel[MAX_CHANNELS] = {};
    float sweepDepth[MAX_CHANNELS] = {};      // Hz
    float pitchDecayCoeff[MAX_CHANNELS] = {};
    float drive[MAX_CHANNELS] = {};

    // The acoustic side. It only runs with BLEND above 0; at 0 the sums are the same as before there was a BLEND.
    drumhead::Morph morph[MAX_CHANNELS];
    drumhead::SnareHead head[MAX_CHANNELS];

    static constexpr float DECAY_MIN = 0.05f;
    static constexpr float DECAY_MAX = 0.8f;
    static constexpr float SWEEP_MAX = 1.0f;
    static constexpr float SWEEP_HZ = 200.0f;          // the pitch jump at full sweep
    static constexpr float SNAP_MAX = 1.0f;
    static constexpr float DRIVE_MAX = 5.0f;           // 0 to 5: gain 1 to 6
    static constexpr float PITCH_DECAY_MIN = 0.005f;   // s
    static constexpr float PITCH_DECAY_MAX = 0.1f;


    Snare() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);
        configParam(FREQ_PARAM, 100.0f, 400.0f, dsp::FREQ_C4/2.0f, "Tune", " Hz");
        configParam<Param3Digits>(DECAY_PARAM, DECAY_MIN, DECAY_MAX, 0.2f, "Decay", " s");
        configParam<Param4Digits>(SWEEP_PARAM, 0.0f, SWEEP_MAX, 0.2f, "Sweep", "%",0, 100);
        configParam<Param4Digits>(SNAP_PARAM, 0.0f, SNAP_MAX, 0.25f, "Snappy", "%",0, 100);
        configParam<Param3Digits>(DRIVE_PARAM, 0.0f, DRIVE_MAX, 1.0f, "Drive", "");
        configParam<Param3Digits>(PITCH_DECAY_PARAM, PITCH_DECAY_MIN, PITCH_DECAY_MAX, 0.040f, "Pitch Decay", " ms",0,1000);

        configParam(BLEND_PARAM, 0.0f, 1.0f, 0.0f, "Blend", "% acoustic", 0.0f, 100.0f)
            ->description = "0 % = drum machine. 100 % = acoustic.";

        configInput(TRIG_INPUT, "Trigger");
        configInput(VOCT_INPUT, "V/Oct");
        configInput(ACCENT_INPUT, "Accent amount");
        configInput(DECAY_CV_INPUT, "Decay CV");
        configInput(SNAP_CV_INPUT, "Snappy CV");
        configInput(SWEEP_CV_INPUT, "Sweep CV");
        configInput(PITCH_DECAY_CV_INPUT, "Pitch Decay CV");
        configInput(DRIVE_CV_INPUT, "Drive CV");
        configInput(BLEND_CV_INPUT, "Blend CV");
        configOutput(AUDIO_OUTPUT, "Audio");

        for (int i = 0; i < 16; i++) {
            // A seed of its own for every channel and every module: with fixed seeds, two Punch modules hit by the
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
            noiseEnv[c] = 0.0f;
            catchLeft[c] = 0.0f;
            accent[c] = 0.0f;
            decayCv[c] = 0.0f;
            snapCv[c] = 0.0f;
            sweepCv[c] = 0.0f;
            pitchDecayCv[c] = 0.0f;
            driveCv[c] = 0.0f;
            blendCv[c] = 0.0f;
            head[c].clear();
            outputs[AUDIO_OUTPUT].setVoltage(0.0f, c);
            wireFilter[c].reset();
        }
    }

    /// A port's voltage for channel c, or 0 when it is not finite (NaN from a misbehaving module)
    float finitePolyVoltage(int id, int c) {
        const float v = inputs[id].getPolyVoltage(c);
        return std::isfinite(v) ? v : 0.0f;
    }

    /// At 0 V, or unplugged, every value here is exactly the knob's.
    void voiceSettings(int c) {
        const float decayParam = knobPlusCv(decayKnob, decayCv[c], DECAY_MIN, DECAY_MAX);
        // Body decays slightly faster than noise
        bodyCoeff[c] = 1.0f - (10.0f * sampleTime / decayParam);
        // Noise tail
        noiseCoeff[c] = 1.0f - (5.0f * sampleTime / decayParam);

        bodyCoeff[c] = clamp(bodyCoeff[c], 0.0f, 1.0f);
        noiseCoeff[c] = clamp(noiseCoeff[c], 0.0f, 1.0f);

        snapLevel[c] = knobPlusCv(snapKnob, snapCv[c], 0.0f, SNAP_MAX);
        const float sweep = knobPlusCv(sweepKnob, sweepCv[c], 0.0f, SWEEP_MAX);
        sweepDepth[c] = sweep * SWEEP_HZ;
        drive[c] = 1.0f + knobPlusCv(driveKnob, driveCv[c], 0.0f, DRIVE_MAX);

        const float pitchDecaySeconds = knobPlusCv(pitchDecayKnob, pitchDecayCv[c], PITCH_DECAY_MIN, PITCH_DECAY_MAX);// 5 ms to 100 ms (must not be lower than 1 ms)
        pitchDecayCoeff[c] = 1.0f - (1.0f/pitchDecaySeconds * sampleTime); // Very fast pitch drop

        const bool wasMachine = !(morph[c].amount > 0.0f);
        morph[c].set(knobPlusCv(blendKnob, blendCv[c], 0.0f, 1.0f), drumhead::SnareHead::BODY_LEVEL);
        if (morph[c].amount > 0.0f) {
            sweepDepth[c] = drumhead::SnareHead::sweepHz(morph[c], sweepDepth[c], sweep, SWEEP_HZ);
            head[c].setSampleRate(1.0f / sampleTime);
            head[c].setTimes(morph[c], decayParam, decayParam / 10.0f);   // the machine's body: see bodyCoeff
            // The head's own envelope only starts at a hit
            if (wasMachine && (ampEnv[c] > 0.001f || pitchEnv[c] > 0.001f) && !head[c].sounding()) head[c].takeOver(ampEnv[c]);
        }
        else if (head[c].sounding()) head[c].clear();   // or its tail would come back when BLEND does
    }

    /// Every CV of channel c, then voice
    void readCvs(int c) {
        decayCv[c] = finitePolyVoltage(DECAY_CV_INPUT, c);
        snapCv[c] = finitePolyVoltage(SNAP_CV_INPUT, c);
        sweepCv[c] = finitePolyVoltage(SWEEP_CV_INPUT, c);
        pitchDecayCv[c] = finitePolyVoltage(PITCH_DECAY_CV_INPUT, c);
        driveCv[c] = finitePolyVoltage(DRIVE_CV_INPUT, c);
        blendCv[c] = finitePolyVoltage(BLEND_CV_INPUT, c);
        voiceSettings(c);
    }

    float blended(int c, float dt);
    void process(const ProcessArgs &args) override;
};

/// One sample of a voice with BLEND above 0. The first part is the machine as in process(), which is kept apart and
/// as it was, so old patches come out bit for bit the same.
float Snare::blended(int c, float dt) {
    ampEnv[c] *= bodyCoeff[c];
    noiseEnv[c] *= noiseCoeff[c];
    pitchEnv[c] *= pitchDecayCoeff[c];

    if (ampEnv[c] <= 0.001f && pitchEnv[c] <= 0.001f && !head[c].sounding()) {
        ampEnv[c] = 0.0f;
        pitchEnv[c] = 0.0f;
        noiseEnv[c] = 0.0f;
        return 0.0f;
    }

    const float voct = inputs[VOCT_INPUT].getPolyVoltage(c);
    phase[c] += (baseFreq * std::exp2f(voct) + sweepDepth[c] * pitchEnv[c]) * dt;
    if (phase[c] >= 1.0f) phase[c] -= 1.0f;
    const float body = sin(phase[c] * 2.0f * M_PI) + 0.2f * sin(phase[c] * 6.0f * M_PI);

    float rattle = wireFilter[c].process(noise[c].next() * noiseGain + 1e-16f);
    if (!std::isfinite(rattle)) {
        rattle = 0.0f;
        wireFilter[c].reset();
    }
    rattle *= noiseEnv[c] * snapLevel[c] * (1.0f + 0.5f * accent[c]);

    // From here the head: see Autinn-drumhead.hpp
    const float mix = head[c].process(morph[c], body, rattle, snapLevel[c], accent[c]);
    return tanh_fast_low(mix * drive[c] * (1.0f + accent[c])) * 5.0f;
}

void Snare::process(const ProcessArgs &args) {
    if (!outputs[AUDIO_OUTPUT].isConnected()) return;

    int channels = std::max(1, inputs[TRIG_INPUT].getChannels());
    outputs[AUDIO_OUTPUT].setChannels(channels);

    float dt = args.sampleTime;

    if (stepDivider++ >= 32) {
        stepDivider = 0;

        baseFreq = params[FREQ_PARAM].getValue();
        sweepKnob = params[SWEEP_PARAM].getValue();
        snapKnob = params[SNAP_PARAM].getValue();
        driveKnob = params[DRIVE_PARAM].getValue();
        decayKnob = params[DECAY_PARAM].getValue();
        pitchDecayKnob = params[PITCH_DECAY_PARAM].getValue();
        blendKnob = params[BLEND_PARAM].getValue();
        sampleTime = dt;

        // The knobs plus the CVs, per voice. Only the voices in use.
        for (int c = 0; c < channels; c++) {
            readCvs(c);
        }

        // As rate goes up, we boost the noise to maintain constant Power Density
        noiseGain = std::sqrt(args.sampleRate / 44100.0f);
    }

    bool active = false;

    for (int c = 0; c < channels; c++) {
        // Trigger
        if (triggers[c].process(inputs[TRIG_INPUT].getPolyVoltage(c))) {
            ampEnv[c] = 1.0f;
            noiseEnv[c] = 1.0f;
            pitchEnv[c] = 1.0f;
            phase[c] = 0.0f;
            active = true;

            // Configure the Filter
            // Using bandpass to isolate the sizzle.
            float wireFreq = 2500.0f;
            float wireQ = 1.0f;     // Q of 1.0 is broad and natural
            wireFilter[c].setParameters(wireFilter[c].BANDPASS, wireFreq / args.sampleRate, wireQ, 1.0f);
            wireFilter[c].reset(); // Clear old filter energy for a fresh hit

            catchLeft[c] = CATCH_TIME;
            accent[c] = 0.0f;
            // The hit starts with the CVs as they are now
            readCvs(c);
            if (morph[c].amount > 0.0f) head[c].hit(baseFreq * std::exp2f(finitePolyVoltage(VOCT_INPUT, c)));
        }
        if (catchLeft[c] > 0.0f) {
            catchLeft[c] -= dt;
            // Accent: 0 V (or unplugged) a hit as always, 10 V full accent; the max seen in the catch time
            accent[c] = std::max(accent[c], clamp(finitePolyVoltage(ACCENT_INPUT, c) * 0.1f, 0.0f, 1.0f));
        }

        if (morph[c].amount > 0.0f) {
            outputs[AUDIO_OUTPUT].setVoltage(blended(c, dt), c);
            continue;
        }

        // Envelopes
        ampEnv[c] *= bodyCoeff[c];
        noiseEnv[c] *= noiseCoeff[c];
        pitchEnv[c] *= pitchDecayCoeff[c];

        // If all envelopes are effectively zero, go to sleep.
        if (ampEnv[c] <= 0.001f && pitchEnv[c] <= 0.001f) { // TODO:  && noiseEnv[c] <= 0.001f, cannot decide if it sounds better to also let the noise env. ring out.
            // Also prevents denormals
            ampEnv[c] = 0.0f;
            pitchEnv[c] = 0.0f;
            noiseEnv[c] = 0.0f;
            outputs[AUDIO_OUTPUT].setVoltage(0.0f, c);
            continue;
        }

        // Tonal Body (Triangle/Sine mix for body)
        float voct = inputs[VOCT_INPUT].getPolyVoltage(c);
        float pitchMod = sweepDepth[c] * pitchEnv[c];
        float freq = baseFreq * std::exp2f(voct) + pitchMod;

        float deltaPhase = freq * dt;
        phase[c] += deltaPhase;
        if (phase[c] >= 1.0f) phase[c] -= 1.0f;

        float sine = sin(phase[c] * 2.0f * M_PI);
        // Add a bit of harmonics (Triangle-ish)
        float body = sine + 0.2f * sin(phase[c] * 6.0f * M_PI);

        // Snappy Layer (White Noise -> Highpass)
        float white = noise[c].next();
        white *= noiseGain;

        // Process the noise through the filter
        float hpfNoise = wireFilter[c].process(white + 1e-16f);

        if (!std::isfinite(hpfNoise)) {
            hpfNoise = white;
            wireFilter[c].reset();
        }

        // Accent hits harder: more snap, and up to twice the drive into the saturation
        float snare = hpfNoise * noiseEnv[c] * snapLevel[c] * (1.0f + 0.5f * accent[c]);

        // Mix
        float mix = (body * ampEnv[c]) + snare;
        float signal = mix * drive[c] * (1.0f + accent[c]);

        // Saturation
        float x = tanh_fast_low(signal);

        outputs[AUDIO_OUTPUT].setVoltage(x * 5.0f, c);
    }

    if (active) lightDecay = 1.0f;
    float lightLambda = 1.0f - (args.sampleTime / 0.1f);
    lightDecay *= std::max(0.0f, lightLambda);
    lights[ACT_LIGHT].value = lightDecay > 0.35f?1.0f:0.0f;
}

struct SnareWidget : ModuleWidget {
    SnareWidget(Snare *module) {
        using namespace drumPanel;
        setModule(module);
        setPanel(createPanel(asset::plugin(pluginInstance, "res/SnareModule.svg")));

        addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewStarAutinn>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
        addChild(createWidget<ScrewStarAutinn>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        // Top: TUNE and DECAY, the activity light between them
        addParam(createParamCentered<RoundMediumAutinnKnob>(Vec(BIG_KNOB_X[0], BIG_KNOB_Y), module, Snare::FREQ_PARAM));
        auto* decayKnob = createParamCentered<AutinnArcMidKnob>(Vec(BIG_KNOB_X[1], BIG_KNOB_Y), module, Snare::DECAY_PARAM);
        decayKnob->setModulation(Snare::DECAY_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, Snare::DECAY_MIN, Snare::DECAY_MAX);
                });
        addParam(decayKnob);
        addChild(createLightCentered<SmallLight<GreenLight>>(Vec(LIGHT_X, BIG_KNOB_Y), module, Snare::ACT_LIGHT));

        // Row 1: SWEEP, SNAPPY, P.DECAY, DRIVE (each with a CV, so each shows it)
        auto* sweepKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[0], ROW_Y[0]), module, Snare::SWEEP_PARAM);
        sweepKnob->setModulation(Snare::SWEEP_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, Snare::SWEEP_MAX);
                });
        addParam(sweepKnob);
        auto* snapKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[1], ROW_Y[0]), module, Snare::SNAP_PARAM);
        snapKnob->setModulation(Snare::SNAP_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, Snare::SNAP_MAX);
                });
        addParam(snapKnob);
        auto* pitchDecayKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[2], ROW_Y[0]), module, Snare::PITCH_DECAY_PARAM);
        pitchDecayKnob->setModulation(Snare::PITCH_DECAY_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, Snare::PITCH_DECAY_MIN, Snare::PITCH_DECAY_MAX);
                });
        addParam(pitchDecayKnob);
        auto* driveKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[3], ROW_Y[0]), module, Snare::DRIVE_PARAM);
        driveKnob->setModulation(Snare::DRIVE_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, Snare::DRIVE_MAX);
                });
        addParam(driveKnob);

        // Row 2: TRIG, ACCENT, BLEND
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[1]), module, Snare::TRIG_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[1]), module, Snare::ACCENT_INPUT));
        auto* blendKnob = createParamCentered<AutinnArcSmallKnob>(Vec(COLUMN_X[3], ROW_Y[1]), module, Snare::BLEND_PARAM);
        blendKnob->setModulation(Snare::BLEND_CV_INPUT, [](float cv, float val, float att) {
                    return knobPlusCv(val, cv, 0.0f, 1.0f);
                });
        addParam(blendKnob);

        // Row 3: CVs for SWEEP, SNAPPY, P.DECAY and BLEND, under their knobs
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[2]), module, Snare::SWEEP_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[2]), module, Snare::SNAP_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[2], ROW_Y[2]), module, Snare::PITCH_DECAY_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[3], ROW_Y[2]), module, Snare::BLEND_CV_INPUT));

        // Row 4: V/OCT, DECAY CV, and DRIVE CV under its knob
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[0], ROW_Y[3]), module, Snare::VOCT_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[1], ROW_Y[3]), module, Snare::DECAY_CV_INPUT));
        addInput(createInputCentered<InPortAutinn>(Vec(COLUMN_X[3], ROW_Y[3]), module, Snare::DRIVE_CV_INPUT));

        addOutput(createOutputCentered<OutPortAutinn>(Vec(COLUMN_X[3], OUT_Y), module, Snare::AUDIO_OUTPUT));
    }
};

Model *modelSnare = createModel<Snare, SnareWidget>("Lurer");