# Intro detection

The background analysis can find where the singing starts and offer it as the end of the intro. It is off by default:
*Settings → Analysis → Automatic intro detection*.

## How it works

1. A small neural network (1 MB, part of the program) listens to the beginning of the song and says 25 times a second how likely it is that somebody
   sings. It looks for the first **sustained** singing, so a single shout or a vocal effect does not count.
2. The sound itself then gives the exact place: the clearest start in the vocal range near that point.

It runs on your computer, needs no internet and sends nothing anywhere. It stops as soon as it has found the singing, and searches at most three minutes
or three quarters of the song.

## What you get

| In the library | Meaning |
|---|---|
| `~0:14` | a suggestion, not accepted yet |
| `~0:14 ?` | an uncertain suggestion: listen before you accept it |
| `–` | no intro: instrumental, sung from the start, or not clear |

- Accept suggestions one by one in the item editor, or in bulk in the library (*Filter → With intro suggestion*, or *With intro suggestion, to be checked*).
- *Write confident results straight in* fills the empty intro at once, but only when the result is confident.
- **An intro you marked by hand is never overwritten.**
- After updating from 0.146.0 or older, suggestions that were not accepted are calculated again. Intros that the old method wrote in stay until you press
  *Recalculate old automatic markers…*. Those accepted from an old suggestion cannot be told apart from them, so they are recalculated too.

## Checking it on your own music

*Check detection…* compares the detection with the intros you marked by hand and shows how many are within 0.5, 1 and 2 seconds, for the old method as
well. It changes nothing. The result can be saved to a text file for a bug report: no audio, and titles only if you tick the box.

## Limits

- Whispering is often not noticed, and singing that fades in is placed where it becomes clear.
- With solo strings the suggestion can be a few seconds early.
- Spoken words before the singing, or a song that is only spoken, give an uncertain suggestion.
- Accuracy depends on the style of music. Use *Check detection…* before you let it write markers into a large library.

## The model

`resources/models/vocal.bin` is made from the *fmn04* checkpoint of [EfficientSED](https://github.com/theMoro/EfficientSED) (MIT licence, trained on
Google's AudioSet) by `scripts/export_vocal_model.py`. Éter runs it with its own code (`src/audio/VocalNet.cpp`), no extra library is needed.
