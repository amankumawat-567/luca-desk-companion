# Teaching Luca its name

Everything that makes the model Luca uses to hear “Hey Luca”. It is trained with [microWakeWord](https://github.com/OHF-Voice/micro-wake-word), entirely from computer voices: nobody has to record anything, though a few recordings of your own help it hear you.

It runs on a Mac or a Linux computer (step 5 needs the Mac's voices). Allow about 45 GB of free disk and a few hours, most of it waiting. No graphics card needed.

```
python3 -m pip install uv
./1_get_data.sh                                     # about 7 GB of downloads
uv venv --python 3.12 .venv
uv pip install --python .venv/bin/python -e tools/microWakeWord torch soundfile piper-sample-generator "setuptools<80" "audiomentations>=0.40" tensorboard
.venv/bin/python 2_make_speech.py                   # the name in many voices
.venv/bin/python 3_make_features.py                 # with noise and echo added
.venv/bin/python 4_train.py first                   # makes runs/first/luca.tflite
.venv/bin/python 5_evaluate.py runs/first/luca.tflite
```

**Your own voice:** put recordings of you saying “Hey Luca”, one per file and in any format, in `data/my_audio/` before step 2. Twenty or more work best: near and far, quick and slow, in the room where Luca lives. They stay on your computer and out of git.

Steps 1 to 3 can be stopped and run again; they carry on where they were. Training starts over, from the last model with that name if there is one.

| File | What it does |
| --- | --- |
| `phrases.py` | The name, and the words Luca must not confuse with it. **Start here to change the name.** |
| `1_get_data.sh` | Downloads the voices, room echoes, noise, and hours of other sounds |
| `2_make_speech.py` | Has about 1,100 voices say the name and the near misses |
| `3_make_features.py` | Plays each clip in a random room over random noise, and turns it into what Luca's software reads |
| `4_train.py` | Trains the model and shrinks it for the ESP32 |
| `5_evaluate.py` | How often it hears the name, and how often it wakes for nothing |

`data/`, `tools/`, `runs/` and `.venv/` are not in git.

## What to look for

Step 5 prints a row for each test and a column for each cutoff, which is how sure Luca has to be. The goals are at least 90% of calls from 1 m in a quiet room, and at most 1 false wake in 8 hours. If no cutoff meets both, add the words that fooled it to `NEAR` in `phrases.py`, or raise `--negative-weight` or `--steps` in step 4.

The numbers come from computer voices, so they only say which model to try. The real test is you, your room and the board.

## Putting it on Luca

1. Copy `luca.tflite` to `firmware/luca/main/voice/hey_luca.tflite`.
2. Set its cutoff in `firmware/luca/main/CMakeLists.txt`.
3. `idf.py reconfigure`, then build and flash.

## Licence

The scripts are MIT, like the rest of Luca. **A model you train with this data is for non-commercial use only**: the speech and noise sets (`kahrendt/microwakeword`, ESC-50, the L2-ARCTIC voices) are licensed CC BY-NC.
