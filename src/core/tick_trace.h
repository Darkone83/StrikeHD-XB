/* Worker-owned counters. The core needs no SDK timer or C runtime.
 * Host programs may opt in at compile time. Keep the callback disarmed
 * outside a traced capture, including boot, prefill and silent fallback. */
#pragma once
#ifndef STRIKE_CORE_TIMING
#if defined(XBOX) || defined(_XBOX)
#define STRIKE_CORE_TIMING 1
#else
#define STRIKE_CORE_TIMING 0
#endif
#endif

typedef struct DSCoreTrace {
    unsigned (*now)(void);
    unsigned detailed, soundMs, mixMs, snapshotMs, cycles, samples;
} DSCoreTrace;

#if STRIKE_CORE_TIMING
#ifdef __cplusplus
extern "C" {
#endif
extern DSCoreTrace *ds_trace;
#ifdef __cplusplus
}
#endif
#endif
