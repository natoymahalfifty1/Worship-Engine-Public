#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WKProtoBridge WKProtoBridge;

typedef struct WKProtoMetrics {
    double sampleRate;
    uint32_t lastBufferFrames;
    uint64_t callbackCount;
    uint64_t lastHostCallbackNs;
    uint64_t maxHostCallbackNs;
    uint64_t lastRenderNs;
    double lastDeadlineBudgetNs;
    int64_t minDeadlineMarginNs;
    bool hasMarginSample;
    uint64_t overDeadlineCount;
    uint64_t hostDiscontinuityCount;
    uint64_t inputRingOverrunCount;
    uint64_t inputRingUnderrunCount;
    float lastInputPeak;
} WKProtoMetrics;

WKProtoBridge* wk_proto_create(void);
void wk_proto_destroy(WKProtoBridge* bridge);
bool wk_proto_atomics_lock_free(const WKProtoBridge* bridge);

// Quiescent-only full audio-state reset (phase, SPSC input ring, and metrics).
void wk_proto_reset(WKProtoBridge* bridge, double sampleRate);

// Session generation gate (T-03).
uint64_t wk_proto_begin_session(WKProtoBridge* bridge, double sampleRate);
void wk_proto_begin_stop(WKProtoBridge* bridge);
bool wk_proto_enter_session_callback(WKProtoBridge* bridge, uint64_t expectedGeneration);
void wk_proto_leave_callback(WKProtoBridge* bridge);
uint32_t wk_proto_active_callbacks(const WKProtoBridge* bridge);

// Safe while RT callbacks and input tap are active (resets metrics only).
void wk_proto_reset_metrics(WKProtoBridge* bridge);

void wk_proto_set_tone_frequency(WKProtoBridge* bridge, float hz);
void wk_proto_set_tone_gain(WKProtoBridge* bridge, float gain);
void wk_proto_set_input_monitor(WKProtoBridge* bridge, bool enabled);

// Real-time safe C entry points for RemoteIO AURenderCallback and AVAudioSourceNode.
void wk_proto_render(
    WKProtoBridge* bridge,
    uint32_t numFrames,
    double sampleRate,
    float* outLeft,
    float* outRight,
    const float* inLeft,
    const float* inRight);

void wk_proto_record_timing(
    WKProtoBridge* bridge,
    uint32_t numFrames,
    double sampleRate,
    uint64_t hostCallbackDurationNs,
    uint64_t renderDurationNs,
    bool hostReportedDiscontinuity);

// Preallocated lock-free SPSC input ringbuffer for AVAudioEngine input tap handoff.
void wk_proto_input_ring_reset(WKProtoBridge* bridge);
uint32_t wk_proto_input_ring_push(
    WKProtoBridge* bridge,
    const float* inLeft,
    const float* inRight,
    uint32_t numFrames);
uint32_t wk_proto_input_ring_pop(
    WKProtoBridge* bridge,
    float* outLeft,
    float* outRight,
    uint32_t numFrames,
    double inputSampleRate,
    double outputSampleRate);

WKProtoMetrics wk_proto_get_metrics(const WKProtoBridge* bridge);
uint64_t wk_proto_mach_now_ns(void);

#ifdef __cplusplus
}
#endif
