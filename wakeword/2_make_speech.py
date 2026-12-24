#!/usr/bin/env python3
"""Has computer voices say the name, and things that sound like it, into data/speech/.

  name/, near/            for training: about 1,100 voices with many accents
  mine/, eval_mine/       your own recordings from data/my_audio/, if any: three
                          in five for training, the rest for 5_evaluate.py
  eval_name/, eval_near/  for 5_evaluate.py: this Mac's own voices, from a
                          different maker, never used in training
"""
import shutil
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path

from phrases import NAME, NEAR, SENTENCES

HERE = Path(__file__).parent
OUT = HERE / "data" / "speech"
TOOLS = HERE / "tools"

LIBRITTS = TOOLS / "libritts_r.pt"
VOICES = ["en_US-l2arctic-medium", "en_US-arctic-medium", "en_GB-vctk-medium"]
MAC_VOICES = [
    "Daniel", "Karen", "Moira", "Rishi", "Samantha", "Tessa", "Kathy", "Ralph", "Fred", "Junior",
    "Eddy (English (UK))", "Flo (English (UK))", "Reed (English (UK))", "Sandy (English (UK))", "Shelley (English (UK))",
    "Eddy (English (US))", "Flo (English (US))", "Reed (English (US))", "Sandy (English (US))", "Rocko (English (US))",
]


def done(folder, count):
    return folder.exists() and len(list(folder.glob("*.wav"))) >= count


def generator():
    import torch

    if not hasattr(torch.jit, "script"):  # gone from new versions; it only made things faster
        torch.jit.script = lambda f: f
    sys.path.insert(0, str(TOOLS / "piper-sample-generator"))
    import piper_sample_generator.__main__ as g
    return g


def libritts(job):
    kind, texts, count = job
    folder = OUT / kind / "libritts"
    if done(folder, count):
        return
    generate_samples = generator().generate_samples
    # Mixes pairs of its 904 speakers, leaning towards the second of the pair,
    # which is the one that changes from clip to clip.
    generate_samples(texts, folder, LIBRITTS, max_samples=count, batch_size=50, slerp_weights=(0.5, 0.75, 0.95),
                     length_scales=(0.9, 1.15, 1.4, 1.7, 2.0), noise_scales=(0.5, 0.667, 0.9), noise_scale_ws=(0.6, 0.8, 1.0),
                     max_speakers=850)


def onnx(job):
    kind, texts, count, voice = job
    folder = OUT / kind / voice
    if done(folder, count):
        return
    generate_samples_onnx = generator().generate_samples_onnx
    generate_samples_onnx(texts, folder, TOOLS / "voices" / f"{voice}.onnx", max_samples=count,
                          length_scales=(0.8, 0.95, 1.1, 1.3), noise_scales=(0.5, 0.667, 0.9), noise_scale_ws=(0.6, 0.9))


def mac_voice(job):
    folder, i, voice, rate, text = job
    path = OUT / folder / f"{i}.wav"
    if not path.exists():
        subprocess.run(["say", "-v", voice, "-r", str(rate), "-o", path, "--data-format=LEI16@16000", text], check=True)


def my_audio():
    files = sorted(f for f in (HERE / "data" / "my_audio").glob("*") if f.is_file() and not f.name.startswith("."))
    for folder in ("mine", "eval_mine"):
        shutil.rmtree(OUT / folder, ignore_errors=True)
        (OUT / folder).mkdir(parents=True)
    for i, f in enumerate(files):
        folder = "eval_mine" if i % 5 in (1, 3) else "mine"
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", f, "-ac", "1", "-ar", "16000", OUT / folder / f"{i}.wav"], check=True)
    print(f"{len(files)} recordings of your own", flush=True)


def main():
    config = TOOLS / "piper-sample-generator" / "models" / "en_US-libritts_r-medium.pt.json"
    shutil.copy(config, f"{LIBRITTS}.json")
    for f in ("eval_name", "eval_near"):
        (OUT / f).mkdir(parents=True, exist_ok=True)

    my_audio()
    mac = [("eval_name", v, r, t) for v in MAC_VOICES for r in (150, 185, 220) for t in ("Hey Luca", "Hey Luca!")]
    mac += [("eval_near", v, 180, t) for v in MAC_VOICES for t in SENTENCES]
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(mac_voice, [(f, i, v, r, t) for i, (f, v, r, t) in enumerate(mac)]))
    print("this Mac's voices done", flush=True)

    jobs = [("name", NAME, 2400, v) for v in VOICES] + [("near", NEAR, 1500, v) for v in VOICES]
    with ProcessPoolExecutor(3) as pool:
        futures = [pool.submit(onnx, j) for j in jobs]
        libritts(("name", NAME, 12000))
        libritts(("near", NEAR, 6000))
        for f in futures:
            f.result()
    for d in sorted(OUT.glob("*/*/")):
        print(d.relative_to(OUT), len(list(d.glob("*.wav"))))


if __name__ == "__main__":
    main()
