#include "PrototypeBridge.h"
#include "../cpp/PrototypeAudioBridge.hpp"

#include <mach/mach_time.h>

struct WKProtoBridge {
    inpraise::prototype::PrototypeAudioBridge impl;
};

namespace {
mach_timebase_info_data_t gTimebaseInfo = {0, 0};

inline void ensureTimebase() {
    if (gTimebaseInfo.denom == 0) {
        mach_timebase_info(&gTimebaseInfo);
    }
}
}  // namespace

extern "C" {

WKProtoBridge* wk_proto_create(void) {
    ensureTimebase();
    return new WKProtoBridge();
}

void wk_proto_destroy(WKProtoBridge* bridge) {
    delete bridge;
}

bool wk_proto_atomics_lock_free(const WKProtoBridge* bridge) {
    return (bridge != nullptr) && bridge->impl.areAllRtAtomicsLockFree();
}

void wk_proto_reset(WKProtoBridge* bridge, double sampleRate) {
    if (bridge != nullptr) {
        ensureTimebase();
        bridge->impl.reset(sampleRate);
    }
}

uint64_t wk_proto_begin_session(WKProtoBridge* bridge, double sampleRate) {
    if (bridge == nullptr) {
        return 0ULL;
    }
    ensureTimebase();
    return bridge->impl.beginSession(sampleRate);
}

void wk_proto_begin_stop(WKProtoBridge* bridge) {
    if (bridge != nullptr) {
        bridge->impl.beginStop();
    }
}

bool wk_proto_enter_session_callback(WKProtoBridge* bridge, uint64_t expectedGeneration) {
    return (bridge != nullptr) && bridge->impl.enterSessionCallback(expectedGeneration);
}

void wk_proto_leave_callback(WKProtoBridge* bridge) {
    if (bridge != nullptr) {
        bridge->impl.leaveCallback();
    }
}

uint32_t wk_proto_active_callbacks(const WKProtoBridge* bridge) {
    return (bridge != nullptr) ? bridge->impl.activeCallbackCount() : 0U;
}

void wk_proto_reset_metrics(WKProtoBridge* bridge) {
    if (bridge != nullptr) {
        bridge->impl.resetMetrics();
    }
}

void wk_proto_set_tone_frequency(WKProtoBridge* bridge, float hz) {
    if (bridge != nullptr) {
        bridge->impl.setTestToneFrequency(hz);
    }
}

void wk_proto_set_tone_gain(WKProtoBridge* bridge, float gain) {
    if (bridge != nullptr) {
        bridge->impl.setTestToneGain(gain);
    }
}

void wk_proto_set_input_monitor(WKProtoBridge* bridge, bool enabled) {
    if (bridge != nullptr) {
        bridge->impl.setInputMonitorEnabled(enabled);
    }
}

void wk_proto_render(
    WKProtoBridge* bridge,
    uint32_t numFrames,
    double sampleRate,
    float* outLeft,
    float* outRight,
    const float* inLeft,
    const float* inRight) {
    if (bridge == nullptr) {
        return;
    }
    bridge->impl.render(numFrames, sampleRate, outLeft, outRight, inLeft, inRight);
}

void wk_proto_record_timing(
    WKProtoBridge* bridge,
    uint32_t numFrames,
    double sampleRate,
    uint64_t hostCallbackDurationNs,
    uint64_t renderDurationNs,
    bool hostReportedDiscontinuity) {
    if (bridge == nullptr) {
        return;
    }
    bridge->impl.recordCallbackTiming(
        numFrames,
        sampleRate,
        hostCallbackDurationNs,
        renderDurationNs,
        hostReportedDiscontinuity);
}

void wk_proto_input_ring_reset(WKProtoBridge* bridge) {
    if (bridge != nullptr) {
        bridge->impl.inputRing().reset();
    }
}

uint32_t wk_proto_input_ring_push(
    WKProtoBridge* bridge,
    const float* inLeft,
    const float* inRight,
    uint32_t numFrames) {
    if (bridge == nullptr) {
        return 0;
    }
    return bridge->impl.inputRing().push(inLeft, inRight, numFrames);
}

uint32_t wk_proto_input_ring_pop(
    WKProtoBridge* bridge,
    float* outLeft,
    float* outRight,
    uint32_t numFrames,
    double inputSampleRate,
    double outputSampleRate) {
    if (bridge == nullptr) {
        return 0;
    }
    return bridge->impl.inputRing().pop(
        outLeft,
        outRight,
        numFrames,
        inputSampleRate,
        outputSampleRate);
}

WKProtoMetrics wk_proto_get_metrics(const WKProtoBridge* bridge) {
    WKProtoMetrics out{};
    if (bridge == nullptr) {
        return out;
    }
    const auto snap = bridge->impl.snapshot();
    out.sampleRate = snap.sampleRate;
    out.lastBufferFrames = snap.lastBufferFrames;
    out.callbackCount = snap.callbackCount;
    out.lastHostCallbackNs = snap.lastHostCallbackNs;
    out.maxHostCallbackNs = snap.maxHostCallbackNs;
    out.lastRenderNs = snap.lastRenderNs;
    out.lastDeadlineBudgetNs = snap.lastDeadlineBudgetNs;
    out.minDeadlineMarginNs = snap.minDeadlineMarginNs;
    out.hasMarginSample = snap.hasMarginSample;
    out.overDeadlineCount = snap.overDeadlineCount;
    out.hostDiscontinuityCount = snap.hostDiscontinuityCount;
    out.inputRingOverrunCount = snap.inputRingOverrunCount;
    out.inputRingUnderrunCount = snap.inputRingUnderrunCount;
    out.lastInputPeak = snap.lastInputPeak;
    return out;
}

uint64_t wk_proto_mach_now_ns(void) {
    if (gTimebaseInfo.denom == 0) {
        mach_timebase_info(&gTimebaseInfo);
    }
    const uint64_t ticks = mach_absolute_time();
    return (ticks * gTimebaseInfo.numer) / gTimebaseInfo.denom;
}

}  // extern "C"
