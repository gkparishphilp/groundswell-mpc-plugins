#!/bin/bash
# The standard drum pads, checked on all four drum plugins. Run from anywhere.
cd "$(dirname "$0")/.." || exit 1
mkdir -p tests/build
one() { # folder, source, class
  c++ -std=c++17 -O1 -fsanitize=undefined -fno-sanitize-recover=all -I../framework -DPLUGIN_SRC="\"../$1/src/$2.cpp\"" -DPLUGIN_CLASS="$2" tests/drum_pads_test.cpp -o "tests/build/$2" &&
  MPC_PLUGIN_FOLDER="$PWD/$1" "tests/build/$2" > "tests/build/$2.log" 2>&1; local r=$?
  echo "$1: $(tail -1 "tests/build/$2.log")"; return $r
}
pids=(); fail=0
one "Analog Drums" AnalogDrums & pids+=($!)
one "Digital Drums" DigitalDrums & pids+=($!)
one "FM Drums" FmDrums & pids+=($!)
one "Sample Drums" SampleDrums & pids+=($!)
for p in "${pids[@]}"; do wait "$p" || fail=1; done
exit $fail
