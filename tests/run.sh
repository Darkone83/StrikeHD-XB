#!/usr/bin/env bash
# Linux host checks. No Xbox SDK or cartridges needed for the default run.
# Pass --games for the full playback and CPU checks after preparing all three.
set -euo pipefail
cd "$(dirname "$0")/.."
if (( $# > 1 )); then echo "Usage: bash tests/run.sh [--games]" >&2; exit 2; fi
case "${1:-}" in
    "") ;;
    --games)
        python3 -B tools/prepare.py --check
        for id in desert jungle urban; do
            if [[ ! -f generated/data/$id.sxp ]]; then
                echo "Prepare all three games before running --games." >&2
                exit 1
            fi
        done ;;
    *) echo "Usage: bash tests/run.sh [--games]" >&2; exit 2 ;;
esac

python3 -B tests/test_tools.py
d=$(mktemp -d)
trap 'rm -rf -- "$d"' EXIT
c=src/core
cc=(gcc -std=c11 -O2 -I"$c" -fwrapv -ffunction-sections -fdata-sections)
cpp=(g++ -std=c++17 -O2 -Isrc -I"$c")
for f in "$c/sxp.c" "$c/util/sha1.c" "$c/hw/vdp_render.c"; do
    "${cc[@]}" -c "$f" -o "$d/$(basename "$f").o"
done
for f in bench launcher display; do
    "${cpp[@]}" -c "src/$f.cpp" -o "$d/$f.o"
done
ui=("$d"/{bench,launcher,display,sxp.c,sha1.c}.o)
for suite in bench launcher; do
    "${cpp[@]}" "tests/${suite}_tests.cpp" "${ui[@]}" -o "$d/$suite"
    "$d/$suite"
    echo "$suite passed"
done
"${cc[@]}" tests/poll_tests.c -Wl,--gc-sections -o "$d/poll"
"$d/poll"
"${cc[@]}" tests/z80_tests.c "$c/hw/z80.c" -o "$d/z80"
"$d/z80"
"${cpp[@]}" -Itests/audio_host tests/audio_advance_tests.cpp "$d/bench.o" -o "$d/advance"
"$d/advance"
"${cpp[@]}" -pthread -Itests/thread_host tests/audio_handoff_tests.cpp "$d/bench.o" -o "$d/handoff"
"$d/handoff"
"${cpp[@]}" -Itests/video_host tests/video_tests.cpp "${ui[@]}" "$d/vdp_render.c.o" -Wl,--gc-sections -o "$d/video"
"$d/video" "" images/launch.rgb

if [[ ${1:-} == --games ]]; then
    mkdir "$d/obj"
    for f in "$c"/*.c "$c"/*/*.c; do
        "${cc[@]}" -DSTRIKE_CORE_TIMING=1 -DNDEBUG -c "$f" -o "$d/obj/$(basename "$f").o"
    done
    for f in "$c"/*/*.cpp; do
        "${cpp[@]}" -I"$c/ymfm" -fno-exceptions -fno-rtti -DNDEBUG -c "$f" -o "$d/obj/$(basename "$f").o"
    done
    for f in generated/{desert,jungle,urban}/*.c; do
        "${cc[@]}" -O0 -DNDEBUG -c "$f" -o "$d/obj/$(basename "$f").o"
    done
    games=(generated/data/{desert,jungle,urban}.sxp)
    "${cpp[@]}" -DSTRIKE_CORE_TIMING=1 -Itests/audio_host tests/audio_stream_tests.cpp "$d/bench.o" "$d"/obj/*.o -o "$d/stream"
    "$d/stream" "${games[@]}"
    "${cc[@]}" -I"$c/runtime" -c tests/core_fuzz.c -o "$d/fuzz.o"
    g++ "$d/fuzz.o" "$d"/obj/*.o -o "$d/fuzz"
    "$d/fuzz" "${games[@]}"
fi
