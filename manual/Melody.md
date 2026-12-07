When you press the generate button or trigger it by CV, it will generate a randomized melody phrase, that will start playing when current phrase ends.

The melody is not fully random, it follows some constraints borrowed from classical music theory to make the melody sound more pleasing to the ear.

Manipulating the setting knobs/CVs does nothing until generate is triggered. When a knobs CV input is connected the knob will move according to the +/5V CV input, so its either use CV or knob.

The expression knob goes smoothly from 40% (staccatissimo) to almost 100% (legato) of clock cycle note duration.

The output notes can vary in duration, see Generator below.

The octave range it outputs cannot be changed, but if you need it higher or lower just add a VCV Octave module after it.

The tooltips on the rest of knobs should be self-explanatory. (I hope)

Context menu options:
* Glides keeps gate open: Keep gate open when following note is gliding.
* Only 1-step before glides: Force all notes before a glide to have a duration of 1 clock cycle.
* Generate is immediately: A generated phrase starts right away, instead of when the current phrase ends.
* Generator: How new phrases are made. Phrases already generated are saved in the patch and always play the same, this only changes the ones you generate from now on. Patches saved before this option existed use v1, new modules use v2.
  * v1 Capriccio: The original, whimsical and leaping. Each note is 1 or 2 clock cycles long. Melodies leap a lot, mostly by thirds.
  * v2 Cantabile: In a singing style. Melodies move mostly by step, like sung melodies do. After a big leap the melody usually steps back the other way, and it avoids the jumpy tritone leap. In scales that don't have 7 notes, phrases start on notes that sound like the 3rd, 5th or 7th.
    The rhythm follows beats and bars: 2 clock cycles is a beat and 8 is a bar. Each beat holds one note or two short notes, and the last note starts on a strong beat and is held until the phrase plus its rest fills whole bars, so the phrase loops in step with the bar. With a 16th note clock that is a 2/4 bar, with an 8th note clock a 4/4 bar.

Hint: If using this module with Autinn Bass, then enable the first two options.