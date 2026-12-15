#pragma once

#include <stdbool.h>
#include <stddef.h>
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
    uint64_t appliedPatchEpoch;
    uint64_t droppedPatchUpdates;
    uint64_t droppedFadeUpdates;
    uint64_t coalescedFadeUpdates;
} WKAudioEngineMetrics;

#define WK_AUDIO_PATCH_ABI_VERSION 1U
#define WK_AUDIO_MAX_SLOTS         16U
#define WK_AUDIO_MAX_BUSES         8U
#define WK_AUDIO_MAX_EQ_BANDS      4U
#define WK_AUDIO_MAX_EXTRA_EQS     3U

typedef enum WKAudioPatchUpdateFlags {
    WK_PATCH_FLAG_NONE      = 0U,
    WK_PATCH_FLAG_LEVELS    = 1U << 0,
    WK_PATCH_FLAG_EFFECTS   = 1U << 1,
    WK_PATCH_FLAG_MIDI      = 1U << 2,
    WK_PATCH_FLAG_SOLO      = 1U << 3,
    WK_PATCH_FLAG_TRANSPOSE = 1U << 4,
    WK_PATCH_FLAG_MASTER    = 1U << 5
} WKAudioPatchUpdateFlags;

typedef enum WKAudioChannelEngineType {
    WK_ENGINE_SF2     = 0U,
    WK_ENGINE_SAMPLER = 1U,
    WK_ENGINE_AUV3    = 2U,
    WK_ENGINE_EMPTY   = 3U
} WKAudioChannelEngineType;

typedef struct WKAudioChannelMix {
    bool enabled;
    bool muted;
    double volume;
    double gain;
    double pan;
} WKAudioChannelMix;

typedef struct WKAudioBusMix {
    bool enabled;
    bool solo;
    double volume;
    double gain;
    double pan;
} WKAudioBusMix;

typedef struct WKAudioEQParams {
    bool enabled;
    double low;
    double mid;
    double high;
    double cutOff;
    double highPass;
} WKAudioEQParams;

typedef struct WKAudioEQBandParams {
    bool enabled;
    double frequency;
    double gainDb;
    double q;
} WKAudioEQBandParams;

typedef struct WKAudioChannelEQParams {
    bool enabled;
    uint8_t highPassSlope;
    uint8_t lowPassSlope;
    uint8_t parametricBandCount;
    WKAudioEQBandParams highPass;
    WKAudioEQBandParams lowShelf;
    WKAudioEQBandParams parametricBands[WK_AUDIO_MAX_EQ_BANDS];
    WKAudioEQBandParams highShelf;
    WKAudioEQBandParams lowPass;
    double outputGain;
} WKAudioChannelEQParams;

typedef struct WKAudioCompressorParams {
    bool enabled;
    double threshold;
    double ratio;
    double mix;
    double inputGain;
    double outputGain;
} WKAudioCompressorParams;

typedef struct WKAudioVintageCompressParams {
    bool enabled;
    bool autoGain;
    double threshold;
    double ratio;
    double attack;
    double release;
    double knee;
    double makeup;
    double mix;
    double color;
} WKAudioVintageCompressParams;

typedef struct WKAudioGainEffectParams {
    bool enabled;
    double gainDb;
} WKAudioGainEffectParams;

typedef struct WKAudioBitCrusherParams {
    bool enabled;
    uint8_t clipMode;
    int32_t resolution;
    int32_t downsampling;
    double drive;
    double clipLevel;
    double mix;
} WKAudioBitCrusherParams;

typedef struct WKAudioPitchShifterParams {
    bool enabled;
    uint8_t stereoLink;
    bool latencyComp;
    double semitones;
    double cents;
    double mix;
} WKAudioPitchShifterParams;

typedef struct WKAudioChorusParams {
    bool enabled;
    double rate;
    double depth;
    double dry;
    double wet;
} WKAudioChorusParams;

typedef struct WKAudioTremoloParams {
    bool enabled;
    uint8_t note;
    uint8_t shape;
    bool stereo;
    double depth;
    double mix;
} WKAudioTremoloParams;

typedef struct WKAudioPulseParams {
    bool enabled;
    bool sync;
    bool spinMode;
    bool invert;
    bool noise;
    uint8_t note;
    uint8_t waveform;
    uint8_t filterType;
    uint8_t noiseType;
    int32_t filterSlope;
    double amount;
    double rate;
    double phase;
    double spin;
    double offset;
    double shape;
    double width;
    double cutoff;
    double resonance;
    double noiseLevel;
    double noisePitch;
    double noisePan;
} WKAudioPulseParams;

typedef struct WKAudioEchoDelayParams {
    bool enabled;
    uint8_t note;
    double feedback;
    double color;
    double dry;
    double wet;
} WKAudioEchoDelayParams;

typedef struct WKAudioReverbParams {
    bool enabled;
    double loCut;
    double size;
    double reflectivity;
    double dry;
    double wet;
} WKAudioReverbParams;

typedef struct WKAudioBigReverbParams {
    bool enabled;
    uint8_t style;
    double size;
    double decay;
    double preDelay;
    double tone;
    double diffusion;
    double lowEnd;
    double loCut;
    double dry;
    double wet;
    double shimmerAmount;
    double shimmerRegeneration;
} WKAudioBigReverbParams;

typedef struct WKAudioShimmerVerbParams {
    bool enabled;
    double preDelay;
    double loCut;
    double shimmer;
    double dry;
    double wet;
} WKAudioShimmerVerbParams;

typedef struct WKAudioAmbientVerbParams {
    bool enabled;
    uint8_t style;
    double decay;
    double size;
    double preDelay;
    double modulation;
    double diffusion;
    double tone;
    double loCut;
    double dry;
    double wet;
} WKAudioAmbientVerbParams;

typedef struct WKAudioToneParams {
    WKAudioEQParams eq;
    WKAudioChannelEQParams channelEQ;
    uint8_t additionalChannelEQCount;
    WKAudioChannelEQParams additionalChannelEQs[WK_AUDIO_MAX_EXTRA_EQS];
    WKAudioCompressorParams compressor;
    WKAudioVintageCompressParams vintageCompress;
    WKAudioGainEffectParams gain;
    WKAudioBitCrusherParams bitCrusher;
    WKAudioPitchShifterParams pitchShifter;
    WKAudioChorusParams chorus;
    WKAudioTremoloParams tremolo;
    WKAudioPulseParams pulse;
    WKAudioEchoDelayParams echoDelay;
    WKAudioReverbParams reverb;
    WKAudioBigReverbParams bigReverb;
    WKAudioShimmerVerbParams shimmerVerb;
    WKAudioAmbientVerbParams ambientVerb;
} WKAudioToneParams;

typedef struct WKAudioMidiTransposerParams {
    bool enabled;
} WKAudioMidiTransposerParams;

typedef struct WKAudioSlotPatchState {
    uint8_t engineType;
    int8_t transpose;
    bool hasTranspose;
    bool hasArpeggiator;
    bool hasMidiTransposer;
    WKAudioChannelMix mix;
    WKAudioToneParams tone;
    WKAudioArpParams arpeggiator;
    WKAudioMidiTransposerParams midiTransposer;
} WKAudioSlotPatchState;

typedef struct WKAudioBusPatchState {
    int8_t transpose;
    bool hasTranspose;
    bool hasArpeggiator;
    bool hasMidiTransposer;
    WKAudioBusMix mix;
    WKAudioToneParams tone;
    WKAudioArpParams arpeggiator;
    WKAudioMidiTransposerParams midiTransposer;
} WKAudioBusPatchState;

typedef struct WKAudioPatchUpdate {
    uint32_t abiVersion;
    uint32_t updateFlags;
    uint16_t slotMask;
    uint8_t busMask;
    uint16_t soloSlotMask;
    int8_t globalTranspose;
    bool hasGlobalTranspose;
    double masterVolume;
    WKAudioSlotPatchState slots[WK_AUDIO_MAX_SLOTS];
    WKAudioBusPatchState buses[WK_AUDIO_MAX_BUSES];
} WKAudioPatchUpdate;

typedef struct WKAudioPatchSnapshot {
    uint32_t abiVersion;
    uint64_t patchEpoch;
    uint16_t soloSlotMask;
    int8_t globalTranspose;
    bool hasGlobalTranspose;
    double masterVolume;
    WKAudioSlotPatchState slots[WK_AUDIO_MAX_SLOTS];
    WKAudioBusPatchState buses[WK_AUDIO_MAX_BUSES];
} WKAudioPatchSnapshot;

/* Provisional SF2 memory-budget tiers (unverified until physical iPad Gate G-01). */
#define WK_SF2_BUDGET_DEFAULT_BYTES  (512ULL * 1024ULL * 1024ULL)
#define WK_SF2_BUDGET_STANDARD_BYTES (1024ULL * 1024ULL * 1024ULL)
#define WK_SF2_BUDGET_HIGH_BYTES     (2048ULL * 1024ULL * 1024ULL)

WKAudioCore* wk_core_create(const WKAudioFormat* format);
/// Creates a WKAudioCore owning one shared Sf2MemoryBudget and one SamplePool.
/// Returns NULL if sf2BudgetLimitBytes is zero or allocation fails.
WKAudioCore* wk_core_create_with_budget(const WKAudioFormat* format, uint64_t sf2BudgetLimitBytes);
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

/// Live-patch control-to-RT submission and wait-free 3-slot snapshot read.
bool wk_core_enqueue_patch_update(WKAudioCore* core, const WKAudioPatchUpdate* update, bool isFadeFrame);
bool wk_core_set_channel_mix(WKAudioCore* core, uint8_t slotIndex, const WKAudioChannelMix* mix);
bool wk_core_set_bus_mix(WKAudioCore* core, uint8_t busIndex, const WKAudioBusMix* mix);
bool wk_core_set_solo_slots(WKAudioCore* core, uint16_t soloSlotMask);
bool wk_core_set_transpose(
    WKAudioCore* core,
    int8_t globalTranspose,
    bool hasGlobalTranspose,
    const int8_t slotTranspose[WK_AUDIO_MAX_SLOTS],
    uint16_t slotTransposeMask,
    const int8_t busTranspose[WK_AUDIO_MAX_BUSES],
    uint8_t busTransposeMask);
bool wk_core_try_get_patch_snapshot(const WKAudioCore* core, WKAudioPatchSnapshot* outSnapshot);

/* M3-2B: Control-plane SF2 loading, retirement collection, eviction & metrics.
 * Never call these functions from the real-time audio render callback. */
typedef enum WKSf2Error {
    WK_SF2_OK                   = 0U,
    WK_SF2_ERR_INVALID_ARG      = 1U,
    WK_SF2_ERR_INVALID_SLOT     = 2U,
    WK_SF2_ERR_FILE_NOT_FOUND   = 3U,
    WK_SF2_ERR_INVALID_SF2      = 4U,
    WK_SF2_ERR_BUDGET_LIMIT     = 5U,
    WK_SF2_ERR_PRESET_NOT_FOUND = 6U,
    WK_SF2_ERR_QUEUE_FULL       = 7U,
    WK_SF2_ERR_SHUTDOWN         = 8U,
    WK_SF2_ERR_CLONE_FAILED     = 9U
} WKSf2Error;

typedef struct WKSf2RuntimeMetrics {
    uint64_t budgetLimitBytes;
    uint64_t budgetUsedBytes;
    uint64_t budgetPeakBytes;
    uint32_t samplePoolEntryCount;
    uint32_t activeVoiceCount;
} WKSf2RuntimeMetrics;

WKSf2Error wk_core_load_slot_sf2(
    WKAudioCore* core,
    uint8_t slotIndex,
    const char* utf8Path,
    int32_t bank,
    int32_t preset,
    int32_t maxVoices,
    uint16_t channelMask,
    int8_t transposeSemitones);

bool wk_core_clear_slot_instrument(WKAudioCore* core, uint8_t slotIndex);
bool wk_core_collect_retired(WKAudioCore* core);
size_t wk_core_evict_unused_samples(WKAudioCore* core);
bool wk_core_get_sf2_metrics(const WKAudioCore* core, WKSf2RuntimeMetrics* outMetrics);

#ifdef __cplusplus
}
#endif
