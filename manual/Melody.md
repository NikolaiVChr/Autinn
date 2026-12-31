When you press the generate button or trigger it by CV, it will generate a randomized melody phrase, that will start playing when current phrase ends.

The melody is not fully random, it follows some constraints borrowed from classical music theory to make the melody sound more pleasing to the ear.

Manipulating the setting knobs/CVs does nothing until generate is triggered. When a knobs CV input is connected the knob will move according to the +/5V CV input, so its either use CV or knob.

The expression knob goes smoothly from 40% (staccatissimo) to almost 100% (legato) of clock cycle note duration.

The output notes can vary in duration, see Generator below.

The octave range it outputs cannot be changed, but if you need it higher or lower just add a VCV Octave module after it.

The tooltips on the rest of knobs should be self-explanatory. (I hope)

Trigger inputs:
* Reset: A trigger here goes back to the first note of the phrase, played on the next clock.

Trigger outputs:
* Start: Sends a trigger each time a phrase starts, also when it repeats.
* New: Sends a trigger only when a newly generated phrase starts, together with Start.

Context menu options:
* Glides keeps gate open: Keep gate open when following note is gliding.
* Only 1-step before glides: Force all notes before a glide to have a duration of 1 clock cycle.
* Generate is immediately: A generated phrase starts right away, instead of when the current phrase ends.
* Generator: Choose how melodies are written. Already generated phrases are kept, only new ones change. Older patches use v1.
  * v1 Capriccio: more leaping.
  * v2 Cantabile: In a singing style.
* Rhythm: Choose how note durations are made, with either generator.
  * Floaty: Free rhythm, phrases can drift.
  * Structured: Phrases follow beats and bars.

Hint: If using this module with ![Autinn Bass](Bass.md), then enable the first two options.