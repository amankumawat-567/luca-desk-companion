#!/bin/bash
# Downloads what training needs, about 6 GB, into data/ and tools/. Safe to
# run again: it picks up where it stopped.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p data/negative data/background tools

# "Everything that isn't the name", already turned into features: speech,
# dinner parties, music and noise. CC BY-NC 4.0: not for commercial use.
NEGATIVES=https://huggingface.co/datasets/kahrendt/microwakeword/resolve/main
get_negative() {
  [ -d "data/negative/$1" ] && return
  curl -fsSL --retry 5 -C - -o "data/negative/$1.zip" "$NEGATIVES/$1.zip"
  unzip -tq "data/negative/$1.zip" > /dev/null
  unzip -q "data/negative/$1.zip" -d data/negative
  rm "data/negative/$1.zip"
  echo "got $1"
}
pids=()
esc=()
for n in dinner_party dinner_party_eval no_speech speech; do get_negative "$n" & pids+=($!); done

# The voice that says the name in 904 different ways, and the trainer.
VOICE=tools/libritts_r.pt
if [ ! -f "$VOICE" ]; then
  curl -fsSL --retry 5 -C - -o "$VOICE.part" \
    https://github.com/rhasspy/piper-sample-generator/releases/download/v2.0.0/en_US-libritts_r-medium.pt
  mv "$VOICE.part" "$VOICE"
fi
[ -d tools/microWakeWord ] || git clone -q --depth 1 https://github.com/OHF-Voice/micro-wake-word tools/microWakeWord
[ -d tools/piper-sample-generator ] ||
  git clone -q --depth 1 https://github.com/rhasspy/piper-sample-generator tools/piper-sample-generator

# More voices, for more accents. l2arctic is 24 people whose first language is
# Hindi, Korean, Mandarin, Spanish, Vietnamese or Arabic (CC BY-NC 4.0).
for v in en/en_US/l2arctic en/en_US/arctic en/en_GB/vctk; do
  name=$(echo "$v" | cut -d/ -f2-3 | tr / -)-medium
  for ext in onnx.json onnx; do
    f="tools/voices/$name.$ext"
    [ -f "$f" ] || { mkdir -p tools/voices; curl -fsSL --retry 5 -o "$f.part" \
      "https://huggingface.co/rhasspy/piper-voices/resolve/main/$v/medium/$name.$ext" && mv "$f.part" "$f"; }
  done
done
echo "got voices"

# Echoes of real rooms, and noise and music to say the name over.
ROOMS=https://huggingface.co/datasets/davidscripka/MIT_environmental_impulse_responses
if [ ! -d data/background/rooms ]; then
  rm -rf data/background/rooms.part && mkdir -p data/background/rooms.part/16khz
  curl -fsSL "${ROOMS/co\/datasets/co/api/datasets}/tree/main/16khz" | grep -oE '16khz/[^"]+\.wav' | sort -u |
    xargs -P 8 -I{} curl -fsSL --retry 5 -o "data/background/rooms.part/{}" "$ROOMS/resolve/main/{}"
  mv data/background/rooms.part data/background/rooms
fi
get_zip() {  # name, address
  [ -d "data/background/$1" ] && return
  curl -fsSL --retry 5 -o "data/background/$1.zip" "$2"
  unzip -q "data/background/$1.zip" -d "data/background/$1.part"
  rm "data/background/$1.zip"
  mv "data/background/$1.part" "data/background/$1"
}
# ESC-50, 2,000 everyday noises, CC BY-NC 3.0.
if [ ! -d data/background/noise ]; then
  mkdir -p data/background/noise.part
  ESC=https://huggingface.co/datasets/ashraq/esc50/resolve/main/data
  for f in train-00000-of-00002-2f1ab7b824ec751f train-00001-of-00002-27425e5c1846b494; do
    curl -fsSL --retry 5 -C - -o "data/background/$f.parquet" "$ESC/$f.parquet" & esc+=($!)
  done
  for p in "${esc[@]}"; do wait "$p"; done
  uv run -q --no-project --python 3.12 --with pyarrow python - <<'PY'
import glob
import pyarrow.parquet as pq
for f in glob.glob("data/background/*.parquet"):
    for batch in pq.ParquetFile(f).iter_batches(50):
        for row in batch.to_pylist():
            open("data/background/noise.part/" + row["filename"], "wb").write(row["audio"]["bytes"])
PY
  rm data/background/*.parquet
  mv data/background/noise.part data/background/noise
fi
get_zip music https://huggingface.co/datasets/mchl914/fma_xsmall/resolve/main/fma_xs.zip
echo "got echoes, noise and music"

for p in "${pids[@]}"; do wait "$p"; done
echo "all here"
