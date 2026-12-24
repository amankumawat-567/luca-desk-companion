#!/usr/bin/env python3
"""Measures a model the way Luca runs it: how often it hears its name, and how often it wakes for nothing.

  5_evaluate.py runs/<name>/luca.tflite [--hours 10]

None of this was used in training: this Mac's voices come from a different
maker, and the hours of talk are the DiPCo dinner party recordings.
"""
import argparse
import json
import os
import random
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).parent
SPEECH = HERE / "data" / "speech"
ROOMS = HERE / "data" / "background" / "rooms" / "16khz"
NOISE = HERE / "data" / "background" / "noise"
AMBIENT = HERE / "data" / "negative" / "dinner_party_eval"

WINDOW = 5         # answers averaged, as in the firmware
SETTLE_S = 1.0     # ignored after waking, as in the firmware
CUTOFFS = [0.5, 0.6, 0.7, 0.8, 0.85, 0.9, 0.93, 0.95, 0.97, 0.98, 0.99]
PLACES = {"close, quiet": (False, 40), "1 m, quiet room": (True, 20), "1 m, noisy room": (True, 5)}  # echo, noise in dB


class Model:
    def __init__(self, path):
        from ai_edge_litert.interpreter import Interpreter

        self.i = Interpreter(model_path=str(path), num_threads=1)
        self.i.allocate_tensors()
        self.inp, self.out = self.i.get_input_details()[0], self.i.get_output_details()[0]
        self.stride = self.inp["shape"][1]

    def averages(self, raw):
        """The averaged answer every 30ms, 0..1, from raw features (0..666), as wake_word.cc computes it."""
        self.i.reset_all_variables()
        q = np.clip((raw.astype(np.int32) * 256 + 333) // 666 - 128, -128, 127).astype(np.int8)
        n = len(q) // self.stride
        p = np.zeros(n + WINDOW - 1)
        for k in range(n):
            self.i.set_tensor(self.inp["index"], q[None, k * self.stride: (k + 1) * self.stride])
            self.i.invoke()
            p[k + WINDOW - 1] = self.i.get_tensor(self.out["index"])[0, 0] / 255
        return np.convolve(p, np.ones(WINDOW) / WINDOW, "valid")


def load(path):
    import soundfile
    from scipy.signal import resample_poly

    a, rate = soundfile.read(path, dtype="float32")
    a = a if a.ndim == 1 else a.mean(axis=1)
    return a if rate == 16000 else resample_poly(a, 16000, rate).astype(np.float32)


def heard(job):
    """The surest a model gets for one clip, said somewhere."""
    model, path, place, take = job
    from microwakeword.audio.audio_utils import generate_features_for_clip
    from scipy.signal import fftconvolve

    echo, snr = PLACES[place]
    rng = random.Random(f"{path}{place}{take}")
    a = load(path)
    a = np.concatenate([np.zeros(32000, np.float32), a, np.zeros(12000, np.float32)])
    if echo:
        a = fftconvolve(a, load(rng.choice(sorted(ROOMS.glob("*.wav")))))[: len(a)]
    loud = np.sqrt(np.mean(np.sort(a**2)[-8000:]))
    noise = load(rng.choice(sorted(NOISE.rglob("*.wav"))))
    noise = np.tile(noise, len(a) // len(noise) + 1)[: len(a)] + np.random.default_rng(0).normal(0, 1e-4, len(a))
    a = a + noise / max(np.sqrt(np.mean(noise**2)), 1e-6) * loud / 10 ** (snr / 20)
    a = a / np.abs(a).max() * 10 ** (rng.uniform(-30, -6) / 20)  # Luca's microphones are quiet
    f = np.round(generate_features_for_clip(a, 10) / 0.0390625)
    return float(Model(model).averages(f)[33:].max())


def false_wakes(job):
    """How often it wakes in one recording, at each cutoff."""
    model, folder, index = job
    from mmap_ninja.ragged import RaggedMmap

    raw = np.asarray(RaggedMmap(folder)[index])
    if raw.dtype != np.uint16:
        raw = np.round(raw / 0.0390625)
    p, hours = Model(model).averages(raw), len(raw) / 360000
    counts = []
    for c in CUTOFFS:
        n, k, hits = 0, 33, np.flatnonzero(p >= c)
        for h in hits:
            if h >= k:
                n, k = n + 1, h + int(SETTLE_S / 0.03)
        counts.append(n)
    return hours, counts


def main():
    a = argparse.ArgumentParser()
    a.add_argument("model", type=Path)
    a.add_argument("--hours", type=float, default=10, help="how much ordinary talk to listen to")
    a = a.parse_args()
    from mmap_ninja.ragged import RaggedMmap

    with ProcessPoolExecutor(max(2, os.cpu_count() - 2)) as pool:
        rows = {}
        for kind, takes in (("eval_mine", 20), ("eval_name", 1), ("eval_near", 1)):
            clips = sorted(map(str, (SPEECH / kind).glob("*.wav")))
            for place in PLACES if clips else ():
                best = np.array(list(pool.map(heard, [(a.model, c, place, t) for c in clips for t in range(takes)], chunksize=8)))
                rows[kind, place] = [float((best >= c).mean()) for c in CUTOFFS]
        jobs, total = [], 0.0
        for folder in sorted(AMBIENT.glob("testing_ambient/**/*_mmap")):
            m = RaggedMmap(folder)
            for i in range(len(m)):
                if total < a.hours:
                    jobs.append((a.model, folder, i))
                    total += len(m[i]) / 360000
        results = list(pool.map(false_wakes, jobs))
    hours = sum(h for h, _ in results)
    wakes = np.sum([c for _, c in results], axis=0) / hours * 8

    print(f"\n{'cutoff':42}" + "".join(f"{c:>7}" for c in CUTOFFS))
    for (kind, place), r in rows.items():
        what = {"eval_mine": "hears you", "eval_name": "hears its name", "eval_near": "wakes to a near miss"}[kind]
        print(f"{what + ': ' + place:42}" + "".join(f"{100 * v:6.0f}%" for v in r))
    print(f"{'false wakes in 8 h of talk':42}" + "".join(f"{w:7.1f}" for w in wakes) + f"   ({hours:.1f} h heard)")
    ok = [i for i, w in enumerate(wakes) if w <= 1]
    if ok:
        i = ok[0]
        print(f"\nLowest cutoff with at most 1 false wake in 8 h: {CUTOFFS[i]}, where it hears "
              f"{100 * rows['eval_name', '1 m, quiet room'][i]:.0f}% of calls from 1 m in a quiet room (goal: 90%).")
    else:
        print("\nNo cutoff keeps it to 1 false wake in 8 h.")
    a.model.with_suffix(".results.json").write_text(json.dumps(
        {"cutoffs": CUTOFFS, "false_wakes_8h": wakes.tolist(), **{f"{k}: {p}": v for (k, p), v in rows.items()}}, indent=1))


if __name__ == "__main__":
    main()
