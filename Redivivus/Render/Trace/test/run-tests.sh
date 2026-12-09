#!/bin/sh
# The render trace tests (Redivivus/Render/Trace/README.md). No game data: the trace is synthetic.
#
#   run-tests.sh <diablo2>            replays the synthetic trace through the software renderer
#                                     and checks the frames against golden/synth, then checks the
#                                     recorder: a trace recorded during a replay, whole and started
#                                     mid-way, draws the same frames.
#   run-tests.sh <diablo2> --update   writes golden/synth anew (after a deliberate change to what
#                                     the software renderer draws, or to TraceSynth.cpp).
set -eu
BIN=$1
HERE=$(cd "$(dirname "$0")" && pwd)
GOLDEN="$HERE/golden/synth"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-dummy}"
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}"
export XDG_DATA_HOME="$TMP/home"
mkdir -p "$XDG_DATA_HOME"

"$BIN" --synth-trace "$TMP/synth.d2rt"

if [ "${2:-}" = "--update" ]; then
    rm -f "$GOLDEN"/*.png
    "$BIN" --replay "$TMP/synth.d2rt" --out "$GOLDEN"
    echo "golden frames written to $GOLDEN"
    exit 0
fi

echo "== the synthetic trace against the golden frames"
"$BIN" --replay "$TMP/synth.d2rt" --compare "$GOLDEN"

echo "== a trace recorded during the replay draws the same frames"
D2_RENDER_TRACE="$TMP/rerecorded.d2rt" "$BIN" --replay "$TMP/synth.d2rt"
"$BIN" --replay "$TMP/rerecorded.d2rt" --compare "$GOLDEN"

echo "== a trace started at frame 3 opens with the state it needs"
D2_RENDER_TRACE="$TMP/mid.d2rt" D2_RENDER_TRACE_START=3 D2_RENDER_TRACE_FRAMES=2 "$BIN" --replay "$TMP/synth.d2rt"
mkdir -p "$TMP/mid-golden"
cp "$GOLDEN/frame_00003.png" "$TMP/mid-golden/frame_00000.png"
cp "$GOLDEN/frame_00004.png" "$TMP/mid-golden/frame_00001.png"
"$BIN" --replay "$TMP/mid.d2rt" --compare "$TMP/mid-golden"

echo "== a frame that differs fails the comparison"
mkdir -p "$TMP/wrong"
cp "$GOLDEN"/*.png "$TMP/wrong/"
cp "$GOLDEN/frame_00000.png" "$TMP/wrong/frame_00005.png"
if "$BIN" --replay "$TMP/synth.d2rt" --compare "$TMP/wrong" >/dev/null 2>&1; then
    echo "FAIL: a wrong golden frame passed"
    exit 1
fi

echo "PASS: render trace tests"
