#!/usr/bin/env python3
"""Puts the generated speech in noisy, echoing rooms, and turns it into the features Luca hears.

data/speech/name and near -> data/features/name and near, split 80/10/10 into
training, validation and testing. Your own recordings are all for training.
"""
import shutil
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent
SPEECH = HERE / "data" / "speech"
FEATURES = HERE / "data" / "features"
BACKGROUND = HERE / "data" / "background"

RATE = 16000
CLIP_S = 3.2    # enough lead-in for the noise reduction to settle
KEEP = 230      # features kept, 10ms each: the model looks at about 2s
SLIDES = 3      # copies shifted by one feature, since the model sees every third
WORKERS = 8
MINE = 4000     # times your own recordings are used, in total


def load(path):
    import soundfile
    from scipy.signal import resample_poly

    audio, rate = soundfile.read(path, dtype="float32")
    if audio.ndim > 1:
        audio = audio.mean(axis=1)
    if rate != RATE:
        g = np.gcd(rate, RATE)
        audio = resample_poly(audio, RATE // g, rate // g).astype(np.float32)
    loud = np.abs(audio) > 0.01 * np.abs(audio).max(initial=1e-6)
    audio = audio[loud.argmax(): len(audio) - loud[::-1].argmax()]
    return audio / max(np.abs(audio).max(initial=0), 1e-6) * 0.9


def shard(job):
    kind, split, index, paths, repeat = job
    out = FEATURES / kind / split / f"{index}_mmap"
    if out.exists():
        return 0
    import random

    from microwakeword.audio.audio_utils import generate_features_for_clip
    from microwakeword.audio.augmentation import Augmentation
    from mmap_ninja.ragged import RaggedMmap

    seed = zlib.crc32(f"{kind}{split}{index}".encode())  # hash() differs from run to run
    random.seed(seed)
    np.random.seed(seed)
    augment = Augmentation(
        augmentation_duration_s=CLIP_S,
        augmentation_probabilities={
            "SevenBandParametricEQ": 0.25, "TanhDistortion": 0.1, "PitchShift": 0.15, "BandStopFilter": 0.1,
            "AddColorNoise": 0.25, "AddBackgroundNoise": 0.7, "Gain": 1.0, "RIR": 0.7,
        },
        impulse_paths=[str(BACKGROUND / "rooms" / "16khz")],
        background_paths=[str(BACKGROUND / "noise"), str(BACKGROUND / "music")],
        background_min_snr_db=-5, background_max_snr_db=15, min_gain_db=-45, max_gain_db=0,
        min_jitter_s=0.15, max_jitter_s=0.3)
    slides = SLIDES if split == "training" else 1

    def features():
        for path in paths:
            audio = load(path)
            for _ in range(repeat):
                f = generate_features_for_clip(augment.augment_clip(audio), 10)
                f = np.round(f[-(KEEP + slides - 1):] / 0.0390625).astype(np.uint16)  # as the downloaded sets are
                for i in range(slides):
                    yield f[i: len(f) - slides + 1 + i]

    part = out.with_name(f"{index}.part")
    shutil.rmtree(part, ignore_errors=True)
    part.parent.mkdir(parents=True, exist_ok=True)
    RaggedMmap.from_generator(out_dir=part, sample_generator=features(), batch_size=200, verbose=False)
    part.rename(out)
    return len(paths) * repeat * slides


def main():
    jobs = []
    for kind in ("name", "near"):
        paths = sorted(map(str, (SPEECH / kind).glob("*/*.wav")))
        np.random.default_rng(0).shuffle(paths)
        a, b = int(len(paths) * 0.8), int(len(paths) * 0.9)
        for split, part, repeat in (("training", paths[:a], 2), ("validation", paths[a:b], 1), ("testing", paths[b:], 1)):
            pieces = np.array_split(part, max(1, len(part) // 400))
            jobs += [(kind, split, i, list(p), repeat) for i, p in enumerate(pieces)]
    mine = sorted(map(str, (SPEECH / "mine").glob("*.wav")))
    shutil.rmtree(FEATURES / "mine", ignore_errors=True)  # there may be new recordings
    jobs += [("mine", "training", i, mine, -(-MINE // (len(mine) * WORKERS))) for i in range(WORKERS if mine else 0)]
    made = 0
    with ProcessPoolExecutor(WORKERS) as pool:
        for i, n in enumerate(pool.map(shard, jobs)):
            made += n
            if (i + 1) % 10 == 0 or i + 1 == len(jobs):
                print(f"{i + 1}/{len(jobs)} pieces, {made} examples", flush=True)


if __name__ == "__main__":
    main()
