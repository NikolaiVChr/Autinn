## Fluencerator

When you press the generate button or trigger it by CV, it will generate a randomized melody phrase, that will start playing when current phrase ends.

The melody is not fully random, it follows some constraints borrowed from classical music theory to make the melody sound more pleasing to the ear.

Manipulating the setting knobs/CVs does nothing until generate is triggered. When a knobs CV input is connected the knob will move according to the +/5V CV input, so its either use CV or knob.

The expression knob goes smoothly from 40% (staccatissimo) to almost 100% (legato) of clock cycle note duration.

The output notes can wary in duration. If we define for example the input clock to be 16th notes, then it might output 16th, 8th and dotted 8ths.

The octave range it outputs cannot be changed, but if you need it higher or lower just add a VCV Octave module after it.

The tooltips on the rest of knobs should be self-explanatory. (I hope)

Context menu options:
* Keep gate open when following note is gliding
* Force all notes before a glide to have a duration of 1 clock cycle.

Hint: If using this module with Autinn Bass, then enable both those options.