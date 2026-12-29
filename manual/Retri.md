A low-pass filter emulating a 4-pole transistor ladder.

It attenuate 24dB/octave.

It tries to recreate the classic warm sound of the original analog transistor-ladder filter.

This manual page is shared with ![Fauna](Fauna.md). Below is listed the differences between them.

**Fauna vs. Flora**
* ![Fauna](Fauna.md) uses ZDF. Flora with Cutoff tuning v2 is as accurate, with v1 (older patches) its cutoff might diverge a small bit from the knob setting.
* ![Fauna](Fauna.md) use x2 oversampling, Flora use x1 to x8 depending on Rack sample-rate. At low/mid sample-rates, Flora uses more CPU.
* Flora; the resonance peak remains strong and screaming even when the drive is pushed hard.
* ![Fauna](Fauna.md); applying heavy drive will squash the resonance peak, preventing clean self-oscillation while distorted.
* Flora cutoff max is 18K Hz, while ![Fauna](Fauna.md) is 20K Hz.

**CUTOFF**

With the cutoff attenuator turned fully clockwise the cutoff CV input will modulate with 1V/octave.

**DRIVE**

The drive control the input gain. Lower gain will make the filter give a more linear response, it can also increase the ratio of resonant peak versus passband gain. At higher gains the non-linear response of the filter can start to distort the passband also, which can lead to some compelling sounds.

**RESONANCE**

When input is unplugged, go silent or drive is turned fully counter-clockwise at very high resonance setting it can self-oscillate.

The self resonance is a sine wave, not programmed that way, but just appears as a consequence of how the way the filter replicates the analog circuit.

**STEREO AND POLYPHONY**

Left and right are filtered independently. Both are polyphonic.

**CONTEXT MENU**

* Auto level: see below.
* Polyphony: Whether the number of voices follows the audio inputs only, or also the CV inputs.
* Cutoff tuning: v1 for older patches, v2 accurate.

**AUTO-LEVEL**

Auto-level will apply gain to output in inverse proportion to the drive. So if you have input gain around +/- 5V for example, and then turn up drive alot, then you wont end up with some ridiculous output voltage like +/- 20V.