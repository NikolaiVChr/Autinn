Click on a module above to see the individual manual for that module.

## Polyphony
All Autinn modules are either dual or polyphony, except for:
* ![Bass](Bass.md)
* ![Mera](Boomerang.md)
* ![Flopper](Flopper.md)
* ![Aliasmeter](Alias.md)

## Download

Subscribe to the plugin on the VCV plug-in page: [link](https://library.vcvrack.com/Autinn)

## Feedback, bugs and suggestions

Post on the [Autinn issue tracker](https://github.com/NikolaiVChr/Autinn/issues) for that. :)

## History

[Changelog](Changelog.md)

## Standards

### ATTENUATORS

Unless stated otherwise:
* When turned fully anti-clockwise they are closed.
* When turned fully clockwise it takes 5V to span the entire range.

Example 1:
Input to CV is 0-10V, and I want that to span the entire modulation range.
1. Set the attenuator to half.
2. The main knob fully anti-clockwise.

Example 2:
Input to CV is +/- 5V, and I want that to span the entire modulation range.
1. Set the attenuator to half.
2. The main knob to half.

Most CV input without an attenuator works like one set to half: 10V spans the entire range.

### LED KNOBS

Some knobs that have CV input attached have built-in RGB.

The yellow or cyan stripe will show the actual value on the knobs scale that is applied:

![LED KNOB](images/arc-knob-gold.png)

The orange stripe shows that the CV drives the value higher/lower than the knob supports, but the CV supports it:

![LED KNOB](images/arc-knob-orange.png)