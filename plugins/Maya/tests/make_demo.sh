#!/usr/bin/env bash
# Renders Maya's demo video (Linux container; head-less EGL, software GPU, ~1-2 min for 32 s).
#   tests/make_demo.sh <build dir> <out.mp4>
# The track is synthesised by make_demo_audio.py; the picture follows the script in MayaTests.cpp
# (kScript): the same parameter moves FL automation would make, the audio drives the listeners.
set -euo pipefail
build="$1"; out="$2"
tmp=$(mktemp -d)
here="$(cd "$(dirname "$0")" && pwd)"
python3 -I "$here/make_demo_audio.py" "$tmp/track.wav"
"$build/plugins/Maya/MayaTests_artefacts/Release/MayaTests" --demo "$tmp/track.wav" "$tmp/frames.rgb" 1280 720
ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s 1280x720 -r 30 -i "$tmp/frames.rgb" -i "$tmp/track.wav" \
    -vf vflip -c:v libx264 -preset slow -crf 28 -tune grain -pix_fmt yuv420p -c:a aac -b:a 160k -shortest "$out"
rm -rf "$tmp"
echo "wrote $out"
