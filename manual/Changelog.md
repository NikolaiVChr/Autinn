## Changelog
2.6.44
* Stomp and Punch: Wider panels (12 HP) with more CV inputs.
* Stomp and Punch: Two modules hit at the same time no longer make identical noise.
* Stomp and Punch: Blend control for more acoustic sound.
* Clash: New 12 HP crash-cymbal module.
* Edgy: New 12 HP rim-shot module.
* Cruise: New 12 HP ride-cymbal module.
* Shut and Unshut: New 12 HP hi-hat modules, closed and open.
* Fluencerator: Fixed that reset input was partly covering the logo and had no label.

2.6.43
* Hotfix for typos in manual markdown links. 

2.6.42
* Fluencerator: Added 5 new scales. On Mode CV they sit above +5 V, so old patches keep their scales.
* Fluencerator: Added reset input, will move the phrase back to first note.
* Fluencerator: CVs are read the moment a phrase is generated, so a sequencer can change Tonic or Mode on the same clock as Generate.
* Sjip: Is now polyphonic.
* Stomp and Punch: Added accent, decay and sweep/snappy CV inputs.
* Aliasmeter: Much more accurate. VCOs slightly off pitch no longer show a false straight line, and aliasing can no longer hide under the harmonics.
* Aliasmeter: Steps that can't be measured are shown as gaps (n/a), not as a perfect score.
* Excavi: Less aliasing in edge cases. 

2.6.41
* Nissen: New visual panel. It spawns a stick-person that will wander around the rack among the modules, and do various activities like dancing etc. Will also interact with stick-persons from other modules. A beat can be supplied to the panel to help it follow the rhythm.
* Rad: Background radiation can be turned off in the context menu.
* Rad: Equipment variations in the context menu.
* Rad: The click no longer gets thinner at sample rates above 48 kHz.
* Vibrato: With a new knob, width can now go down to 0.05 ms.
* Brighter treble and less aliasing in several modules that oversample. A bit more latency is the main cost.

2.6.40
* Fluencerator: Context menu option Generator v2: melodies move mostly as sung melodies. Old patches keep v1.
* Fluencerator: Context menu option rhythm: Floaty (default) or Structured, where phrases follow beats and bars.
* Fluencerator: Fixed that the smallest limit on upward steps far above the tonic was never used.
* Fluencerator: Fix that the new phrase and start of phrase output pulses could be timed wrongly.
* Scope: More stable auto-time.
* Scope: Stop allocate buffers on audio thread.
* Scope: Added option to choose trigger position on display.
* Scope: Plugging a cable into a channel input now picks CV or audio from what the cable comes from (context menu option, default to off for old patches).
* Scope: Some small misc. improvements.
* Lissajous: Fix that it used api calls that do not exist in metamodule.

2.6.38
* Make github's automated release builds include changelog automatically. 

2.6.37
* Fix mm json.

2.6.36
* Added manual to VCV library.

2.6.35
* Flora and Fauna: Polyphonic, using SIMD processing. Thanks to Vospi for the implementation. Context menu option for whether the number of voices comes from the audio inputs only, or also from the CV inputs.
* Flora: More accurate cutoff tuning at low frequencies. Old patches keep the older tuning, it can be changed in context menu.
* Fixed that Flora, Fauna and Mixer6 shared a context menu item (auto level), so changing it in one module could change it in another.
* Scope: Context menu option for a 12 x 30 grid. 8 x 20 is still default.
* Scope: The slowest time/div is now limited so a whole screen always fits in memory. The limit depends on the grid and the sample rate, and is shown in the time/div tooltip and the grid menu options.
* Scope: Uses less memory on MetaModule, so the slowest time/div is lower there.
* Scope: Fixed that a trigger source without a cable could trigger. Its source light is now dim instead of blinking.
* Scope: Fixed display quirks at slow time/div: display clearing all at once, old data shaking or vanishing in chunks, drawing in two places after turning time/div up, and old data shimmering just right of the scanline. When AUTO finds a trigger after rolling, the rolled signal now stays to the right of the scanline instead of going blank.
* Bass: Context menu option Late accent v2, an accent that arrives during the attack of the note now sounds the same as one on time. Old patches keep v1.
* Bass: Context menu option Cutoff tuning v2, the filter sounds the same at every sample rate and oversampling setting. Low cutoffs sound a bit darker than in v1, so turn up cutoff slightly if needed. Old patches keep v1.
* Bass: ENVMOD option in context menu is now chosen as v1 or v2, like the other versioned options. Patches are unaffected.
* Bass: Initialize now resets oversampling to x2. Fixed that changing oversampling could glitch the sound.

2.6.34
* Scope: Context menu option to toggle scanline.
* Scope: Fixed that in the polyphony menu the trig poly-voice selector was always gray.
* 4ms Meta-Module build. (untested)

2.6.33
* Scope: Fixed that in the polyphony menu the trig poly-voice selector was always gray.

2.6.32
* New modules: Lissajous, Myria and Au.
* Fixed that HP filter used in scope for ac-coupling and in other modules, were using float instead of double for very tiny subtractions.
* Scope: Display is now blank in norm/single mode until trigger found. Fixed some display quirks at high time/div setting.

2.6.31
* Aliasmeter: Measure alias/noise to signal ratio.
* Excavi: Added shape CV inputs and allowed them to drive the shape negative. Added PWM square shape. Support for soft sync.
* Scope: Much more reliable freq readout. Polyphony support. Menu in display when clicking on it. Buttons with more than 2 states, now work like switches. In order to not use too much RAM for polyphony, each channel now uses x4 less memory, this can affect when using high time/div setting that it might not have enough memory to fill the display, especially at higher sample-rates.
* Coil: Added spacing between the coils, so it works more like a spring and less like delay. Context menu item for legacy behavior.
* Fauna: Like Flora but with more modern math to get cleaner sound.
* Flora: Dynamic oversampling.
* Square and Saw: Deprecated.

2.6.30
* Dynamic oversampling on Oxcart, Axe and Excavi.
* Fixed anti-alias bug in Excavi and Axe.
* Add roof LP to Excavi, Axe to further reduce their aliasing.
* Fix compile error on some systems.
* Fix gain and cross-mod CVs was multiplying instead of summing in Excavi.

2.6.29
* Excavi: New oscillator module.
* Better HP filters.
* Oxcart: Oversample on top of minBLEP.
* Scope: Thickness of trigger line now indicates hysteresis for trigger.

2.6.28
* Scope: Fixed AC-coupled dc-blockers had too high cutoff, since this is digital there is no reason for not using lower cutoff to distort low frequencies less. Fixed that trigger in AC-coupled mode would still trigger on DC-coupled signal when it was set to AC-coupled.
* Fil: Preserve phase of deep bass better.

2.6.26
* Scope: Refined signal drawing to make it look less coarse. When triggering on a vertical edge, the edge is now visible in the 1st pixel on the left.

2.6.25
* Scope: Stop flicking of waveforms due to dynamic sample decimation responding to auto-time micro adjustments.

2.6.24
* Scope: AUTO mode when no trigger is found (rolling) will now show the signal live instead of filling the display like a slideshow.

2.6.23
* Scope: Fixed bug in falling edge detection. Ticks on main knobs. AC coupling is now per channel. Added buttons to switch between audio or CV optimized rendering.
* Fluencerator: Generate CV is now polyphonic. Added context menu option to start the new phrase immediately after generation.

2.6.22
* Scope: AC coupling option.

2.6.21
* Scope, a new oscillator module.
* Added context menu option to turn the limiter into a maximizer.

2.6.18
* Rad, a new Geiger-counter module.
* Coil, a new spring reverb module.
* Stomp and Punch, new drum modules.
* Axe, a saw/square oscillator modeled to emulate old analog hardware. As it consume more CPU than Saw and Square I will, for now, keep those although Axe sounds better.
* Vxy: Awoken from the dead. This module is again available in an improved version.
* Fluencerator: Added chromatic scale. Added 2 context menu options; Keep gate open when following note is gliding and force all notes before a glide to have a duration of 1 clock cycle. Fixed mixolydian scale.
* Polyphonic support added: Deadband, DC, Conv, Imp, Mixer6 (inputs only), Vibrato, Nap, Fluencerator, Square, Saw, Oxcart, Jette, Digi, Vxy and Fil.
* Bass: ENVMOD knob now works relative, added context menu option for old behavior. If accent input arrive slightly late, it now restart the note as accented, but must still arrive during attack phase or the note wont be accented.
* Mixer6: Added context menu for reducing main out gain depending on number of active lines. Better EQ filtering.
* Imp: Better EQ.
* Fil: New simpler algorithm.
* Nap: Algorithm improvement.
* DC: Much more simple and sturdy.
* Vibrato: Smooth width knob input.
* Rebel: Fixed trigger was broken.
* Deadband: Width of zero now mean bypass.
* Zod: Fix static noise from noise-gate. Noise-gate is now highest priority in static curve.
* Zod and Non: 15 ms lookahead. Decoupled lookahead buffer from RMS average time. Added 4x Oversampling. Replaced non-linear output saturation with hard clamp. Fixed limiter overshoot, can now instant attack. Stereo input is no longer summed, its individually rectified and then max magnitude is used.
* LED knobs on most knobs that can be modified with CV.
* Lots of CPU usage optimizations in most modules.
* Many minor improvements and fixes in all modules.

2.1.0
* Tooltips on more ports.
* Bass: Gate/Trigger button now works also when nothing is connected to output port.
* Imp: Simple EQ.
* Mixer6: A 6-channel mixer with no CV.
* Zod: VuMeters now take less CPU time.
* Zod: Made threshold knobs move when CV is connected.
* Non: Limiter
* DC: Lower the sampling time for processing the AC.
* Slightly prettier screws
* Fil: Overdrive module.
* Nap: Distortion module.
* Made knobs a bit darker.
* Fluencerator: Random melody sequencer that use some rules from classical music theory to make it sound pleasant to the ear.
* Rebel: A note to chord expander. A rebellion against diatonic chords.

2.0.0
* Plugin released as open-source.
* Plugin made compatible with Rack 2.0.0
* Select ports have had tooltips added.
* Some modules now support bypass option.
* Lights have had added tooltips.
* Bass module now has context menu option to enable x4 oversampling.
* Bass module filter sweep envelope now goes 31% of ENVMOD below the cutoff setting if allowed to decay long enough.
* Bass module filter cutoff envelope now stacks even higher when fast accented notes in succession is played.
* Bass module has had reworked amplifier envelope for accented notes.
* Deprecated the Vxy module.

1.0.0
* Plugin made compatible with Rack 1.1.1
* Amp module now support polyphonic cables.
* Added custom units and scaling to context menu on many knobs.

0.6.12
* Aura: Removed from plugin.
* Flora: Removed passband gain compensation.
* Flora: Added option to select x4 oversample in context menu. (as x2 can at high resonance with high cutoff produce some alias)
* Flora: Adjusted the resonance power to be more equal across cutoff frequencies.
* Flora: Increased amount of drive the drive knob can turn to.
* Flora: Added auto-level option in context menu. Can compensate out gain for low or high drive settings.
* Bass: Resonance knob can now be turned up to more power.
* Some internal changes to some module algorithms.
* Modules graphics text is now capitalized.

0.6.11
* Zod: Added sidechain inputs.
* Zod: Added VU meters.
* Small graphical changes to knobs and ports.

0.6.10
* Mera: Added CV input
* Zod: Added dynamic range manipulator module.

0.6.9
* Rack minimum version 0.6.2b now required for several modules.
* Increased knob and CV octave ranges on the oscillators. (shouldn't affect old patches)
* Bass: Many changes to volume and filter envelopes of accented notes. (will affect sound of patches that uses accent, but hopefully to the better)
* Rails: Removed from plugin. (Can easily be replaced by any delay module)
* Switched all upsampling and decimation to Rack DSP API.
* Better anti-aliasing on some of the modules.

0.6.8
* Flora: Higher pole decimation filters.
* Flora: Passband gain compensation amount selectable via context menu.
* Flora: Better protection against non finite numbers.

0.6.7
* Flora: Protection against edge case of non-finite output.

0.6.6
* Flora: Fixed that the anti-aliasing was broken.

0.6.5
* Bass: Moved the gate/trig button.
* Vibrato: Added CV inputs for flanger and frequency.
* Flora: Made cutoff CV be 1V/Oct.
* Flora: Made cutoff knob be logarithmic.
* Flora: Replaced linearity with drive knob and CV.
* Bass: Made a filter adjustment.

0.6.4b
* Made a darker color scheme for the modules.

0.6.4
* Added Conv module.
* Added Digi module.
* Added Deadband module.

0.6.3
* Added 2 missing screws in Vibrato module.
* In Bass module accented notes filter sweep now has faster attack to make fast notes sound better. Slow notes will sound slightly less wauwy, but the tradeoff had to be made.
* Increased max value for resonance knob in Bass module.
* Many filter sweep envelope and volume envelope changes in Bass module.
* Added button to Bass that can switch input from gate to trigger.
* Added red light on Bass that will indicate oscillator gain is stressing the filter and might be soft clipped too much.
* Added Vxy module.

0.6.2
* Saw and Square module now morph between wave forms at lower frequencies than before.
* Made Flora and Bass passband gain not decrease too much when turning up resonance.
* Made some minor adjustments to accented envelopes in Bass module.
* Decreased MOD ENV range from 0-7500 to 0-4500 in Bass module.
* Increased VCA envelope decay in Bass module.
* Added Vibrato module.
* Added Mera module.
* Fixed missing screws on all panels.

0.6.1
* Made the Rails delay lower.

0.6.0
* Ported Autinn modules to Rack v0.6. (consider this a beta build for now)

0.5.21
* Autodafe compiled a mac binary, thank you!
* Fixed in Bass that accented notes were not attack softened when resonance was high.
* Increased the softening of accented notes at high resonance in Bass.
* Slightly increased range of cutoff knob in Bass.
* Changed the Bass filter to be pure 24dB.
* Added CV inputs to Bass module. So the module is a bit wider now.
* Removed description from Rack plugin module list. And sorted the list.
* Renamed Retri to Flora.
* Added Saw and Square oscillator modules.
* Removed sustain from Bass.
* Made Bass VCA envelope have linear attack, as its a declicker only anyway.
* Removed saturation at output, too expensive.
* Some more envelope changes to Bass.
* Removed clicky retrigger in Bass vca envelope.
* Made increased env mod decrease amount of extra pitch on accented notes in Bass.
* Declicked vca from filter envelope also.

0.5.1.20
* Added a bass synth

0.5.1.19
* Jette shape now works with randomize context menu.
* Flopper aliasing is now damped at lower sampling rates. I need to use better algorithm for anti-aliasing it, but won't be this release.
* Retri cutoff upper range limited, it did not behave well at the max positions anyway.
* Default position of linearity knob in Retri increased a bit to better match standard +-5V PP input.
* Upsampling in Retri is now better algorithm.
* Added DC, an AC to DC module.
* Removed high frequency DC offset (for real this time) from Oxcart by improving anti-aliasing. This also fixed amplitude changing with pitch.
* Made all oscillator lights blink speed dependent on frequency.
* Decreased the voltage of Oxcart to better conform with VCV standards.

0.5.1.18
* Updated graphics some more.
* Renamed Retri drive to linearity, is more accurate.

0.5.1.17
* Removed temperature knob and light from Retri. And rearranged knobs. Due to the way Rack indexes ports/knobs, this will probably mess up any patches with Retri, and it will have to be tuned/replugged again.
* Removed DC offset from Oxcart, except for a very tiny part.
* Made Jette anti-aliasing a little faster.
* Added Sjip oscillator. A little softer on the ears than a sine wave, IMO.
* Made initialize work on shape in Jette.
* Updated graphics a little.

0.5.1.16
* Removed the knob from Rails.
* Set default freq on Oxcart to be C instead of A. If this change will mess up your patch and it really matters to you, please complain in issues and I might change it back.
* Added Jette Oscillator module.
* Added Aura, another mono to stereo module.
* Added some color to the knobs.

0.5.1.15
* Optimized some code.

0.5.1.14
* Compiled binaries for Linux also.
* Small graphical change.

0.5.1.12
* Added knob to Rails.

0.5.1.11
* Added Rails mono to stereo module.

0.5.1.10
* The Retri cutoff frequency is now constantly auto-tuned to match desired cutoff as a function of sampling rate.
* The Retri resonance power is now autotuned to be approx constant (for resonance setting of less than 2/3) until higher frequencies.
* Retri can now self-oscillate at very high resonance setting.
* CPU consumption of Retri is now significant higher. Good sound costs..

0.5.1.9
* Changed graphics to make color less look like wires.
* Added Amp module.

0.5.1.8
* Realigned all graphics and added some color to the backgrounds.

0.5.1.7
* Fixed a bug in the Retri output algorithm.
* Added drive knob to Retri.
* Increased temperature range on Retri.

0.5.1.6
* Added Flopper.

0.5.1.5
* Added Dirt.

0.5.1.4
* Removed voltage knobs from Retri to avoid output being too attenuated.
* Reduced max resonance in Retri to 75% of what it was before.

0.5.1.3
* Anti-aliased the oscillator.

0.5.1.2
* Added a Oxcart oscillator.

0.5.1.1 
* Fixed filter saturation light.
* Introduced half step delay, to help on phase shifting.
* Added fine control knob of voltage.

0.5.1.0
* Made Retri filter.