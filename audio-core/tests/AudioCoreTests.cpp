#include "inpraise_audio_core.h"
#include "AudioCore.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

#define REQUIRE(cond)                                                               \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            std::abort();                                                           \
        }                                                                           \
    } while (0)

struct InstrumentDestroyRecord {
    std::atomic<uint32_t>* count;
    std::thread::id* destroyedOn;
    std::mutex* mutex;
};

static void destroyInstrumentPayload(void* opaque) noexcept {
    auto* record = static_cast<InstrumentDestroyRecord*>(opaque);
    {
        const std::lock_guard<std::mutex> lock(*record->mutex);
        *record->destroyedOn = std::this_thread::get_id();
    }
    record->count->fetch_add(1U, std::memory_order_release);
    delete record;
}

static std::unique_ptr<inpraise::core::InstrumentBundle> makeInstrumentBundle(
    std::atomic<uint32_t>& destroyedCount,
    std::thread::id& destroyedOn,
    std::mutex& destroyMutex,
    size_t bytes = 4096U) {
    auto* record = new InstrumentDestroyRecord{&destroyedCount, &destroyedOn, &destroyMutex};
    auto bundle = inpraise::core::InstrumentBundle::create(record, bytes, destroyInstrumentPayload);
    REQUIRE(bundle != nullptr);
    return bundle;
}

static void testInstrumentBundleOwnershipFactory() {
    using inpraise::core::InstrumentBundle;
    std::atomic<uint32_t> destroyedCount{0U};
    std::thread::id destroyedOn{};
    std::mutex destroyMutex;

    auto empty = InstrumentBundle::create(nullptr, 0U, nullptr);
    REQUIRE(empty != nullptr);
    REQUIRE(empty->payload() == nullptr);
    empty.reset();
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 0U);

    auto* unmanaged = new InstrumentDestroyRecord{&destroyedCount, &destroyedOn, &destroyMutex};
    auto rejected = InstrumentBundle::create(unmanaged, sizeof(*unmanaged), nullptr);
    REQUIRE(rejected == nullptr);
    // Failed construction retains the raw payload with its caller.
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 0U);
    destroyInstrumentPayload(unmanaged);
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 1U);

    auto valid = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
    REQUIRE(valid->payload() != nullptr);
    REQUIRE(valid->accountedBytes() == 4096U);
    valid.reset();
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 2U);
}

static void testRetirementConsumersAreSerialized() {
    using inpraise::core::AudioCore;
    using inpraise::core::AudioFormatContract;
    std::atomic<uint32_t> destroyedCount{0U};
    std::atomic<uint32_t> collectedCount{0U};
    std::thread::id destroyedOn{};
    std::mutex destroyMutex;
    {
        AudioCore core(AudioFormatContract{48000.0, 2U, 16U});
        float left[16]{};
        float right[16]{};
        auto first = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
        auto second = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
        REQUIRE(core.publishInstrument(first));
        core.render(left, right, 16U, 48000.0, 100U, false, 0U);
        REQUIRE(core.publishInstrument(second));
        core.render(left, right, 16U, 48000.0, 100U, false, 16U);

        auto collector = [&]() {
            if (core.collectRetiredInstrument()) {
                collectedCount.fetch_add(1U, std::memory_order_relaxed);
            }
        };
        std::thread control0(collector);
        std::thread control1(collector);
        control0.join();
        control1.join();
        REQUIRE(collectedCount.load(std::memory_order_acquire) == 1U);
        REQUIRE(destroyedCount.load(std::memory_order_acquire) == 1U);
    }
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 2U);
}

static void testFormatValidationAndQuiescentPrepare() {
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(core != nullptr);
    REQUIRE(wk_core_atomics_lock_free(core));

    WKAudioFormat badRate{0.0, 2U, 512U};
    REQUIRE(!wk_core_prepare(core, &badRate));

    WKAudioFormat badChannels{48000.0, 1U, 512U};
    REQUIRE(!wk_core_prepare(core, &badChannels));

    WKAudioFormat good{44100.0, 2U, 256U};
    REQUIRE(wk_core_prepare(core, &good));

    // Active callback blocks prepare()
    uint64_t gen = wk_core_begin_session(core);
    REQUIRE(wk_core_enter_callback(core, gen));
    REQUIRE(!wk_core_prepare(core, &fmt));
    wk_core_leave_callback(core);
    wk_core_begin_stop(core);
    REQUIRE(wk_core_prepare(core, &fmt));

    wk_core_destroy(core);
}

static void testSessionGenerationGateAndActiveCallbacks() {
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);

    uint64_t gen1 = wk_core_begin_session(core);
    REQUIRE(wk_core_enter_callback(core, gen1));
    REQUIRE(wk_core_active_callbacks(core) == 1U);

    wk_core_begin_stop(core);
    REQUIRE(!wk_core_enter_callback(core, gen1));
    REQUIRE(wk_core_active_callbacks(core) == 1U);

    wk_core_leave_callback(core);
    REQUIRE(wk_core_active_callbacks(core) == 0U);

    wk_core_destroy(core);
}

static void testPreparedWorkspaceAndOversizedRenderRejection() {
    inpraise::core::AudioCore core(inpraise::core::AudioFormatContract{48000.0, 2U, 64U});
    REQUIRE(inpraise::core::AudioCore::renderWorkspaceBytes() ==
            sizeof(inpraise::core::TimedMidiEvent) * 4096U);
    REQUIRE(sizeof(core) >= inpraise::core::AudioCore::renderWorkspaceBytes());
    std::printf(
        "AudioCore fixed object: %zu bytes; ARP scheduler object: %zu bytes; render workspace: %zu bytes; TimedMidiEvent: %zu bytes.\n",
        sizeof(core),
        sizeof(core.arpSchedulerForTest()),
        inpraise::core::AudioCore::renderWorkspaceBytes(),
        sizeof(inpraise::core::TimedMidiEvent));

    inpraise::core::MidiWireEvent event{0x90U, 60U, 100U, 0U, 0U};
    REQUIRE(core.enqueueMidi(event));
    const uint64_t samplesBefore = core.transportForTest().transportSamples();
    std::vector<float> left(129U, 1.0f);
    std::vector<float> right(129U, -1.0f);
    core.render(left.data(), right.data(), 129U, 48000.0, 1234U, false, 0U);

    // Over-sized callback policy: zero every requested frame, consume no queued
    // input, advance no transport, and expose rejection through metrics.
    for (size_t i = 0; i < left.size(); ++i) {
        REQUIRE(left[i] == 0.0f);
        REQUIRE(right[i] == 0.0f);
    }
    const auto rejected = core.snapshot();
    REQUIRE(rejected.lastFrameCount == 129U);
    REQUIRE(rejected.callbackCount == 1ULL);
    REQUIRE(rejected.xrunCount == 1ULL);
    REQUIRE(rejected.rejectedOversizedRenderRequests == 1ULL);
    REQUIRE(rejected.queuedMidiEvents == 1ULL);
    REQUIRE(rejected.dispatchedMidiEvents == 0ULL);
    REQUIRE(core.transportForTest().transportSamples() == samplesBefore);

    // A valid render after rejection consumes the queued event normally.
    core.render(left.data(), right.data(), 64U, 48000.0, 100U, false, 0U);
    REQUIRE(core.snapshot().rejectedOversizedRenderRequests == 1ULL);
    REQUIRE(core.transportForTest().transportSamples() == 64ULL);
    inpraise::core::MidiWireEvent dispatched{};
    REQUIRE(core.popDispatchedMidi(dispatched));
    REQUIRE(dispatched.status == 0x90U && dispatched.data1 == 60U);
    REQUIRE(!core.popDispatchedMidi(dispatched));

    WKAudioFormat cFormat{48000.0, 2U, 64U};
    WKAudioCore* cCore = wk_core_create(&cFormat);
    REQUIRE(cCore != nullptr);
    std::vector<float> cLeft(65U, 2.0f);
    std::vector<float> cRight(65U, -2.0f);
    WKAudioRenderBuffer cBuffer{cLeft.data(), cRight.data(), 65U, 48000.0, 0U};
    wk_core_render(cCore, &cBuffer, 222U, false);
    const WKAudioEngineMetrics cMetrics = wk_core_get_metrics(cCore);
    REQUIRE(cMetrics.lastFrameCount == 65U);
    REQUIRE(cMetrics.xrunCount == 1ULL);
    for (size_t i = 0; i < cLeft.size(); ++i) {
        REQUIRE(cLeft[i] == 0.0f && cRight[i] == 0.0f);
    }
    wk_core_destroy(cCore);

    // prepare() remains quiescent-only and resets prepared workspace metrics.
    REQUIRE(core.prepare(inpraise::core::AudioFormatContract{44100.0, 2U, 32U}));
    REQUIRE(core.snapshot().rejectedOversizedRenderRequests == 0ULL);
}

static void testSerializedConcurrentMidiAndArpProducers() {
    inpraise::core::AudioCore core(inpraise::core::AudioFormatContract{48000.0, 2U, 64U});
    std::atomic<uint32_t> producersDone{0U};
    constexpr uint32_t kPerProducer = 400U;

    auto midiProducer = [&](uint8_t channel) {
        for (uint32_t i = 0; i < kPerProducer; ++i) {
            const inpraise::core::MidiWireEvent event{
                static_cast<uint8_t>(0x90U | channel),
                static_cast<uint8_t>(48U + (i % 24U)),
                static_cast<uint8_t>((i % 127U) + 1U),
                0U,
                0U};
            while (!core.enqueueMidi(event)) {
                std::this_thread::yield();
            }
        }
        producersDone.fetch_add(1U, std::memory_order_release);
    };
    auto arpProducer = [&]() {
        for (uint32_t i = 0; i < kPerProducer; ++i) {
            inpraise::core::ArpCommand command{};
            command.type = 9U; // SET_TRANSPORT_BPM; remains control-queue work.
            command.bpm = 100.0 + static_cast<double>(i % 80U);
            while (!core.enqueueArpCommand(command)) {
                std::this_thread::yield();
            }
        }
        producersDone.fetch_add(1U, std::memory_order_release);
    };

    std::thread midi0(midiProducer, 0U);
    std::thread midi1(midiProducer, 1U);
    std::thread arp0(arpProducer);
    std::thread arp1(arpProducer);

    float left[64]{};
    float right[64]{};
    uint64_t sampleTime = 0ULL;
    while (producersDone.load(std::memory_order_acquire) != 4U) {
        core.render(left, right, 64U, 48000.0, 100U, false, sampleTime);
        sampleTime += 64ULL;
    }
    midi0.join();
    midi1.join();
    arp0.join();
    arp1.join();
    for (uint32_t i = 0; i < 64U; ++i) {
        core.render(left, right, 64U, 48000.0, 100U, false, sampleTime);
        sampleTime += 64ULL;
    }

    uint32_t channelCounts[2]{};
    inpraise::core::MidiWireEvent event{};
    while (core.popDispatchedMidi(event)) {
        REQUIRE((event.status & 0xF0U) == 0x90U);
        const uint8_t channel = event.status & 0x0FU;
        REQUIRE(channel < 2U);
        REQUIRE(event.data2 == static_cast<uint8_t>((channelCounts[channel] % 127U) + 1U));
        ++channelCounts[channel];
    }
    REQUIRE(channelCounts[0] == kPerProducer);
    REQUIRE(channelCounts[1] == kPerProducer);
    REQUIRE(core.snapshot().dispatchedMidiEvents == 2ULL * kPerProducer);
}

static void testInstrumentPublicationRetirementAndLifecycle() {
    using inpraise::core::AudioCore;
    using inpraise::core::AudioFormatContract;

    std::atomic<uint32_t> destroyedCount{0U};
    std::thread::id destroyedOn{};
    std::mutex destroyMutex;
    AudioCore core(AudioFormatContract{48000.0, 2U, 16U});
    float left[17]{};
    float right[17]{};

    auto first = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
    auto second = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
    REQUIRE(first->accountedBytes() == 4096U);
    REQUIRE(core.publishInstrument(first));
    REQUIRE(!first);

    // Replacements apply one at each valid render-block boundary. Oversized
    // rejected callbacks do not consume a publication or retire the active one.
    core.render(left, right, 17U, 48000.0, 100U, false, 0U);
    REQUIRE(!core.collectRetiredInstrument());
    core.render(left, right, 16U, 48000.0, 100U, false, 0U);
    REQUIRE(!core.collectRetiredInstrument());
    std::unique_ptr<inpraise::core::InstrumentBundle> failedReplacement;
    REQUIRE(!core.publishInstrument(failedReplacement));
    REQUIRE(!core.collectRetiredInstrument());
    REQUIRE(core.publishInstrument(second));
    REQUIRE(!second);
    core.render(left, right, 16U, 48000.0, 100U, false, 0U);
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 0U);
    REQUIRE(core.collectRetiredInstrument());
    REQUIRE(destroyedCount.load(std::memory_order_acquire) == 1U);

    // Fill all four retirement slots. A further replacement is retained in
    // the publication queue until the control consumer dequeues a retired item.
    for (uint32_t i = 0U; i < 4U; ++i) {
        auto next = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
        REQUIRE(core.publishInstrument(next));
        std::thread renderThread([&]() { core.render(left, right, 16U, 48000.0, 100U, false, 0U); });
        renderThread.join();
    }
    auto deferred = makeInstrumentBundle(destroyedCount, destroyedOn, destroyMutex);
    REQUIRE(core.publishInstrument(deferred));
    std::thread saturatedRender([&]() { core.render(left, right, 16U, 48000.0, 100U, false, 0U); });
    saturatedRender.join();
    REQUIRE(deferred == nullptr);

    // Full retirement capacity forces the replacement to remain pending; the
    // worker-side dequeue makes room and the next block can safely swap it.
    REQUIRE(core.collectRetiredInstrument());
    std::thread resumedRender([&]() { core.render(left, right, 16U, 48000.0, 100U, false, 0U); });
    resumedRender.join();
    REQUIRE(core.collectRetiredInstrument());
    {
        const std::lock_guard<std::mutex> lock(destroyMutex);
        REQUIRE(destroyedOn != std::thread::id{});
        REQUIRE(destroyedOn != resumedRender.get_id());
    }

    // Stop/restart and quiescent prepare preserve the active resource and allow
    // a later replacement without clearing or freeing it on the render thread.
    const auto generation = core.beginSession();
    REQUIRE(core.enterCallback(generation));
    core.leaveCallback();
    core.beginStop();
    REQUIRE(core.prepare(AudioFormatContract{44100.0, 2U, 16U}));
    const auto restartedGeneration = core.beginSession();
    REQUIRE(core.enterCallback(restartedGeneration));
    core.leaveCallback();
    core.beginStop();

    // A full publication queue returns the candidate to its caller and does
    // not change the existing active bundle before a later accepted boundary.
    std::atomic<uint32_t> failureDestroyed{0U};
    std::thread::id failureDestroyedOn{};
    {
        uint32_t expectedDestroyed = 0U;
        AudioCore failureCore(AudioFormatContract{48000.0, 2U, 16U});
        float failureLeft[16]{};
        float failureRight[16]{};
        auto active = makeInstrumentBundle(failureDestroyed, failureDestroyedOn, destroyMutex);
        REQUIRE(failureCore.publishInstrument(active));
        failureCore.render(failureLeft, failureRight, 16U, 48000.0, 100U, false, 0U);
        for (uint32_t i = 0U; i < 4U; ++i) {
            auto pending = makeInstrumentBundle(failureDestroyed, failureDestroyedOn, destroyMutex);
            REQUIRE(failureCore.publishInstrument(pending));
        }
        auto rejected = makeInstrumentBundle(failureDestroyed, failureDestroyedOn, destroyMutex);
        REQUIRE(!failureCore.publishInstrument(rejected));
        REQUIRE(rejected != nullptr);
        REQUIRE(!failureCore.collectRetiredInstrument());
        failureCore.render(failureLeft, failureRight, 16U, 48000.0, 100U, false, 16U);
        REQUIRE(failureCore.collectRetiredInstrument());
        rejected.reset();
        expectedDestroyed = 2U;
        REQUIRE(failureDestroyed.load(std::memory_order_acquire) == expectedDestroyed);
    }
    REQUIRE(failureDestroyed.load(std::memory_order_acquire) == 6U);

    // Shutdown closes producer/session admission, rejects new callbacks and
    // producers, and reclaims pending, active, and queued-retired bundles only
    // after active callbacks have left. Destruction callbacks run here on the
    // control thread, never inside render().
    std::atomic<uint32_t> shutdownDestroyed{0U};
    std::thread::id shutdownDestroyedOn{};
    {
        AudioCore shutdownCore(AudioFormatContract{48000.0, 2U, 16U});
        auto first = makeInstrumentBundle(shutdownDestroyed, shutdownDestroyedOn, destroyMutex);
        auto second = makeInstrumentBundle(shutdownDestroyed, shutdownDestroyedOn, destroyMutex);
        auto pending = makeInstrumentBundle(shutdownDestroyed, shutdownDestroyedOn, destroyMutex);
        REQUIRE(shutdownCore.publishInstrument(first));
        REQUIRE(shutdownCore.publishInstrument(pending));
        float shutdownLeft[16]{};
        float shutdownRight[16]{};
        shutdownCore.render(shutdownLeft, shutdownRight, 16U, 48000.0, 100U, false, 0U);
        REQUIRE(shutdownCore.publishInstrument(second));
        shutdownCore.render(shutdownLeft, shutdownRight, 16U, 48000.0, 100U, false, 16U);
        const uint64_t generation = shutdownCore.beginSession();
        REQUIRE(generation != 0ULL);
        REQUIRE(shutdownCore.enterCallback(generation));
        REQUIRE(!shutdownCore.shutdown());
        REQUIRE(shutdownDestroyed.load(std::memory_order_acquire) == 0U);
        shutdownCore.leaveCallback();
        REQUIRE(shutdownCore.shutdown());
        REQUIRE(shutdownDestroyed.load(std::memory_order_acquire) == 3U);
        REQUIRE(shutdownCore.beginSession() == 0ULL);
        REQUIRE(!shutdownCore.prepare(AudioFormatContract{48000.0, 2U, 16U}));
        REQUIRE(!shutdownCore.enqueueMidi(inpraise::core::MidiWireEvent{}));
        REQUIRE(!shutdownCore.enqueueArpCommand(inpraise::core::ArpCommand{}));
        auto late = makeInstrumentBundle(shutdownDestroyed, shutdownDestroyedOn, destroyMutex);
        REQUIRE(!shutdownCore.publishInstrument(late));
        REQUIRE(late != nullptr);
        late.reset();
        REQUIRE(shutdownDestroyed.load(std::memory_order_acquire) == 4U);
        REQUIRE(!shutdownCore.enterCallback(generation));
        for (uint32_t i = 0U; i < 16U; ++i) {
            shutdownLeft[i] = 1.0f;
            shutdownRight[i] = -1.0f;
        }
        shutdownCore.render(shutdownLeft, shutdownRight, 16U, 48000.0, 100U, false, 32U);
        for (uint32_t i = 0U; i < 16U; ++i) {
            REQUIRE(shutdownLeft[i] == 0.0f);
            REQUIRE(shutdownRight[i] == 0.0f);
        }
        REQUIRE(shutdownDestroyed.load(std::memory_order_acquire) == 4U);
    }
    REQUIRE(shutdownDestroyed.load(std::memory_order_acquire) == 4U);

    // Repeated replace/retire/unload cycles release every payload exactly once.
    std::atomic<uint32_t> churnDestroyed{0U};
    std::thread::id churnDestroyedOn{};
    {
        AudioCore churnCore(AudioFormatContract{48000.0, 2U, 16U});
        for (uint32_t i = 0U; i < 128U; ++i) {
            auto bundle = makeInstrumentBundle(churnDestroyed, churnDestroyedOn, destroyMutex);
            REQUIRE(churnCore.publishInstrument(bundle));
            churnCore.render(left, right, 16U, 48000.0, 100U, false, i * 16U);
            if (i > 0U) {
                REQUIRE(churnCore.collectRetiredInstrument());
            }
        }
        REQUIRE(churnDestroyed.load(std::memory_order_acquire) == 127U);
    }
    REQUIRE(churnDestroyed.load(std::memory_order_acquire) == 128U);

    std::atomic<uint32_t> concurrentDestroyed{0U};
    std::thread::id concurrentDestroyedOn{};
    {
        AudioCore concurrentCore(AudioFormatContract{48000.0, 2U, 16U});
        std::atomic<uint64_t> renderCalls{0U};
        std::atomic<bool> stopRenderer{false};
        std::thread renderer([&]() {
            float renderLeft[16]{};
            float renderRight[16]{};
            uint64_t frame = 0U;
            while (!stopRenderer.load(std::memory_order_acquire)) {
                concurrentCore.render(renderLeft, renderRight, 16U, 48000.0, 100U, false, frame);
                frame += 16U;
                renderCalls.fetch_add(1U, std::memory_order_release);
            }
        });
        constexpr uint32_t kConcurrentReplacements = 500U;
        for (uint32_t i = 0U; i < kConcurrentReplacements; ++i) {
            auto bundle = makeInstrumentBundle(concurrentDestroyed, concurrentDestroyedOn, destroyMutex);
            while (!concurrentCore.publishInstrument(bundle)) {
                (void)concurrentCore.collectRetiredInstrument();
                std::this_thread::yield();
            }
            const uint64_t observedCalls = renderCalls.load(std::memory_order_acquire);
            while (renderCalls.load(std::memory_order_acquire) == observedCalls) {
                std::this_thread::yield();
            }
            (void)concurrentCore.collectRetiredInstrument();
        }
        stopRenderer.store(true, std::memory_order_release);
        renderer.join();
        while (concurrentCore.collectRetiredInstrument()) {}
        // An in-flight render() that already passed applyInstrumentPublicationAtBlockBoundary()
        // can satisfy the renderCalls increment above before adopting the newest published bundle.
        // Flush any remaining pending publications on the quiescent control thread (bounded).
        float drainLeft[16]{};
        float drainRight[16]{};
        uint64_t drainFrame = 0U;
        for (uint32_t step = 0U; step < kConcurrentReplacements; ++step) {
            if (concurrentDestroyed.load(std::memory_order_acquire) == kConcurrentReplacements - 1U) {
                break;
            }
            concurrentCore.render(drainLeft, drainRight, 16U, 48000.0, 100U, false, drainFrame);
            drainFrame += 16U;
            while (concurrentCore.collectRetiredInstrument()) {}
        }
        REQUIRE(concurrentDestroyed.load(std::memory_order_acquire) == kConcurrentReplacements - 1U);
    }
    REQUIRE(concurrentDestroyed.load(std::memory_order_acquire) == 500U);
}

static void testMidiRingOrderingOverflowAndRenderMetrics() {
    WKAudioFormat fmt{48000.0, 2U, 128U};
    WKAudioCore* core = wk_core_create(&fmt);
    uint64_t gen = wk_core_begin_session(core);
    REQUIRE(wk_core_enter_callback(core, gen));

    // Enqueue 1025 events into 1024-capacity SPSC ring -> 1024 succeed, 1 dropped
    for (int i = 0; i < 1025; ++i) {
        WKAudioMidiEvent ev{0xB0U, 1U, static_cast<uint8_t>(i & 0x7FU), 0U};
        bool ok = wk_core_enqueue_midi(core, &ev);
        if (i < 1024) {
            REQUIRE(ok);
        } else {
            REQUIRE(!ok);
        }
    }

    // Last accepted event was index 1023 -> 1023 & 0x7F == 127
    std::vector<float> left(128U, 1.0f);
    std::vector<float> right(128U, -1.0f);
    WKAudioRenderBuffer buf{left.data(), right.data(), 128U, 48000.0, 0ULL};
    wk_core_render(core, &buf, 25000ULL, true);

    for (size_t i = 0; i < left.size(); ++i) {
        REQUIRE(left[i] == 0.0f);
        REQUIRE(right[i] == 0.0f);
    }

    WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.callbackCount == 1ULL);
    REQUIRE(m.xrunCount == 1ULL);
    REQUIRE(m.droppedMidiEvents == 1ULL);
    REQUIRE(m.currentModWheel == 127U);
    REQUIRE(m.lastRenderNs == 25000ULL);

    wk_core_reset_metrics(core);
    wk_core_render(core, &buf, 10000ULL, false);
    WKAudioEngineMetrics m2 = wk_core_get_metrics(core);
    REQUIRE(m2.callbackCount == 1ULL);
    REQUIRE(m2.xrunCount == 0ULL);

    wk_core_leave_callback(core);
    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testConcurrentRenderAndMetricsSeqlock() {
    WKAudioFormat fmt{48000.0, 2U, 64U};
    WKAudioCore* core = wk_core_create(&fmt);
    uint64_t gen = wk_core_begin_session(core);

    std::atomic<bool> stop{false};
    std::thread reader([&]() {
        uint64_t prevCount = 0;
        while (!stop.load(std::memory_order_acquire)) {
            WKAudioEngineMetrics m = wk_core_get_metrics(core);
            REQUIRE(m.callbackCount >= prevCount);
            prevCount = m.callbackCount;
        }
    });

    std::vector<float> left(64U, 0.0f);
    std::vector<float> right(64U, 0.0f);
    WKAudioRenderBuffer buf{left.data(), right.data(), 64U, 48000.0, 0ULL};

    for (uint64_t i = 0; i < 2000ULL; ++i) {
        REQUIRE(wk_core_enter_callback(core, gen));
        wk_core_render(core, &buf, 5000ULL + (i % 100ULL), false);
        wk_core_leave_callback(core);
    }

    stop.store(true, std::memory_order_release);
    reader.join();

    WKAudioEngineMetrics finalMetrics = wk_core_get_metrics(core);
    REQUIRE(finalMetrics.callbackCount == 2000ULL);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testMultipleReadersHighIterationAndTrySnapshotInvariant() {
    WKAudioFormat fmt{48000.0, 2U, 64U};
    WKAudioCore* core = wk_core_create(&fmt);
    uint64_t gen = wk_core_begin_session(core);

    std::atomic<bool> stop{false};
    std::vector<std::thread> readers;
    for (int t = 0; t < 4; ++t) {
        readers.emplace_back([&, t]() {
            uint64_t prevCount = 0;
            while (!stop.load(std::memory_order_acquire)) {
                WKAudioEngineMetrics m = wk_core_get_metrics(core);
                REQUIRE(m.callbackCount >= prevCount);
                if (m.callbackCount > 0ULL) {
                    REQUIRE(m.sampleRate == 48000.0);
                    REQUIRE(m.channelCount == 2U);
                    REQUIRE(m.lastFrameCount == 64U);
                    REQUIRE(m.lastRenderNs == 1000ULL + m.callbackCount);
                    REQUIRE(m.xrunCount == m.callbackCount / 10ULL);
                }
                prevCount = m.callbackCount;

                // Bounded trySnapshot must never clobber sentinel on false
                if ((t & 1) == 0) {
                    WKAudioEngineMetrics sentinel{};
                    sentinel.callbackCount = 999999ULL;
                    sentinel.sampleRate = 12345.0;
                    if (!wk_core_try_get_metrics(core, &sentinel, 1U)) {
                        REQUIRE(sentinel.callbackCount == 999999ULL);
                        REQUIRE(sentinel.sampleRate == 12345.0);
                    } else if (sentinel.callbackCount > 0ULL) {
                        REQUIRE(sentinel.lastRenderNs == 1000ULL + sentinel.callbackCount);
                    }
                }
            }
        });
    }

    std::vector<float> left(64U, 0.0f);
    std::vector<float> right(64U, 0.0f);
    WKAudioRenderBuffer buf{left.data(), right.data(), 64U, 48000.0, 0ULL};

    for (uint64_t i = 1ULL; i <= 10000ULL; ++i) {
        REQUIRE(wk_core_enter_callback(core, gen));
        const bool disc = (i % 10ULL) == 0ULL;
        wk_core_render(core, &buf, 1000ULL + i, disc);
        wk_core_leave_callback(core);
    }

    stop.store(true, std::memory_order_release);
    for (auto& r : readers) {
        r.join();
    }

    WKAudioEngineMetrics finalMetrics = wk_core_get_metrics(core);
    REQUIRE(finalMetrics.callbackCount == 10000ULL);
    REQUIRE(finalMetrics.xrunCount == 1000ULL);
    REQUIRE(finalMetrics.lastRenderNs == 11000ULL);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testConcurrentResetWithReadersAndWriter() {
    WKAudioFormat fmt{48000.0, 2U, 64U};
    WKAudioCore* core = wk_core_create(&fmt);
    uint64_t gen = wk_core_begin_session(core);

    std::atomic<bool> stop{false};
    std::vector<std::thread> readers;
    for (int t = 0; t < 3; ++t) {
        readers.emplace_back([&]() {
            uint64_t prevEpoch = 0;
            uint64_t prevCount = 0;
            while (!stop.load(std::memory_order_acquire)) {
                WKAudioEngineMetrics m = wk_core_get_metrics(core);
                REQUIRE(m.appliedResetEpoch >= prevEpoch);
                if (m.appliedResetEpoch == prevEpoch) {
                    REQUIRE(m.callbackCount >= prevCount);
                } else {
                    REQUIRE(m.callbackCount >= 1ULL);
                }
                REQUIRE(m.xrunCount <= m.callbackCount);
                prevEpoch = m.appliedResetEpoch;
                prevCount = m.callbackCount;
            }
        });
    }

    std::vector<float> left(64U, 0.0f);
    std::vector<float> right(64U, 0.0f);
    WKAudioRenderBuffer buf{left.data(), right.data(), 64U, 48000.0, 0ULL};

    for (uint64_t i = 1ULL; i <= 4000ULL; ++i) {
        if ((i % 400ULL) == 0ULL) {
            wk_core_reset_metrics(core);
        }
        REQUIRE(wk_core_enter_callback(core, gen));
        wk_core_render(core, &buf, 2000ULL, (i % 5ULL) == 0ULL);
        wk_core_leave_callback(core);
    }

    stop.store(true, std::memory_order_release);
    for (auto& r : readers) {
        r.join();
    }

    WKAudioEngineMetrics end = wk_core_get_metrics(core);
    REQUIRE(end.appliedResetEpoch == 10ULL);
    REQUIRE(end.callbackCount == 1ULL); // iteration 4000 triggered reset #10 and rendered 1 frame

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static WKAudioArpParams makeDefaultArpParams() {
    WKAudioArpParams p{};
    p.enabled = true;
    p.direction = WK_ARP_DIR_UP;
    p.rate = WK_ARP_RATE_SIXTEENTH;
    p.octaves = 1;
    p.variation = 1;
    p.gate = 78.0;
    p.swing = 0.0;
    p.latch = false;
    const int32_t defaults[8] = {100, 80, 90, 75, 100, 80, 90, 75};
    for (int i = 0; i < 8; ++i) p.velocitySteps[i] = defaults[i];
    p.velocityStepCount = 8;
    p.patternLength = 8;
    p.continuous = false;
    p.channel = 0;
    return p;
}

static void testTransportClockProgressionDiscontinuitiesInvalidSampleTimeAndLongRunDrift() {
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(wk_core_prepare(core, &fmt));
    uint64_t gen1 = wk_core_begin_session(core);

    std::vector<float> left(512, 0.0f);
    std::vector<float> right(512, 0.0f);

    // 1. Initial sample-time acquisition + consecutive blocks
    REQUIRE(wk_core_enter_callback(core, gen1));
    WKAudioRenderBuffer b1{left.data(), right.data(), 512U, 48000.0, 1000ULL};
    wk_core_render(core, &b1, 1000ULL, false);
    wk_core_leave_callback(core);

    REQUIRE(wk_core_enter_callback(core, gen1));
    WKAudioRenderBuffer b2{left.data(), right.data(), 512U, 48000.0, 1512ULL};
    wk_core_render(core, &b2, 1000ULL, false);
    wk_core_leave_callback(core);

    WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.transportSamples == 1024ULL);
    REQUIRE(m.transportDiscontinuities == 0ULL);
    // 1024 samples at 48kHz, 120 BPM = 2 * 1024 / 48000 beats = 0.0426666...
    REQUIRE(std::fabs(m.currentBeat - (1024.0 * 120.0 / (60.0 * 48000.0))) < 1e-9);

    // 2. Tempo change without phase reset
    double beatBeforeTempoChange = m.currentBeat;
    WKAudioArpCommand bpmCmd{};
    bpmCmd.type = WK_ARP_CMD_SET_TRANSPORT_BPM;
    bpmCmd.bpm = 150.0;
    REQUIRE(wk_core_enqueue_arp_command(core, &bpmCmd));

    REQUIRE(wk_core_enter_callback(core, gen1));
    WKAudioRenderBuffer b3{left.data(), right.data(), 512U, 48000.0, 2024ULL};
    wk_core_render(core, &b3, 1000ULL, false);
    wk_core_leave_callback(core);

    m = wk_core_get_metrics(core);
    REQUIRE(std::fabs(m.currentBpm - 150.0) < 1e-9);
    double expectedDelta = (512.0 * 150.0) / (60.0 * 48000.0);
    REQUIRE(std::fabs(m.currentBeat - (beatBeforeTempoChange + expectedDelta)) < 1e-9);

    // 3. Sample-time discontinuity & invalid sampleTime
    REQUIRE(wk_core_enter_callback(core, gen1));
    WKAudioRenderBuffer bJump{left.data(), right.data(), 512U, 48000.0, 9999ULL};
    wk_core_render(core, &bJump, 1000ULL, false);
    wk_core_leave_callback(core);
    m = wk_core_get_metrics(core);
    REQUIRE(m.transportDiscontinuities == 1ULL);

    REQUIRE(wk_core_enter_callback(core, gen1));
    WKAudioRenderBuffer bInvalid{left.data(), right.data(), 512U, 48000.0, WK_AUDIO_INVALID_SAMPLE_TIME};
    wk_core_render(core, &bInvalid, 1000ULL, false);
    wk_core_leave_callback(core);
    m = wk_core_get_metrics(core);
    REQUIRE(m.transportSamples == 2560ULL);
    REQUIRE(m.transportDiscontinuities == 1ULL); // invalid sampleTime alone doesn't trigger discontinuity

    // 4. Stop/restart resets timeline anchor & long-run drift check (10,000 blocks)
    wk_core_begin_stop(core);
    uint64_t gen2 = wk_core_begin_session(core);
    REQUIRE(gen2 != gen1);
    bpmCmd.bpm = 120.0;
    REQUIRE(wk_core_enqueue_arp_command(core, &bpmCmd));

    for (uint64_t i = 0; i < 10000ULL; ++i) {
        REQUIRE(wk_core_enter_callback(core, gen2));
        WKAudioRenderBuffer bi{left.data(), right.data(), 512U, 48000.0, i * 512ULL};
        wk_core_render(core, &bi, 1000ULL, false);
        wk_core_leave_callback(core);
    }
    m = wk_core_get_metrics(core);
    double expectedLongBeat = (10000.0 * 512.0 * 120.0) / (60.0 * 48000.0);
    REQUIRE(m.transportSamples == 10000ULL * 512ULL);
    REQUIRE(std::fabs(m.currentBeat - expectedLongBeat) < 1e-6);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testSampleOffsetMidiOrderingInvalidOffsetsAndOverflow() {
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(wk_core_prepare(core, &fmt));
    uint64_t gen = wk_core_begin_session(core);

    // Enqueue out-of-order sampleOffsets, same-offset tie-break, boundary 0 and 511, and invalid 999
    WKAudioMidiEvent eLate{0x90U, 64U, 100U, 511U};
    WKAudioMidiEvent eInvalid{0xB0U, 1U, 77U, 999U}; // clamps to 511 after eLate
    WKAudioMidiEvent eMid1{0x90U, 60U, 90U, 128U};
    WKAudioMidiEvent eMid2{0xB0U, 1U, 55U, 128U};
    WKAudioMidiEvent eStart{0x90U, 58U, 80U, 0U};

    REQUIRE(wk_core_enqueue_midi(core, &eLate));
    REQUIRE(wk_core_enqueue_midi(core, &eInvalid));
    REQUIRE(wk_core_enqueue_midi(core, &eMid1));
    REQUIRE(wk_core_enqueue_midi(core, &eMid2));
    REQUIRE(wk_core_enqueue_midi(core, &eStart));

    std::vector<float> left(512, 0.0f);
    std::vector<float> right(512, 0.0f);
    REQUIRE(wk_core_enter_callback(core, gen));
    WKAudioRenderBuffer buf{left.data(), right.data(), 512U, 48000.0, 0ULL};
    wk_core_render(core, &buf, 1000ULL, false);
    wk_core_leave_callback(core);

    WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.invalidMidiOffsets == 1ULL);
    REQUIRE(m.currentModWheel == 77U); // eInvalid at clamped 511 ran after eMid2 at 128

    WKAudioMidiEvent out[5]{};
    for (int i = 0; i < 5; ++i) {
        REQUIRE(wk_core_pop_dispatched_midi(core, &out[i]));
    }
    REQUIRE(out[0].sampleOffset == 0U && out[0].data1 == 58U);
    REQUIRE(out[1].sampleOffset == 128U && out[1].data1 == 60U);
    REQUIRE(out[2].sampleOffset == 128U && out[2].data1 == 1U && out[2].data2 == 55U);
    REQUIRE(out[3].sampleOffset == 511U && out[3].data1 == 64U);
    REQUIRE(out[4].sampleOffset == 511U && out[4].data1 == 1U && out[4].data2 == 77U);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testAudioThreadArpDirectionsRatesContinuousRestartAndPanic() {
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(wk_core_prepare(core, &fmt));
    uint64_t gen = wk_core_begin_session(core);

    WKAudioArpCommand cmd{};
    cmd.type = WK_ARP_CMD_UPDATE_PARAMS;
    cmd.params = makeDefaultArpParams();
    cmd.params.direction = WK_ARP_DIR_UP_DOWN;
    cmd.params.rate = WK_ARP_RATE_SIXTEENTH; // 0.25 beats = 6000 samples at 120 BPM, 48kHz
    cmd.params.velocityStepCount = 0;        // use note velocity
    REQUIRE(wk_core_enqueue_arp_command(core, &cmd));

    // Hold C4 (60), E4 (64), G4 (67) -> UpDown sequence: 60, 64, 67, 64
    const uint8_t notes[3] = {67U, 60U, 64U};
    for (uint8_t n : notes) {
        WKAudioArpCommand nCmd{};
        nCmd.type = WK_ARP_CMD_NOTE_ON;
        nCmd.sourceId = 1;
        nCmd.channel = 0;
        nCmd.note = n;
        nCmd.velocity = 100U;
        REQUIRE(wk_core_enqueue_arp_command(core, &nCmd));
    }

    // Render 24,000 samples (48 blocks of 500 samples = 1.0 beat) -> fires at 0.25, 0.50, 0.75 (samples 6000, 12000, 18000)
    std::vector<float> left(500, 0.0f);
    std::vector<float> right(500, 0.0f);
    std::vector<uint8_t> noteOns;
    for (uint64_t b = 0; b < 48ULL; ++b) {
        REQUIRE(wk_core_enter_callback(core, gen));
        WKAudioRenderBuffer buf{left.data(), right.data(), 500U, 48000.0, b * 500ULL};
        wk_core_render(core, &buf, 1000ULL, false);
        wk_core_leave_callback(core);
        WKAudioMidiEvent ev{};
        while (wk_core_pop_dispatched_midi(core, &ev)) {
            if ((ev.status & 0xF0U) == 0x90U) {
                noteOns.push_back(ev.data1);
            }
        }
    }
    // At 0.25 -> 60, 0.50 -> 64, 0.75 -> 67 (and 1.00 is next block!)
    REQUIRE(noteOns.size() == 3U);
    REQUIRE(noteOns[0] == 60U && noteOns[1] == 64U && noteOns[2] == 67U);

    // Enable continuous mode, release all notes, verify empty-note tick advances counters and releases pulse
    cmd.params.continuous = true;
    cmd.params.patternLength = 20; // clamps to 16
    REQUIRE(wk_core_enqueue_arp_command(core, &cmd));
    for (uint8_t n : notes) {
        WKAudioArpCommand offCmd{};
        offCmd.type = WK_ARP_CMD_NOTE_OFF;
        offCmd.sourceId = 1;
        offCmd.channel = 0;
        offCmd.note = n;
        REQUIRE(wk_core_enqueue_arp_command(core, &offCmd));
    }
    // Render 12 more blocks (6000 samples) to cross beat 1.00 while empty
    for (uint64_t b = 48ULL; b < 60ULL; ++b) {
        REQUIRE(wk_core_enter_callback(core, gen));
        WKAudioRenderBuffer buf{left.data(), right.data(), 500U, 48000.0, b * 500ULL};
        wk_core_render(core, &buf, 1000ULL, false);
        wk_core_leave_callback(core);
    }
    WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.arpSequenceIndex == 4ULL); // advanced on empty continuous tick!
    REQUIRE(m.arpPulseIndex == 4ULL);

    // Panic emits All Notes Off (CC 123)
    WKAudioArpCommand panicCmd{};
    panicCmd.type = WK_ARP_CMD_PANIC;
    REQUIRE(wk_core_enqueue_arp_command(core, &panicCmd));
    REQUIRE(wk_core_enter_callback(core, gen));
    WKAudioRenderBuffer bPanic{left.data(), right.data(), 500U, 48000.0, 60ULL * 500ULL};
    wk_core_render(core, &bPanic, 1000ULL, false);
    wk_core_leave_callback(core);
    bool sawAllNotesOff = false;
    WKAudioMidiEvent ev{};
    while (wk_core_pop_dispatched_midi(core, &ev)) {
        if ((ev.status & 0xF0U) == 0xB0U && ev.data1 == 123U) {
            sawAllNotesOff = true;
        }
    }
    REQUIRE(sawAllNotesOff);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testStaleArpGuardsAllRatesAndCommandQueueOverflow() {
    inpraise::core::AudioCore core(inpraise::core::AudioFormatContract{48000.0, 2U, 512U});
    REQUIRE(core.prepare(inpraise::core::AudioFormatContract{48000.0, 2U, 512U}));

    // Verify all 8 rate fractions
    using Sched = inpraise::core::AudioThreadArpScheduler;
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_QUARTER) == 1000000000000ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_EIGHTH_DOTTED) == 750000000000ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_EIGHTH) == 500000000000ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_EIGHTH_TRIPLET) == 333333333333ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_SIXTEENTH_DOTTED) == 375000000000ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_SIXTEENTH) == 250000000000ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_SIXTEENTH_TRIPLET) == 166666666667ULL);
    REQUIRE(Sched::ratePicobeats(WK_ARP_RATE_THIRTY_SECOND) == 125000000000ULL);

    // Stale runtime, clockId, gridEpoch rejection
    std::array<inpraise::core::TimedMidiEvent, 16> normalBuf{};
    std::array<inpraise::core::TimedMidiEvent, 16> releaseBuf{};
    inpraise::core::BlockEventCollector collector{normalBuf.data(), 0U, normalBuf.size(), releaseBuf.data(), 0U, releaseBuf.size(), 0ULL, 0ULL, 0U};
    uint64_t seq = 0ULL;
    auto& sched = core.arpSchedulerForTest();
    inpraise::core::ArpCommand nCmd{};
    nCmd.type = WK_ARP_CMD_NOTE_ON;
    nCmd.sourceId = 1;
    nCmd.note = 60U;
    nCmd.velocity = 100U;
    sched.applyCommand(nCmd, 0ULL, collector, seq);
    REQUIRE(sched.isClockActive());
    REQUIRE(!sched.handleScheduledTick(999ULL, sched.clockId(), sched.gridEpoch(), 250000000000ULL, 0U, collector, seq));
    REQUIRE(!sched.handleScheduledTick(sched.runtimeId(), sched.clockId() + 99ULL, sched.gridEpoch(), 250000000000ULL, 0U, collector, seq));
    REQUIRE(!sched.handleScheduledTick(sched.runtimeId(), sched.clockId(), sched.gridEpoch() + 1, 250000000000ULL, 0U, collector, seq));
    REQUIRE(sched.rejectedCallbacks() == 3ULL);

    // Bounded SpscRing<ArpCommand, 512> overflow (> 512 commands)
    inpraise::core::ArpCommand gridCmd{};
    gridCmd.type = WK_ARP_CMD_UPDATE_GRID;
    uint32_t accepted = 0U;
    uint32_t dropped = 0U;
    for (int i = 0; i < 600; ++i) {
        gridCmd.gridEpoch = i;
        if (core.enqueueArpCommand(gridCmd)) {
            ++accepted;
        } else {
            ++dropped;
        }
    }
    REQUIRE(accepted == 512U);
    REQUIRE(dropped == 88U);

    uint64_t gen = core.beginSession();
    REQUIRE(core.enterCallback(gen));
    std::vector<float> left(256, 0.0f);
    std::vector<float> right(256, 0.0f);
    core.render(left.data(), right.data(), 256U, 48000.0, 1000ULL, false, 0ULL);
    core.leaveCallback();
    auto snap = core.snapshot();
    REQUIRE(snap.droppedArpCommands == 88ULL);
    REQUIRE(core.enqueueArpCommand(gridCmd)); // recovered after drain
}

static void testKotlinXorWowRandomGoldenVectorsAndRandomArpParity() {
    using Sched = inpraise::core::AudioThreadArpScheduler;
    struct Vector {
        uint32_t s1;
        uint32_t s2;
        uint32_t bits[4];
        size_t pow2[4];
        size_t nonPow2[4];
    };
    const Vector vectors[4] = {
        {0x0U, 0x0U, {0x8cb4c22cU, 0x53feae50U, 0xd94e97b3U, 0xa94e6b1eU}, {4U, 2U, 6U, 5U}, {2U, 1U, 0U, 3U}},
        {0x75bcd15U, 0x3ade68b1U, {0x30f4c7a6U, 0x44f3a4fdU, 0x478a0f0aU, 0xd99f058eU}, {1U, 2U, 2U, 6U}, {0U, 3U, 2U, 2U}},
        {0x80000001U, 0xffffffffU, {0x8d1ef4b9U, 0x3f0f3ad7U, 0x7627f8d0U, 0x6a96c3c4U}, {4U, 1U, 3U, 3U}, {5U, 0U, 5U, 5U}},
        {0xffffffd6U, 0xfffffc19U, {0x5a18db33U, 0xce4b9846U, 0x4e7cf9dbU, 0xb14920dcU}, {2U, 6U, 2U, 5U}, {0U, 6U, 0U, 3U}},
    };

    for (const auto& v : vectors) {
        uint32_t gotBits[4]{};
        size_t gotPow2[4]{};
        size_t gotNonPow2[4]{};
        Sched::kotlinXorWowSequence(v.s1, v.s2, 8U, gotBits, gotPow2, 4U);
        Sched::kotlinXorWowSequence(v.s1, v.s2, 7U, nullptr, gotNonPow2, 4U);
        for (size_t i = 0; i < 4U; ++i) {
            REQUIRE(gotBits[i] == v.bits[i]);
            REQUIRE(gotPow2[i] == v.pow2[i]);
            REQUIRE(gotNonPow2[i] == v.nonPow2[i]);
        }
    }

    // Verify Random arp with arpBus="busA" (hash=3035585), gridEpoch=7, stepBeat=0.25 matches KotlinXorWowRandom(0x59be9f4, 0x3fd00000)
    size_t expectedIdx = 0U;
    Sched::kotlinXorWowSequence(0x59be9f4U, 0x3fd00000U, 3U, nullptr, &expectedIdx, 1U);

    inpraise::core::AudioCore core(inpraise::core::AudioFormatContract{48000.0, 2U, 512U});
    REQUIRE(core.prepare(inpraise::core::AudioFormatContract{48000.0, 2U, 512U}));
    uint64_t gen = core.beginSession();
    REQUIRE(gen > 0ULL);

    inpraise::core::ArpCommand pCmd{};
    pCmd.type = WK_ARP_CMD_UPDATE_PARAMS;
    pCmd.params.enabled = true;
    pCmd.params.direction = WK_ARP_DIR_RANDOM;
    pCmd.params.rate = WK_ARP_RATE_SIXTEENTH;
    pCmd.params.velocityStepCount = 0U;

    inpraise::core::ArpCommand gCmd{};
    gCmd.type = WK_ARP_CMD_UPDATE_GRID;
    gCmd.gridEpoch = 7;
    gCmd.arpBusHash = 3035585;
    gCmd.hasArpBus = true;

    std::array<inpraise::core::TimedMidiEvent, 16> normalBuf{};
    std::array<inpraise::core::TimedMidiEvent, 16> releaseBuf{};
    inpraise::core::BlockEventCollector collector{normalBuf.data(), 0U, normalBuf.size(), releaseBuf.data(), 0U, releaseBuf.size(), 0ULL, 0ULL, 0U};
    uint64_t seq = 0U;
    auto& sched = core.arpSchedulerForTest();
    sched.applyCommand(pCmd, 0ULL, collector, seq);
    sched.applyCommand(gCmd, 0ULL, collector, seq);

    const uint8_t held[3] = {60U, 64U, 67U};
    for (uint8_t n : held) {
        inpraise::core::ArpCommand nCmd{};
        nCmd.type = WK_ARP_CMD_NOTE_ON;
        nCmd.sourceId = 1;
        nCmd.note = n;
        nCmd.velocity = 100U;
        sched.applyCommand(nCmd, 0ULL, collector, seq);
    }
    REQUIRE(sched.handleScheduledTick(sched.runtimeId(), sched.clockId(), 7, 250000000000ULL, 0U, collector, seq));
    REQUIRE(collector.normalCount == 1U);
    REQUIRE(normalBuf[0].data1 == held[expectedIdx]);
}

static void testGuaranteedReleaseDeliveryUnderOverflowAndRecovery() {
    using Sched = inpraise::core::AudioThreadArpScheduler;

    // 1. Mixed Note On + multiple simultaneous Note Offs + All Notes Off: full normal lane never drops release lane
    std::array<inpraise::core::TimedMidiEvent, 2> normalBuf{};
    std::array<inpraise::core::TimedMidiEvent, 4> releaseBuf{};
    inpraise::core::BlockEventCollector c1{normalBuf.data(), 0U, normalBuf.size(), releaseBuf.data(), 0U, releaseBuf.size(), 0ULL, 0ULL, 0U};

    Sched::appendTimedEvent({0x90U, 60U, 100U, 10U, 1ULL}, c1);
    Sched::appendTimedEvent({0x90U, 62U, 100U, 20U, 2ULL}, c1);
    Sched::appendTimedEvent({0x90U, 64U, 100U, 30U, 3ULL}, c1); // dropped normal
    REQUIRE(c1.normalCount == 2U);
    REQUIRE(c1.droppedNormalEvents == 1U);

    Sched::appendTimedEvent({0x80U, 60U, 0U, 15U, 4ULL}, c1);
    Sched::appendTimedEvent({0x90U, 62U, 0U, 15U, 5ULL}, c1); // Note On vel=0 treated as release
    Sched::appendTimedEvent({0xB0U, 123U, 0U, 40U, 6ULL}, c1);
    REQUIRE(c1.releaseCount == 3U);
    REQUIRE(c1.releaseReserveOverflows == 0U);

    // 2. Full release-only buffer: additional Note Off coalesces into All Notes Off (no silent drop!)
    std::array<inpraise::core::TimedMidiEvent, 2> smallNormal{};
    std::array<inpraise::core::TimedMidiEvent, 2> smallRelease{};
    inpraise::core::BlockEventCollector c2{smallNormal.data(), 0U, smallNormal.size(), smallRelease.data(), 0U, smallRelease.size(), 0ULL, 0ULL, 0U};
    Sched::appendTimedEvent({0x80U, 60U, 0U, 5U, 1ULL}, c2);
    Sched::appendTimedEvent({0x80U, 61U, 0U, 6U, 2ULL}, c2);
    Sched::appendTimedEvent({0x80U, 62U, 0U, 7U, 3ULL}, c2); // overflows release reserve -> coalesces to CC 123 on ch 0
    REQUIRE(c2.releaseReserveOverflows == 1U);
    REQUIRE(c2.releaseCount == 2U);
    REQUIRE(smallRelease[1].status == 0xB0U && smallRelease[1].data1 == 123U);

    // 3. Zero-capacity release buffer -> pendingPanicChannelMask carries channel across block for recovery
    inpraise::core::BlockEventCollector cZero{smallNormal.data(), 0U, smallNormal.size(), nullptr, 0U, 0U, 0ULL, 0ULL, 0U};
    Sched::appendTimedEvent({0x82U, 64U, 0U, 10U, 1ULL}, cZero);
    REQUIRE(cZero.releaseReserveOverflows == 1U);
    REQUIRE((cZero.pendingPanicChannelMask & (1U << 2U)) != 0U);

    // 4. Full AudioCore integration: activeNoteCount tracking, ARP disable/panic under full normal queue,
    //    repeated overflow across consecutive blocks, recovery to 0 active notes, and stable post-recovery ordering.
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(wk_core_prepare(core, &fmt));
    uint64_t gen = wk_core_begin_session(core);

    std::vector<float> left(512, 0.0f);
    std::vector<float> right(512, 0.0f);

    // Activate 3 notes on ch 0 via MIDI ring
    for (uint8_t n : {60U, 64U, 67U}) {
        WKAudioMidiEvent on{0x90U, n, 100U, 10U};
        REQUIRE(wk_core_enqueue_midi(core, &on));
    }
    REQUIRE(wk_core_enter_callback(core, gen));
    WKAudioRenderBuffer b1{left.data(), right.data(), 512U, 48000.0, 0ULL};
    wk_core_render(core, &b1, 100ULL, false);
    wk_core_leave_callback(core);
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 3U);

    // Drain trace ring before next test
    WKAudioMidiEvent tmp{};
    while (wk_core_pop_dispatched_midi(core, &tmp)) {}

    // Fill MIDI ring across two consecutive blocks with Note Ons + ARP disable/panic
    for (int block = 1; block <= 2; ++block) {
        for (int i = 0; i < 600; ++i) {
            WKAudioMidiEvent on{0x90U, static_cast<uint8_t>(60 + (i % 12)), 100U, static_cast<uint32_t>(i % 512)};
            (void)wk_core_enqueue_midi(core, &on);
        }
        if (block == 1) {
            WKAudioArpCommand dis{};
            dis.type = WK_ARP_CMD_SET_ENABLED;
            dis.flag = false;
            REQUIRE(wk_core_enqueue_arp_command(core, &dis));
        } else {
            WKAudioArpCommand pan{};
            pan.type = WK_ARP_CMD_PANIC;
            REQUIRE(wk_core_enqueue_arp_command(core, &pan));
        }
        REQUIRE(wk_core_enter_callback(core, gen));
        WKAudioRenderBuffer b{left.data(), right.data(), 512U, 48000.0, static_cast<uint64_t>(block) * 512ULL};
        wk_core_render(core, &b, 100ULL, false);
        wk_core_leave_callback(core);
    }

    // Drain trace & verify recovery: Panic (All Notes Off) ran and left 0 logically active notes
    while (wk_core_pop_dispatched_midi(core, &tmp)) {}
    WKAudioEngineMetrics mRec = wk_core_get_metrics(core);
    REQUIRE(mRec.activeNoteCount == 0U);

    // Post-recovery: enqueue Note On (offset 200) and Note Off (offset 200) and verify stable sample-offset ordering
    WKAudioMidiEvent postOn{0x90U, 72U, 100U, 200U};
    WKAudioMidiEvent postOff{0x80U, 72U, 0U, 200U};
    REQUIRE(wk_core_enqueue_midi(core, &postOn));
    REQUIRE(wk_core_enqueue_midi(core, &postOff));
    REQUIRE(wk_core_enter_callback(core, gen));
    WKAudioRenderBuffer bPost{left.data(), right.data(), 512U, 48000.0, 3ULL * 512ULL};
    wk_core_render(core, &bPost, 100ULL, false);
    wk_core_leave_callback(core);

    WKAudioMidiEvent out1{}, out2{};
    REQUIRE(wk_core_pop_dispatched_midi(core, &out1));
    REQUIRE(wk_core_pop_dispatched_midi(core, &out2));
    REQUIRE(out1.sampleOffset == 200U && (out1.status & 0xF0U) == 0x90U && out1.data1 == 72U);
    REQUIRE(out2.sampleOffset == 200U && (out2.status & 0xF0U) == 0x80U && out2.data1 == 72U);
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 0U);

    // Zero-frame block with invalid offset & trace ring overflow (> 2048 events)
    WKAudioMidiEvent zeroInvalid{0x90U, 60U, 100U, 5U};
    REQUIRE(wk_core_enqueue_midi(core, &zeroInvalid));
    REQUIRE(wk_core_enter_callback(core, gen));
    WKAudioRenderBuffer zeroBuf{nullptr, nullptr, 0U, 48000.0, 4ULL * 512ULL};
    wk_core_render(core, &zeroBuf, 100ULL, false);
    wk_core_leave_callback(core);

    for (int block = 5; block < 8; ++block) {
        for (int i = 0; i < 800; ++i) {
            WKAudioMidiEvent ev{0x90U, 60U, 100U, 0U};
            (void)wk_core_enqueue_midi(core, &ev);
        }
        REQUIRE(wk_core_enter_callback(core, gen));
        WKAudioRenderBuffer b{left.data(), right.data(), 512U, 48000.0, static_cast<uint64_t>(block) * 512ULL};
        wk_core_render(core, &b, 100ULL, false);
        wk_core_leave_callback(core);
    }
    WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.invalidMidiOffsets >= 1ULL);
    REQUIRE(m.droppedTraceEvents > 0ULL);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testCrossQueuePanicBarrierAndDuplicateNoteSemantics() {
    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(wk_core_prepare(core, &fmt));
    uint64_t gen = wk_core_begin_session(core);

    std::vector<float> left(512, 0.0f);
    std::vector<float> right(512, 0.0f);
    uint64_t sampleTime = 0ULL;

    auto renderOnce = [&]() {
        REQUIRE(wk_core_enter_callback(core, gen));
        WKAudioRenderBuffer b{left.data(), right.data(), 512U, 48000.0, sampleTime};
        wk_core_render(core, &b, 100ULL, false);
        wk_core_leave_callback(core);
        sampleTime += 512ULL;
    };

    // 1. Note On -> PANIC: activeNoteCount returns to 0
    WKAudioMidiEvent on60{0x90U, 60U, 100U, 200U};
    WKAudioArpCommand panicCmd{};
    panicCmd.type = WK_ARP_CMD_PANIC;
    REQUIRE(wk_core_enqueue_midi(core, &on60));
    REQUIRE(wk_core_enqueue_arp_command(core, &panicCmd));
    renderOnce();
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 0U);

    WKAudioMidiEvent ev{};
    std::vector<WKAudioMidiEvent> trace1;
    while (wk_core_pop_dispatched_midi(core, &ev)) {
        trace1.push_back(ev);
    }
    REQUIRE(trace1.size() == 2U);
    REQUIRE(trace1[0].status == 0x90U && trace1[0].data1 == 60U);
    REQUIRE(trace1[1].status == 0xB0U && trace1[1].data1 == 123U);

    // 2. Note On -> Note On -> PANIC -> Note On (at same offset 200): only post-panic note remains active
    WKAudioMidiEvent on64{0x90U, 64U, 100U, 200U};
    WKAudioMidiEvent on67{0x90U, 67U, 100U, 200U};
    WKAudioMidiEvent postOn72{0x90U, 72U, 100U, 200U};
    REQUIRE(wk_core_enqueue_midi(core, &on64));
    REQUIRE(wk_core_enqueue_midi(core, &on67));
    REQUIRE(wk_core_enqueue_arp_command(core, &panicCmd));
    REQUIRE(wk_core_enqueue_midi(core, &postOn72));
    renderOnce();
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 1U);

    std::vector<WKAudioMidiEvent> trace2;
    while (wk_core_pop_dispatched_midi(core, &ev)) {
        trace2.push_back(ev);
    }
    REQUIRE(trace2.size() == 4U);
    REQUIRE(trace2[0].data1 == 64U);
    REQUIRE(trace2[1].data1 == 67U);
    REQUIRE(trace2[2].status == 0xB0U && trace2[2].data1 == 123U);
    REQUIRE(trace2[3].status == 0x90U && trace2[3].data1 == 72U);

    // 3. PANIC while normal event capacity (1024) is full + repeated PANIC
    for (int i = 0; i < 1100; ++i) {
        WKAudioMidiEvent flood{0x90U, static_cast<uint8_t>(48 + (i % 24)), 90U, static_cast<uint32_t>(i % 512)};
        (void)wk_core_enqueue_midi(core, &flood);
    }
    REQUIRE(wk_core_enqueue_arp_command(core, &panicCmd));
    REQUIRE(wk_core_enqueue_arp_command(core, &panicCmd));
    renderOnce();
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 0U);
    while (wk_core_pop_dispatched_midi(core, &ev)) {}

    // 4. Duplicate Note On for same (channel, note) + single Note Off (distinct-pitch active-bit semantics)
    WKAudioMidiEvent dup1{0x90U, 60U, 100U, 10U};
    WKAudioMidiEvent dup2{0x90U, 60U, 90U, 20U};
    WKAudioMidiEvent off1{0x80U, 60U, 0U, 30U};
    REQUIRE(wk_core_enqueue_midi(core, &dup1));
    REQUIRE(wk_core_enqueue_midi(core, &dup2));
    renderOnce();
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 1U);
    REQUIRE(wk_core_enqueue_midi(core, &off1));
    renderOnce();
    REQUIRE(wk_core_get_metrics(core).activeNoteCount == 0U);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static WKAudioPatchUpdate makeValidPatchUpdate(uint32_t flags = WK_PATCH_FLAG_LEVELS, double masterVol = 100.0) {
    WKAudioPatchUpdate u{};
    u.abiVersion = WK_AUDIO_PATCH_ABI_VERSION;
    u.updateFlags = flags;
    u.masterVolume = masterVol;
    for (uint32_t i = 0; i < WK_AUDIO_MAX_SLOTS; ++i) {
        u.slots[i].engineType = WK_ENGINE_EMPTY;
    }
    return u;
}

static void testPatchAbiLayoutValidationAndSetters() {
    static_assert(WK_AUDIO_MAX_SLOTS == 16U, "Must support 16 slots");
    static_assert(WK_AUDIO_MAX_BUSES == 8U, "Must support 8 buses");
    static_assert(WK_AUDIO_MAX_EQ_BANDS == 4U, "Must support 4 parametric EQ bands");
    static_assert(WK_AUDIO_MAX_EXTRA_EQS == 3U, "Must support 3 additional ChannelEQs (4 total)");
    static_assert(std::is_standard_layout<WKAudioPatchUpdate>::value, "WKAudioPatchUpdate must be standard-layout");
    static_assert(std::is_trivially_copyable<WKAudioPatchUpdate>::value, "WKAudioPatchUpdate must be trivially copyable");
    static_assert(std::is_standard_layout<WKAudioPatchSnapshot>::value, "WKAudioPatchSnapshot must be standard-layout");
    static_assert(std::is_trivially_copyable<WKAudioPatchSnapshot>::value, "WKAudioPatchSnapshot must be trivially copyable");

    WKAudioFormat fmt{48000.0, 2U, 512U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(core != nullptr);
    REQUIRE(wk_core_prepare(core, &fmt));
    REQUIRE(wk_core_atomics_lock_free(core));
    const uint64_t gen = wk_core_begin_session(core);
    REQUIRE(gen > 0ULL);

    // Reject invalid ABI version, NaN, out-of-range indices, invalid engineType, and excess EQs
    WKAudioPatchUpdate badAbi = makeValidPatchUpdate();
    badAbi.abiVersion = 999U;
    REQUIRE(!wk_core_enqueue_patch_update(core, &badAbi, false));

    WKAudioPatchUpdate badMaster = makeValidPatchUpdate(WK_PATCH_FLAG_MASTER, std::numeric_limits<double>::quiet_NaN());
    REQUIRE(!wk_core_enqueue_patch_update(core, &badMaster, false));

    WKAudioPatchUpdate badEqCount = makeValidPatchUpdate(WK_PATCH_FLAG_EFFECTS);
    badEqCount.slotMask = 1U;
    badEqCount.slots[0].tone.additionalChannelEQCount = 4U;
    REQUIRE(!wk_core_enqueue_patch_update(core, &badEqCount, false));

    WKAudioChannelMix badMix{true, false, std::numeric_limits<double>::infinity(), 50.0, 0.0};
    REQUIRE(!wk_core_set_channel_mix(core, 0U, &badMix));

    WKAudioChannelMix goodMix{true, false, 82.5, 55.0, -0.25};
    REQUIRE(!wk_core_set_channel_mix(core, 16U, &goodMix));
    REQUIRE(wk_core_set_channel_mix(core, 3U, &goodMix));

    WKAudioBusMix goodBusMix{true, true, 74.0, 48.0, 0.15};
    REQUIRE(!wk_core_set_bus_mix(core, 8U, &goodBusMix));
    REQUIRE(wk_core_set_bus_mix(core, 2U, &goodBusMix));

    REQUIRE(wk_core_set_solo_slots(core, static_cast<uint16_t>((1U << 3) | (1U << 15))));

    int8_t slotT[WK_AUDIO_MAX_SLOTS]{};
    int8_t busT[WK_AUDIO_MAX_BUSES]{};
    slotT[3] = -5;
    busT[2] = 7;
    REQUIRE(wk_core_set_transpose(core, 2, true, slotT, static_cast<uint16_t>(1U << 3), busT, static_cast<uint8_t>(1U << 2)));

    float left[128]{};
    float right[128]{};
    WKAudioRenderBuffer buf{left, right, 128U, 48000.0, 0ULL};
    REQUIRE(wk_core_enter_callback(core, gen));
    wk_core_render(core, &buf, 1000ULL, false);
    wk_core_leave_callback(core);

    const WKAudioEngineMetrics metrics = wk_core_get_metrics(core);
    REQUIRE(metrics.appliedPatchEpoch == 4ULL);

    WKAudioPatchSnapshot snap{};
    REQUIRE(wk_core_try_get_patch_snapshot(core, &snap));
    REQUIRE(snap.abiVersion == WK_AUDIO_PATCH_ABI_VERSION);
    REQUIRE(snap.patchEpoch == 4ULL);
    REQUIRE(snap.slots[3].mix.volume == 82.5);
    REQUIRE(snap.buses[2].mix.volume == 74.0);
    REQUIRE(snap.soloSlotMask == static_cast<uint16_t>((1U << 3) | (1U << 15)));
    REQUIRE(snap.hasGlobalTranspose && snap.globalTranspose == 2);
    REQUIRE(snap.slots[3].hasTranspose && snap.slots[3].transpose == -5);
    REQUIRE(snap.buses[2].hasTranspose && snap.buses[2].transpose == 7);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testPatchBarrierOrderingAndFadeCoalescing() {
    WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(core != nullptr);
    REQUIRE(wk_core_prepare(core, &fmt));
    const uint64_t gen = wk_core_begin_session(core);

    // 1. FadeA -> NoteOn -> FadeB -> ARP -> ModWheel -> DiscretePatch -> FadeC
    WKAudioPatchUpdate fadeA = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fadeA.slotMask = 1U;
    fadeA.slots[0].engineType = WK_ENGINE_SF2;
    fadeA.slots[0].mix.volume = 30.0;
    REQUIRE(wk_core_enqueue_patch_update(core, &fadeA, true));

    WKAudioMidiEvent noteOn{0x90U, 60U, 100U, 10U};
    REQUIRE(wk_core_enqueue_midi(core, &noteOn));

    WKAudioPatchUpdate fadeB = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fadeB.slotMask = 1U;
    fadeB.slots[0].engineType = WK_ENGINE_SF2;
    fadeB.slots[0].mix.volume = 60.0;
    REQUIRE(wk_core_enqueue_patch_update(core, &fadeB, true));

    WKAudioArpCommand arpEnable{};
    arpEnable.type = WK_ARP_CMD_SET_ENABLED;
    arpEnable.flag = true;
    REQUIRE(wk_core_enqueue_arp_command(core, &arpEnable));

    WKAudioMidiEvent modWheel{0xB0U, 1U, 77U, 20U};
    REQUIRE(wk_core_enqueue_midi(core, &modWheel));

    REQUIRE(wk_core_set_solo_slots(core, 1U));

    WKAudioPatchUpdate fadeC = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fadeC.slotMask = 1U;
    fadeC.slots[0].engineType = WK_ENGINE_SF2;
    fadeC.slots[0].mix.volume = 95.0;
    REQUIRE(wk_core_enqueue_patch_update(core, &fadeC, true));

    float left[256]{};
    float right[256]{};
    WKAudioRenderBuffer buf{left, right, 256U, 48000.0, 0ULL};
    REQUIRE(wk_core_enter_callback(core, gen));
    wk_core_render(core, &buf, 1000ULL, false);
    wk_core_leave_callback(core);

    WKAudioPatchSnapshot snap{};
    REQUIRE(wk_core_try_get_patch_snapshot(core, &snap));
    REQUIRE(snap.patchEpoch == 4ULL); // fadeA, fadeB, solo, fadeC all applied
    REQUIRE(snap.slots[0].mix.volume == 95.0);
    REQUIRE(snap.soloSlotMask == 1U);
    REQUIRE(wk_core_get_metrics(core).currentModWheel == 77U);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testFadeOverflowBarrierGatingAndSameEpochCoalescing() {
    WKAudioFormat fmt{48000.0, 2U, 256U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(core != nullptr);
    REQUIRE(wk_core_prepare(core, &fmt));
    const uint64_t gen = wk_core_begin_session(core);

    // Case 1: Fill fadeRing_ (16) -> FadeA(overflow) -> NoteOn(barrier) -> FadeB(must be rejected!)
    for (int i = 0; i < 16; ++i) {
        WKAudioPatchUpdate u = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
        u.slotMask = 1U;
        u.slots[0].mix.volume = static_cast<double>(i);
        REQUIRE(wk_core_enqueue_patch_update(core, &u, true));
    }
    WKAudioPatchUpdate fadeA = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fadeA.slotMask = 1U;
    fadeA.slots[0].mix.volume = 42.0;
    REQUIRE(wk_core_enqueue_patch_update(core, &fadeA, true)); // Enters overflow

    WKAudioMidiEvent noteOn{0x90U, 64U, 100U, 0U};
    REQUIRE(wk_core_enqueue_midi(core, &noteOn)); // Increments controlBarrierEpoch_

    WKAudioPatchUpdate fadeB = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fadeB.slotMask = 1U;
    fadeB.slots[0].mix.volume = 99.0;
    REQUIRE(!wk_core_enqueue_patch_update(core, &fadeB, true)); // Must NOT overwrite FadeA across barrier!

    float left[256]{};
    float right[256]{};
    WKAudioRenderBuffer buf{left, right, 256U, 48000.0, 0ULL};
    REQUIRE(wk_core_enter_callback(core, gen));
    wk_core_render(core, &buf, 1000ULL, false);
    wk_core_leave_callback(core);

    WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.droppedFadeUpdates == 1ULL);
    WKAudioPatchSnapshot snap{};
    REQUIRE(wk_core_try_get_patch_snapshot(core, &snap));
    REQUIRE(snap.slots[0].mix.volume == 42.0); // FadeA preserved!

    // Case 2: Fill fadeRing_ (16) -> Fade1(overflow) -> Fade2(same epoch -> coalesces latest-wins!)
    for (int i = 0; i < 16; ++i) {
        WKAudioPatchUpdate u = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
        u.slotMask = 1U;
        u.slots[0].mix.volume = static_cast<double>(i);
        REQUIRE(wk_core_enqueue_patch_update(core, &u, true));
    }
    WKAudioPatchUpdate fade1 = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fade1.slotMask = 1U;
    fade1.slots[0].mix.volume = 55.0;
    REQUIRE(wk_core_enqueue_patch_update(core, &fade1, true));

    WKAudioPatchUpdate fade2 = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS);
    fade2.slotMask = 1U;
    fade2.slots[0].mix.volume = 88.0;
    REQUIRE(wk_core_enqueue_patch_update(core, &fade2, true));

    REQUIRE(wk_core_enter_callback(core, gen));
    wk_core_render(core, &buf, 1000ULL, true);
    wk_core_leave_callback(core);

    m = wk_core_get_metrics(core);
    REQUIRE(m.coalescedFadeUpdates == 1ULL);
    REQUIRE(wk_core_try_get_patch_snapshot(core, &snap));
    REQUIRE(snap.slots[0].mix.volume == 88.0); // Latest-wins applied!

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testThreeSlotSnapshotOwnershipAndConcurrentStress() {
    WKAudioFormat fmt{48000.0, 2U, 128U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(core != nullptr);
    REQUIRE(wk_core_prepare(core, &fmt));
    const uint64_t gen = wk_core_begin_session(core);

    std::atomic<bool> stop{false};
    std::atomic<uint64_t> maxObservedEpoch{0ULL};

    // Producer + RT render thread
    std::thread rtThread([&]() {
        float left[128]{};
        float right[128]{};
        for (uint64_t i = 1ULL; i <= 2000ULL; ++i) {
            WKAudioPatchUpdate u = makeValidPatchUpdate(WK_PATCH_FLAG_LEVELS | WK_PATCH_FLAG_MASTER, static_cast<double>(i));
            u.slotMask = 1U;
            u.slots[0].mix.volume = static_cast<double>(i);
            (void)wk_core_enqueue_patch_update(core, &u, (i % 3ULL) != 0ULL);

            WKAudioRenderBuffer buf{left, right, 128U, 48000.0, i * 128ULL};
            if (wk_core_enter_callback(core, gen)) {
                wk_core_render(core, &buf, 1000ULL, false);
                wk_core_leave_callback(core);
            }
        }
        stop.store(true, std::memory_order_release);
    });

    auto readerFn = [&]() {
        uint64_t prevEpoch = 0ULL;
        while (!stop.load(std::memory_order_acquire)) {
            WKAudioPatchSnapshot snap{};
            REQUIRE(wk_core_try_get_patch_snapshot(core, &snap));
            REQUIRE(snap.abiVersion == WK_AUDIO_PATCH_ABI_VERSION);
            REQUIRE(snap.patchEpoch >= prevEpoch);
            if (snap.patchEpoch > 0ULL) {
                // Verify no torn read between masterVolume and slots[0].mix.volume
                REQUIRE(snap.masterVolume == snap.slots[0].mix.volume);
            }
            prevEpoch = snap.patchEpoch;
        }
        uint64_t expected = maxObservedEpoch.load(std::memory_order_relaxed);
        while (prevEpoch > expected && !maxObservedEpoch.compare_exchange_weak(expected, prevEpoch)) {}
    };

    std::thread reader1(readerFn);
    std::thread reader2(readerFn);
    rtThread.join();
    reader1.join();
    reader2.join();

    WKAudioPatchSnapshot finalSnap{};
    REQUIRE(wk_core_try_get_patch_snapshot(core, &finalSnap));
    REQUIRE(finalSnap.patchEpoch > 0ULL);
    REQUIRE(finalSnap.masterVolume == finalSnap.slots[0].mix.volume);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

static void testDiscretePatchRingOverflowDeterministic() {
    WKAudioFormat fmt{48000.0, 2U, 128U};
    WKAudioCore* core = wk_core_create(&fmt);
    REQUIRE(core != nullptr);
    REQUIRE(wk_core_prepare(core, &fmt));
    const uint64_t gen = wk_core_begin_session(core);

    for (int i = 0; i < 16; ++i) {
        REQUIRE(wk_core_set_solo_slots(core, static_cast<uint16_t>(i)));
    }
    REQUIRE(!wk_core_set_solo_slots(core, 0xFFFFU));

    float left[128]{};
    float right[128]{};
    WKAudioRenderBuffer buf{left, right, 128U, 48000.0, 0ULL};
    REQUIRE(wk_core_enter_callback(core, gen));
    wk_core_render(core, &buf, 1000ULL, false);
    wk_core_leave_callback(core);

    const WKAudioEngineMetrics m = wk_core_get_metrics(core);
    REQUIRE(m.droppedPatchUpdates == 1ULL);
    REQUIRE(m.appliedPatchEpoch == 16ULL);

    wk_core_begin_stop(core);
    wk_core_destroy(core);
}

int main() {
    testInstrumentBundleOwnershipFactory();
    testRetirementConsumersAreSerialized();
    testFormatValidationAndQuiescentPrepare();
    testSessionGenerationGateAndActiveCallbacks();
    testPreparedWorkspaceAndOversizedRenderRejection();
    testSerializedConcurrentMidiAndArpProducers();
    testInstrumentPublicationRetirementAndLifecycle();
    testMidiRingOrderingOverflowAndRenderMetrics();
    testConcurrentRenderAndMetricsSeqlock();
    testMultipleReadersHighIterationAndTrySnapshotInvariant();
    testConcurrentResetWithReadersAndWriter();
    testTransportClockProgressionDiscontinuitiesInvalidSampleTimeAndLongRunDrift();
    testSampleOffsetMidiOrderingInvalidOffsetsAndOverflow();
    testAudioThreadArpDirectionsRatesContinuousRestartAndPanic();
    testStaleArpGuardsAllRatesAndCommandQueueOverflow();
    testKotlinXorWowRandomGoldenVectorsAndRandomArpParity();
    testGuaranteedReleaseDeliveryUnderOverflowAndRecovery();
    testCrossQueuePanicBarrierAndDuplicateNoteSemantics();
    testPatchAbiLayoutValidationAndSetters();
    testPatchBarrierOrderingAndFadeCoalescing();
    testFadeOverflowBarrierGatingAndSameEpochCoalescing();
    testThreeSlotSnapshotOwnershipAndConcurrentStress();
    testDiscretePatchRingOverflowDeterministic();
    std::printf("All 23 audio_core_tests passed.\n");
    return 0;
}
