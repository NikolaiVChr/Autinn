![Autinn Scope](images/scope-1.png)

**Scope** is a high-performance, 4-channel polyphonic oscilloscope (40 HP) designed for precise visualization of both audio and control voltages in VCV Rack. It features smart triggering, statistical analysis, and a rendering engine that preserves waveform outline even when zoomed out.


**Overview**
* Auto time/div option.
* Option for external trigger signal.
* CV output of triggers.
* X-Y Lissajous mode.
* Three text stats modes.
* Holdoff function.
* 3 trigger modes.
* Freeze function.
* Trigger on rising or falling edges.
* 8 x 20 divisions (8 vertical is industry standard for audio scopes), or 12 x 30 divisions.
* When drawing signal with higher frequency than time/div setting, it displays waveforms so that the outline of the signal waveforms is preserved despite the lack of pixel resolution. (if CV input is not toggled)
* AC or DC coupled inputs.

## Channel Controls (Vertical)

Each of the four channels (A, B, C, D) features independent controls:

* **Input:** Inputs for Audio or CV. In context menu you can choose AC or DC coupling.
* **Pos:** Vertical offset to position the waveform on the screen.
* **Scale:** Sets the vertical sensitivity (Volts per Division).  
Range: **5 mV/Div** to **20 V/Div**.
* **OFF:** Disables the channel processing and hides it from the display.
* **CV:** Toggles between rendering optimized for audio or CV. When you plug in a cable, it is picked from what the cable comes from: the light blinks green when it picked, or red when it could not tell and kept the setting. This can be turned off in the context menu.

## Timebase (Horizontal)

* **Time:** Sets the horizontal time resolution.  
Range: **10 µs/Div** to **1.0 s/Div**.
* The display features 20 horizontal divisions (30 with the 12 x 30 grid), offering a wide view of the signal history.
* **Slowest time/div:** Scope keeps a limited amount of signal in memory, so the slowest time/div depends on the grid and the sample rate. Turning the knob further does nothing more. The knob's tooltip shows the time/div actually used, and the grid options in the context menu show the slowest for the current sample rate.

| Sample rate | 8 x 20 grid | 12 x 30 grid |
|---|---|---|
| 44.1 / 48 kHz | 1 s/div (the knob's slowest) | 0.79 / 0.73 s/div |
| 96 kHz | 0.54 s/div | 0.36 s/div |
| 192 kHz | 0.27 s/div | 0.18 s/div |
| 384 kHz | 0.14 s/div | 0.09 s/div |
| MetaModule at 48 kHz | 0.27 s/div | 0.18 s/div |

  Close to the slowest setting, the old trace just right of where new data is being drawn can have a gap, because that part of the memory is being reused.

* **Auto Time:** Automatically detects the frequency of the trigger source and adjusts the time to display a stable waveform.  
*Note:* The number of cycles shown in auto-time mode can be configured in the right-click menu (default is 3).


## Triggering

Precise triggering ensures stable viewing of periodic signals.

* **Source:** Selects which signal drives the trigger (Channels A, B, C, D, or EXT).
* **Ext In:** Dedicated input for an external trigger source (selectable via the Source button).
* **Level:** Sets the voltage threshold the signal must cross to activate the trigger.  
A dashed line will appear in the display as a guide. It will be color-coded to the channel and wont show for Ext. trigger.
* **Edge:** Toggles between triggering on the rising or falling edge of the signal.
* **Holdoff:** Adds a delay after a trigger event (after filling the display) before the scope listens for the next trigger.  
Essential for viewing complex waveforms (like AM synthesis or complex sequences) to prevent double-triggering.  
Range: **100 µs** to **10 s**. Turning holdoff fully counter-clockwise turns it off.
* The edge detection is hysteresis controlled with small positive offset (that can be reduced by using channel scale to zoom in). The offset is positive in the direction of detection. So setting trigger to 1.2V for rising edges, waits for signal to pass 1.2V and then for example 1.3V. For falling edges it wait for passing first 1.2V then 1.1V. The width of the trigger line in the display indicates the hysteresis width.

* Note that the trigger point itself is positioned left, at the start of the display.
* A source input without a cable never triggers: in AUTO the display rolls, and in NORM and SINGLE it waits for a cable.

### Trigger Modes

* **AUTO:** Updates the display continuously. If a trigger is found, it syncs to it. If no trigger is found within a short timeout, it rolls the display so you can still see the signal.
* **NORM:** Updates the display **only** when a valid trigger event occurs. The screen remains blank if a trigger is not found.
* **SINGLE:** Waits for a single valid trigger event, updates the screen once, and then automatically engages FREEZE.
* **X-Y:** Lissajous mode.  
Maps **Channel A -> X<sub>1</sub>** and **Channel B -> Y<sub>1</sub>**.  
Maps **Channel C -> X<sub>2</sub>** and **Channel D -> Y<sub>2</sub>**.  
Good for viewing stereo phase, complex harmonic motion, or vector synthesis.

![Autinn Scope X-Y](images/scope-xy-2.png)

### Trigger Output

* **Trig Out:** Outputs a 10V pulse whenever the scope triggers. This allows Scope to act as a clock source or frequency divider based on the incoming signal.  
It will output triggers even during holdoff or freeze.

## Display & Statistics

* **FREEZE:** Pauses the display for signal inspection. If time/div is high, you will see it fill up the screen before freezing.
* **STATS:** Overlays real-time measurements on the screen. Press the button to cycle modes:  
**OFF:** Clean display.  
**Trigger Source:** Shows stats only for the channel currently driving the trigger.  
**ALL:** Shows stats for all active channels.

* *Measurements include:* Min/Max voltage, Peak-to-Peak (PP), Average, RMS, and Frequency (Hz). Plus the current trigger state.

* **Rendering:** The rendering engine uses signal detection to help fast transients and high-frequency content get visually preserved (as a filled block) when zoomed out, preventing disappearing peaks. That can however make CV signals look jagged, so with the CV buttons you can select input type.

## Polyphony Menu

![Autinn Scope Menu](images/scope-menu.png)

Clicking in display will open the polyphony menu. Clicking in the menu header (but not on DC/AC) will close the menu.

* Clicking on DC or AC will toggle DC or AC coupled for a specific channel.
* Trig shows which polyphony voice is used as trigger when the specific channel is trigger source. Click on left or right arrow to change.  
The trig voice is also used as X in X-Y mode when channel is selected as X.
* In the 4x4 grid, you can select which poly voices to show.  
If the channel is used as Y in X-Y mode, then all enabled voices will be used as Y except the trig voice.
* At the bottom, it can be selected which channels to use as X and Y for X-Y mode.

## Context Menu

Right-click the module to access additional settings:

* **Show grid / baselines / centerline / scanline:** Toggle visual helpers.
* **Grid:** **8 x 20 divisions** (default) or **12 x 30 divisions**. Each shows the slowest time/div it allows at the current sample rate.  
The 12 divisions vertically make it easy to fit a 10 Vpp signal at 1 V/div, or a 20 Vpp signal at 2 V/div, with room to spare. The cells stay square on both grids, so X-Y plots stay round. The Pos knobs work in divisions of the grid in use.
* **Auto-time periods:** Select how many waveform cycles to display when **Auto Time** is active (1, 3, 10, 25, or 50 cycles).
* **AC Coupling (Block DC):** Enabling this for a channel will remove its DC offset.  
Note that this filter will distort low freq. slightly. It does that on real oscilloscopes too.
* **Polyphony:** Per channel, which poly voices to show and which voice to trigger on. The same as in the polyphony menu.
* **X-Y Plot Routing:** Which channels are X and Y for the two X-Y plots.

## Lights

* **Trigger light** for when trigger is found. (note that triggers during holdoff or freeze wont show)
* **Auto-time light** accompanied by LED time knob that shows it current internal setting.
* **Freeze light.** Yellow for pending freeze. Red for frozen.
* **Mode** and **Edge detecting** lights.
* **Source light**
    * Color coded for which channel is selected as source.
    * Off means Ext. triggering is selected as source.
    * Dim and steady when the source input has no cable.
    * Steady when filling the screen after found trigger.
    * Rapid blinking for scanning for trigger.
    * Slow fading in and out for holdoff.
    * Hover over it to read what the trigger is doing.


![Autinn Scope Lissajous](images/scope-xy.png)