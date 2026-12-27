A tool for plugin developers. Scans a VCO or effect module, and then outputs signal to alias/noise ratio.

The plugin is designed so you can scan a module, make changes to it, for example add oversampling, then run the scan again and compare to see the effect quantified.

**Scanning a VCO**
1. Set the Rack sample-rate to either 44.1KHz or 48KHz.
2. Select VCO mode
3. Connect SEND to 1v/oct
4. Connect VCO out to RETURN
5. Set the settle time as desired. For VCO with very low cutoff dc-blockers you might want to increase the settle time a bit. But know that time to scan increases significantly by doing that.
6. Press START and then wait.

**Scanning an effect module**
1. Set the Rack sample-rate to either 44.1KHz or 48KHz.
2. Select FX mode
3. Connect SEND to effect in
4. Connect effect out to RETURN
5. Set the settle time as desired. For delay based effects, increase settle time to allow the signal to settle. But know that time to scan increases significantly by doing that.
6. Press START and then wait.

**Requirement for VCO mode**
* The VCO should be tuned to C4 (261.6256 Hz).
* The VCO fundamental should not differ more than 10% in frequency from the supplied 1v/oct CV from Aliasmeter.
* To get cleanest results, dial down drift and similar effects that can change the waveform across periods.
* Sub-oscillators & dividers wont give much meaningful data.
* Do not test module while they are being modulated by anything else than the 1v/oct.

**Requirements for FX mode**
* Pitch shifters, vibrato, flangers, reverbs and such wont output meaningful data. So don't test those.
* Filter resonance will mess with the result, best to leave it off.
* For compressors, set the release time lower than Aliasmeter settle time.

**How it works**
* Sweeps from 50 to 20k Hz with either 1v/oct or a +-5V sine depending on mode.
* For each step of the sweep, it does a FFT and compares fundamental and its harmonics total sum against noise and aliasing total sum.
* The result is displayed in a 0 dB (top) to -144 dB (bottom) graph, lower numbers are better.
* Also 100, 1k and 10k Hz are displayed (the worst result of frequency and its neighbor steps, so that aliasing cannot hide on top of a harmonic)  
  Note: Each step is put on an FFT bin chosen so its aliasing does not land on top of its harmonics, where it would count as part of the waveform. In VCO mode that only works when the VCO is exactly on pitch, see Interpreting.
* A gap in the graph, or n/a, means a step could not be measured.
* The module waits for a zero-crossing before stepping to the next frequency to prevent audio clicks from corrupting the FFT buffer. So the scan progresses slower in the low frequencies and speeds up in the high.
* Unplugging a cable or changing sample-rate will stop the scan and clear results.

**Interpreting**
* A scan that is a high flat line in FX mode can be a module making its own tone, for example a filter that self-oscillates. That tone counts as noise. To measure cleanly in that case, tune resonance down before measuring.
* If a VCO scan ends in a horizontal line, most likely it does not support frequencies higher that the start of the line.
* If a VCO scan have huge constant positive ratios, then the Aliasmeter could not locate its fundamental, it maybe drifted or the VCO is tuned to C3.
* Gaps in a VCO scan, mostly in the low end: the VCO is not exactly on pitch, so on those steps its aliasing lands on top of its harmonics and cannot be told apart from them. Only a VCO exactly on pitch has none, typically a VCO with its tune knobs at default.
* Gaps in any scan can also mean nothing came back from the module.

**Examples**

![Autinn Aliasmeter](images/alias-fil-drive6.25.png) ![Autinn Aliasmeter](images/alias-excavi-sawtooth-master-age0.png)

And lastly, here is output from a sawtooth VCO that has no alias protection, just so you know how it looks when the aliasing is severe at 44.1khz:

![Autinn Aliasmeter](images/alias-naive-sawtooth.png)