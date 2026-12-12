#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WKAudioCore WKAudioCore;

/// Explicit audio stream format contract for the portable C++17 core.
typedef struct WKAudioFormat {
    double sampleRate;
    uint32_t channelCount;
    uint32_t maxFramesPerSlice;
} WKAudioFormat;

/// Non-interleaved stereo render buffer passed into `wk_core_render`.
typedef struct WKAudioRenderBuffer {
    float* left;
    float* right;
    uint32_t frameCount;
    double sampleRate;
    uint64_t sampleTime;
} WKAudioRenderBuffer;

#define WK_AUDIO_INVALID_SAMPLE_TIME UINT64_MAX

/// Fixed-size MIDI 1.0 channel voice event for lock-free control->RT handoff.
typedef struct WKAudioMidiEvent {
    uint8_t status;
    uint8_t data1;
    uint8_t data2;
    uint32_t sampleOffset;
} WKAudioMidiEvent;

typedef enum WKAudioArpDirection {
    WK_ARP_DIR_UP = 0,
    WK_ARP_DIR_DOWN = 1,
    WK_ARP_DIR_UP_DOWN = 2,
    WK_ARP_DIR_OUTSIDE_IN = 3,
    WK_ARP_DIR_RANDOM = 4,
    WK_ARP_DIR_AS_PLAYED = 5
} WKAudioArpDirection;

typedef enum WKAudioArpRate {
    WK_ARP_RATE_QUARTER = 0,
    WK_ARP_RATE_EIGHTH_DOTTED = 1,
    WK_ARP_RATE_EIGHTH = 2,
    WK_ARP_RATE_EIGHTH_TRIPLET = 3,
    WK_ARP_RATE_SIXTEENTH_DOTTED = 4,
    WK_ARP_RATE_SIXTEENTH = 5,
    WK_ARP_RATE_SIXTEENTH_TRIPLET = 6,
    WK_ARP_RATE_THIRTY_SECOND = 7
} WKAudioArpRate;

typedef enum WKAudioArpCommandType {
    WK_ARP_CMD_UPDATE_PARAMS = 0,
    WK_ARP_CMD_SET_ENABLED = 1,
    WK_ARP_CMD_NOTE_ON = 2,
    WK_ARP_CMD_NOTE_OFF = 3,
    WK_ARP_CMD_RELEASE_LATCHED = 4,
    WK_ARP_CMD_DISCONNECT_SOURCE = 5,
    WK_ARP_CMD_PANIC = 6,
    WK_ARP_CMD_UPDATE_GRID = 7,
    WK_ARP_CMD_REPLACE_RUNTIME = 8,
    WK_ARP_CMD_SET_TRANSPORT_BPM = 9,
    WK_ARP_CMD_RESET_TRANSPORT = 10
} WKAudioArpCommandType;

typedef struct WKAudioArpParams {
    bool enabled;
    uint8_t direction;
    uint8_t rate;
    uint8_t octaves;
    uint8_t variation;
    double gate;
    double swing;
    bool latch;
    int32_t velocitySteps[16];
    uint8_t velocityStepCount;
    uint8_t patternLength;
    bool continuous;
    uint8_t channel;
} WKAudioArpParams;

typedef struct WKAudioArpCommand {
    uint8_t type;
    uint64_t runtimeId;
    int32_t sourceId;
    uint8_t channel;
    uint8_t note;
    uint8_t velocity;
    bool flag;
    int32_t gridEpoch;
    int32_t arpBusHash;
    bool hasArpBus;
    double bpm;
    WKAudioArpParams params;
} WKAudioArpCommand;

/// Lock-free seqlock-protected metrics snapshot.
typedef struct WKAudioEngineMetrics {
    double sampleRate;
    uint32_t channelCount;
    uint32_t lastFrameCount;
    uint64_t callbackCount;
    uint64_t xrunCount;
    uint64_t queuedMidiEvents;
    uint64_t droppedMidiEvents;
    uint64_t lastRenderNs;
    uint64_t maxRenderNs;
    uint8_t currentModWheel;
    uint64_t appliedResetEpoch;
    double currentBeat;
    double currentBpm;
    uint64_t transportSamples;
    uint64_t transportDiscontinuities;
    uint64_t invalidMidiOffsets;
    uint64_t droppedArpCommands;
    uint64_t dispatchedMidiEvents;
    uint64_t arpClockId;
    uint64_t arpSequenceIndex;
    uint64_t arpPulseIndex;
    uint64_t arpRejectedCallbacks;
    uint64_t droppedBlockEvents;
    uint64_t droppedTraceEvents;
    uint64_t releaseReserveOverflows;
    uint64_t panicRecoveryCount;
    uint32_t activeNoteCount;
} WKAudioEngineMetrics;

WKAudioCore* wk_core_create(const WKAudioFormat* format);
/// Shutdown contract: stop host callback delivery and producers first, call
/// wk_core_begin_stop(), wait until wk_core_active_callbacks() is zero, and
/// ensure no further calls can begin. Destroy then closes producer admission
/// and reclaims pending, active, and queued-retired instruments on this thread.
/// Destroying with an active callback is a lifecycle violation and terminates.
void wk_core_destroy(WKAudioCore* core);

bool wk_core_atomics_lock_free(const WKAudioCore* core);

/// Quiescent-only format preparation (`activeCallbacks == 0` required).
bool wk_core_prepare(WKAudioCore* core, const WKAudioFormat* format);

/// Generation-gated audio callback lifecycle.
uint64_t wk_core_begin_session(WKAudioCore* core);
void wk_core_begin_stop(WKAudioCore* core);
bool wk_core_enter_callback(WKAudioCore* core, uint64_t expectedGeneration);
void wk_core_leave_callback(WKAudioCore* core);
uint32_t wk_core_active_callbacks(const WKAudioCore* core);

/// Serialize MIDI enqueue into the core's control-side logical producer.
bool wk_core_enqueue_midi(WKAudioCore* core, const WKAudioMidiEvent* event);

/// Serialize ARP command enqueue into the core's control-side logical producer.
bool wk_core_enqueue_arp_command(WKAudioCore* core, const WKAudioArpCommand* command);

/// Pops a dispatched MIDI/arpeggiator event from the bounded RT trace ring (for verification/inspection).
bool wk_core_pop_dispatched_midi(WKAudioCore* core, WKAudioMidiEvent* outEvent);

/// Real-time safe atomic parameter updates.
void wk_core_set_mod_wheel(WKAudioCore* core, uint8_t value);
void wk_core_set_master_gain(WKAudioCore* core, float linearGain);

/// Single-consumer render entry point. frameCount must not exceed maxFramesPerSlice;
/// oversized requests are fully zeroed, rejected without consuming queued events,
/// and reported by lastFrameCount/xrunCount. No allocation/wait-free guarantee is implied.
void wk_core_render(
    WKAudioCore* core,
    const WKAudioRenderBuffer* output,
    uint64_t renderDurationNs,
    bool hostDiscontinuity);

/// Real-time safe metrics reset & seqlock snapshot read.
void wk_core_reset_metrics(WKAudioCore* core);
WKAudioEngineMetrics wk_core_get_metrics(const WKAudioCore* core);
bool wk_core_try_get_metrics(const WKAudioCore* core, WKAudioEngineMetrics* outMetrics, uint32_t maxAttempts);

#ifdef __cplusplus
}
#endif
