# Strike HD XB r0.3.8 validation

[Overview](README.md) · [Build and install](INSTALL.md) · [Cartridge preparation](tools/README.md)

## Changes since r0.3.7

- **68000 timing.** A countdown replaces repeated 64-bit clock comparisons on the common instruction path. The full event handler still runs at VBlank and frame boundaries. A pending interrupt keeps the CPU on the checked path. The RAM polling shortcut consumes complete instruction pairs and leaves the interrupt boundary to the normal dispatcher.
- **Memory.** The generated code accesses work RAM directly. Hardware registers and other addresses still use the bus handlers.
- **Sound.** The Z80 accesses sound RAM and its mirror directly. It can advance through whole repetitions of a stable loop or a simple DJNZ delay. A memory change, external side effect, pending interrupt or YM2612 timer can limit that work. The mixer still produces each output sample.
- **Z80 edge cases.** The loop detector discards its saved state when an instruction reads or writes the refresh register. The delay shortcut checks for a taken 13-cycle DJNZ so a halted CPU or interrupt cannot be mistaken for a branch.
- **Video.** The scaler and doubled image use linear A8R8G8B8 render targets. Scaling options and the fallback to Sharp remain available.
- **Build.** Each selected title still requires a local cartridge dump. The public project uses `generated/` and `tools/Prepare.cmd`. The package format, six-block audio queue, 60 Hz game clock and title ID stay the same.

## Timing comparison

The original r0.3.8 benchmark used QEMU with a Pentium III CPU model. For each of 300 gameplay ticks it took the fastest of six runs, then averaged those times. These numbers describe CPU work per tick under that setup. They do not measure frame rate on Xbox or xemu.

| Title | r0.3.7 | r0.3.8 | Less time per tick |
| --- | ---: | ---: | ---: |
| Desert Strike | 2.87 ms | 1.65 ms | 43% |
| Jungle Strike | 3.35 ms | 2.47 ms | 26% |
| Urban Strike | 2.30 ms | 1.11 ms | 52% |

The table records the original patch measurements. The host tests below check correctness, including the extra Z80 guards. They do not repeat the timing benchmark.

## Running the tests

Run these commands from the repository root on Linux with Bash, Python 3.12, GCC, G++ and GNU binutils. The default run needs no SDK, cartridge data or Capstone installation.

```sh
bash tests/run.sh
```

To include the game replays, first prepare **all three** supported dumps in a private working copy. Skip the first two commands if the entire collection is ready. Replace the example path with your own directory.

```sh
python3 -m pip install -r tools/requirements.txt
python3 -B tools/prepare.py "/path/to/your/dumps"
bash tests/run.sh --games
```

The script checks the prepared collection before starting the game tests, builds in a temporary directory and removes that directory on exit. A one-game or two-game selection still builds for Xbox. Only the three-game comparison requires every title.

## Host results

| Check | Result |
| --- | --- |
| [Preparation and project layout](tests/test_tools.py) | Eight checks passed, including rejection of empty selections, synthetic SXP round trips, cartridge normalization, launcher checks and both Win32 post-build commands. |
| [Polling](tests/poll_tests.c) and [Z80](tests/z80_tests.c) | Polling boundaries passed. The optimized Z80 matched single stepping at 5,120 cycle boundaries covering refresh reads, delay loops, HALT and interrupt dispatch. |
| [Audio cursor](tests/audio_advance_tests.cpp) and [handoff](tests/audio_handoff_tests.cpp) | Delayed cursor and lock checks passed. All 28 handoffs returned a coherent frame without blocking the reader. |
| [Video](tests/video_tests.cpp) | The software Direct3D tests passed 720 mode, scaling and fallback combinations. The edge shader matched the reference rules on 18,063,360 corners. |
| [Playback](tests/audio_stream_tests.cpp) | At simulated 50 and 60 Hz, all three games matched sequential output across 8,640,000 stereo sample pairs combined. The normal playback runs reported zero gaps and zero errors. |
| [Game replay](tests/core_fuzz.c) | All three titles matched the stored r0.3.5 references across 36,000 ticks, with two 6,000-tick runs per title. The rolling comparison covers 68000 data and address registers, program counter, memory checksums, frame width and stereo audio. |

The DirectSound and Direct3D tests use host substitutes. They cannot establish actual GPU time, audible continuity on a particular system or a successful RXDK link.

## Capturing a stall

1. Press **Back** and open **Diagnostics**. Press **B** to clear counters, then resume. Start with chip timing off.
2. After a hitch, open Diagnostics again and press **Right** for **Stalls**. Compare the audio interval with the overlapping display frame. A slow present and a slow audio refill can happen at different times.
3. If sound dominates, press **Up** on Stalls to enable chip timing. This resets the capture. Repeat the test to separate the Z80 and bus work from mixing. Detailed timing adds extra clock reads.
4. Press and release **Start** to append a record to `D:\strike-r038.log` on a writable HDD install. On disc, photograph both pages. Save the capture before switching games.

Report the title, scene, hardware or xemu version, output mode, filter and timing readings. Keep cartridge dumps, generated files and build products private.

## Xbox and xemu checklist

- Rebuild **Release | Win32**. Confirm the XBE and XISO are present, then verify **R0.3.8** in Diagnostics.
- Try each prepared title through the intro, gameplay, pause, resume and return to the launcher. Listen for sound breakup and check motion during scrolling.
- Test 4:3 and 16:9 at the supported video modes. Compare Sharp and HD Edges, including the screen borders. Check a 64 MB console when available.
- Use a build with one selected game to confirm that omitted titles stay unavailable. Verify a full collection separately.

## Optional font tool

The Xbox build uses the checked-in [glyph atlas](src/glyphs.inc). To regenerate it, install `freetype-py` on the PC and supply Inter Bold, Barlow Condensed Bold and Barlow Condensed Bold Italic in that order. The tool rewrites `src/glyphs.inc`.

```sh
python3 tools/bake-fonts.py "Inter-Bold.ttf" "BarlowCondensed-Bold.ttf" "BarlowCondensed-BoldItalic.ttf"
```
