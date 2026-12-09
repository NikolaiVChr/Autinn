A polyphonic complex oscillator featuring morphing waveforms, Through-Zero FM, screaming hard sync, and vintage analog degradation and drift.

**Overview**
* Dual oscillator with master (A) and slave (B).
* Four basic morphable waveforms per oscillator.
* Age control over electronics degradation and resulting drift and waveform changes.  
* The drift is generated individually for master and slave and uses prime numbers to avoid repeating patterns the brain can pick up on.
* Analog waveforms with tube-like saturation.
* Cross modulation with through-zero FM (the slave's phase can go backwards when FM modulated by masters amplitude)
* Can toggle screaming hard sync, soft sync and not synced. (between master and slave)
* External hard sync master input.
* Triple anti-aliased; polyBLAMP, polyBLEP and oversample.
* Solo outputs, plus ring modulation and sum.

**Controls**
* The age setting is for how old the electronics are simulated to be. It affects both drift and waveform shape.
* Cross modulation is FM modulation of slave oscillator from master oscillator amplitude.  
Note that negative frequency from modulation is possible and will result in slave phase running backwards.
* Pressing the button will toggle the mode. When soft or hard, the slave is synced to master each phase completion of master.

**Inputs**
* The polyphony of 1V/Oct for master will decide the polyphony of the module.
* If 1V/Oct for slave is not connected and 1V/Oct for master is, then master's will drive both.
* Age CV is 10 years per volt.
* Cross modulation CV is divided by 5 and then added to knob setting.
* Gain CV is 10V to reach 0 dB if knob is turned fully counter-clockwise.
* Ext. sync CV will sync master oscillator.
* The shape CV inputs are added to the shape knob, 1V per shape: 0=sine, 1=Triangle, 2=Saw, 3=Square, 3-5 PWM Square. Negative values give the same shapes inverted.

**CPU usage**
* This is not a cheap module to run, especially in polyphonic mode.