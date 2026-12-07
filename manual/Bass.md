## Bass

A bass synth emulating a classic hardware synth.

Send the audio tone into OSC input. Send the note gate/trigger into GATE input, and click the white button to select gate or trigger. Send accent gate into ACCENT input, it should be either on or off. Changing accent gate in middle of a note wont affect anything, except during the very short attack at the start of the note (see Late accent below).

Use accent knob to adjust how much accented notes are emphasized (higher volume and higher pitch if in fast succession). Both the picth and volume envelope is shaped different for accented notes.

Use env mod knob to adjust the range of the envelope that controls the filter sweep. The way this knob works was redone, in old patches to use the new method use context menu and select ENVMOD v2.

Attack are fixed and extremely short for non accent notes, both for the vca and filter sweep.

Use cutoff and resonance to adjust the filter. Resonance turned more clockwise will also increase attack time on filter sweep envelope for accented notes and slightly on volume envelope.

The decay of the volume envelope is fixed.

Use decay knob to adjust the amount of filter sweep envelope decay. Filter sweep decay for accented notes are very short and cannot be adjusted with the decay knob.

If accented notes are sent in very quick succession the filter will open more up on each note to a certain degree.

I opted for no built in oscillator as people probably have their favorites. So its recommended to experiment with waveforms, slide, accent and frequencies. I mostly used Autinn Axe as it is actually modeled to work with Bass. The red light next to OSC input will indicate oscillator volume is so high its stressing the filter and might be soft clipped too much. Also beware that OSC input of more than +-7.5V might result in hard clipping on accented notes. I recommend 5-6.5 V PP oscillator input, as accented note in succession can drive the output voltage up.

If the GATE input is set to gate the note output will end when the GATE is off. Is it set to trigger, the note will play out until next note. Do not mistake this for sustain, there is no sustain.

![Bass module top rows of lights](images/bass-lights.png)

### Context menu

Some settings have versions. A patch saved before a setting existed loads as v1, so it keeps the sound it was made with. New modules, and modules reset with Initialize, use v2. You can switch an old patch to v2 at any time.

* **Oversample x2 / x4:** How much the filter is oversampled. x2 is the default. x4 has less aliasing at high cutoffs, but uses more CPU.
* **ENVMOD:**
  * v1: The env mod knob sets the sweep range in Hz. Same sweep in Hz at every cutoff, so it is relatively wider at low cutoffs.
  * v2: The env mod knob sets the sweep range in octaves, so the sweep sounds alike at every cutoff.
* **Late accent:** In VCV Rack every cable delays the signal by one sample, so an accent that passes through one more module than the gate (a random or probability gate for example) arrives after the note has started.
  * v1: An accent 1 sample late still counts, and gives the strongest sweep, as if several accents came in a row. Later than that, no accent.
  * v2: An accent that arrives during the attack (the first few milliseconds of the note) counts, and sounds the same as if it had arrived on time.
* **Cutoff tuning:**
  * v1: Low cutoff settings sound brighter with x4 oversampling and at higher engine sample rates, more so the lower the cutoff.
  * v2: The filter sounds the same at every sample rate and oversampling setting. Compared to v1 at 48 kHz, low cutoff settings sound a bit darker. Turn the cutoff up a little to get closer to the old sound.
