#!/bin/bash
# Plays the settings of every program Analog Synth 1.3 had on 1.3's own engine (from git) and on the current one, and compares
# the audio sample for sample. The controls added since must do nothing at their defaults.
#   "plugins/Analog Synth/tests/oldbank.sh"
set -eu
here="$(cd "$(dirname "$0")" && pwd)"; repo="$(cd "$here/../.." && pwd)"; fw="$(cd "$repo/../framework" && pwd)"
old=b81a591; programs=36
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/src" "$work/tests"
git -C "$repo" show "$old:Analog Synth/src/AnalogSynth.cpp" > "$work/src/AnalogSynth.cpp"
cp "$here/render.cpp" "$work/tests/"
c++ -std=c++17 -O2 -I "$fw" -o "$work/old" "$work/tests/render.cpp" &
c++ -std=c++17 -O2 -I "$fw" -o "$work/new" "$here/render.cpp" & wait
bad=0
for ((p = 0; p < programs; ++p)); do
  # the old program's own values, set on both engines: the current bank has other programs in these places
  sets=(); i=0; for v in $("$work/old" --dump --prog $p | tr -d '[]' | tr ',' ' '); do sets+=(--set $i=$v); i=$((i + 1)); done
  for sr in 44100 48000; do
    args=(--sr $sr --block 96 --frames 150000 --prog 0 "${sets[@]}" --bpm 117 --playing --ev 48,120,0,40000 --ev 60,90,9000,60000
          --ev 67,60,9000,61000 --ev 72,127,20000,30000 --ev 55,100,70000,110000 --ev 43,45,90000,130000
          --cc 1,90,50000 --at 100,80000 --bend 6000,95000)
    "$work/old" --out "$work/a" "${args[@]}"; "$work/new" --out "$work/b" "${args[@]}"
    cmp -s "$work/a" "$work/b" || { echo "program $p at $sr Hz differs"; bad=1; }
  done
done
[ $bad = 0 ] && echo "all $programs programs are identical to $old"
exit $bad
