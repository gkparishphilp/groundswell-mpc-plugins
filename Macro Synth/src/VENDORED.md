# What is vendored here, and from where

`plaits/` and `stmlib/` are **not Groundswell code.** They are Émilie Gillet's,
MIT licensed, copied in unmodified. Nothing upstream is edited on the way in —
the two portability patches Reef needs live in the generated `vendor_*.cpp`
shims, which are ours, precisely so this tree stays a clean copy.

| tree | upstream | commit | taken |
|---|---|---|---|
| `plaits/` | [pichenettes/eurorack](https://github.com/pichenettes/eurorack) `plaits/` | `f4cfa769` (2026-10-12) | `dsp/` (whole), `resources.cc`, `resources.h`, `user_data.h` |
| `stmlib/` | [pichenettes/stmlib](https://github.com/pichenettes/stmlib) | `d18def81` (2023-09-03) | `dsp/`, `utils/`, `stmlib.h` |

Every file keeps its original copyright header and MIT notice. `LICENSE.stmlib`
is upstream stmlib's licence file; `eurorack` ships no top-level licence file,
and states its terms in each file's header instead.

## What was deliberately NOT taken

`hardware_design/` (~980 KB of PCB files), `drivers/` (STM32 hardware),
`test/`, `resources/` (the Python that *generates* `resources.cc`) and
`stmlib/third_party/`. Vendoring either clone whole would put tens of megabytes
of unrelated code in a public repository — `stmlib` alone is 49 MB, almost all
of it `third_party/` and `.git`.

## Refreshing it

    git clone --depth 1 https://github.com/pichenettes/eurorack.git
    git clone --depth 1 https://github.com/pichenettes/stmlib.git

    SRC=<dir holding both> SDK=<path to sdk> \
      python3 tools/reef/vendor.py          # in the grovr repo

That script owns this directory: it re-copies the trees, drops shims that no
longer match a source, and regenerates the rest from an explicit source list.
Then update the commits in the table above.

**The shim count is load-bearing, not incidental** — Plaits does not unity-build
and the SDK's `build.py` globs `src/*.cpp` flat, so one translation unit per
upstream source is what bridges the two. See `../README.md` and, in the grovr
repo, `DESIGN-mpc-reef.md` §2.
