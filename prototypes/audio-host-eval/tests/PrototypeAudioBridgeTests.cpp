#include "PrototypeAudioBridge.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

using inpraise::prototype::PrototypeAudioBridge;
using inpraise::prototype::SpscInputRing;

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #expr, __FILE__, __LINE__); \
            std::fflush(stderr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (false)

namespace {

void testLockFreeAtomics() {
    PrototypeAudioBridge bridge;
    CHECK(bridge.areAllRtAtomicsLockFree());
    std::printf("PASS: testLockFreeAtomics\n");
}

void testSpscWraparoundFullEmptyMonoStereoAndRates() {
    SpscInputRing ring(8);  // capacity 8
    std::vector<float> inL{1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f};
    std::vector<float> inR{10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f};
    std::vector<float> outL(8, 0.0f);
    std::vector<float> outR(8, 0.0f);

    // Empty ring pop -> 0 frames read, underrun recorded.
    CHECK(ring.pop(outL.data(), outR.data(), 4, 48000.0, 48000.0) == 0);
    CHECK(ring.underrunCount() == 1);

    // Mono push (inR == nullptr) duplicates L into R.
    CHECK(ring.push(inL.data(), nullptr, 4) == 4);
    CHECK(ring.pop(outL.data(), outR.data(), 4, 48000.0, 48000.0) == 4);
    CHECK(outL[2] == 3.0f && outR[2] == 3.0f);

    // Wraparound + full ring overflow.
    CHECK(ring.push(inL.data(), inR.data(), 6) == 6);
    CHECK(ring.push(inL.data(), inR.data(), 6) == 2);
    CHECK(ring.overrunCount() == 1);
    CHECK(ring.pop(outL.data(), outR.data(), 8, 48000.0, 48000.0) == 8);
    CHECK(outL[0] == 1.0f && outR[0] == 10.0f);

    // Differing sample rates (44.1 kHz -> 48 kHz linear resampling) with matching 32-frame capacity/buffers.
    SpscInputRing resampleRing(32);
    std::vector<float> ramp(32, 0.0f);
    for (size_t i = 0; i < ramp.size(); ++i) {
        ramp[i] = static_cast<float>(i);
    }
    std::vector<float> resampleOutL(16, 0.0f);
    std::vector<float> resampleOutR(16, 0.0f);
    const uint32_t pushed = resampleRing.push(ramp.data(), nullptr, 32);
    CHECK(pushed == 32);
    const uint32_t produced = resampleRing.pop(resampleOutL.data(), resampleOutR.data(), 16, 44100.0, 48000.0);
    CHECK(produced == 16);
    CHECK(resampleOutL[1] > resampleOutL[0] && resampleOutL[1] < 1.0f);
    CHECK(resampleOutR[1] == resampleOutL[1]);
    std::printf("PASS: testSpscWraparoundFullEmptyMonoStereoAndRates\n");
}

void testCoherentSnapshotPublication() {
    PrototypeAudioBridge bridge;
    const uint64_t gen = bridge.beginSession(48000.0);
    CHECK(gen >= 1);
    std::atomic<bool> stop{false};

    std::thread writer([&]() {
        std::vector<float> outL(512, 0.0f);
        std::vector<float> outR(512, 0.0f);
        for (uint64_t i = 1; i <= 10000; ++i) {
            const uint32_t frames = (i % 2 == 0) ? 256U : 512U;
            const double rate = (i % 2 == 0) ? 48000.0 : 44100.0;
            const uint64_t dur = 100000ULL + (i % 5000);
            if (bridge.enterSessionCallback(gen)) {
                bridge.render(frames, rate, outL.data(), outR.data(), nullptr, nullptr);
                bridge.recordCallbackTiming(frames, rate, dur, dur / 2, (i % 100 == 0));
                bridge.leaveCallback();
            }
        }
        stop.store(true, std::memory_order_release);
    });

    while (!stop.load(std::memory_order_acquire)) {
        const auto snap = bridge.snapshot();
        if (snap.callbackCount > 0) {
            const double expectedBudget = (static_cast<double>(snap.lastBufferFrames) / snap.sampleRate) * 1e9;
            CHECK(std::fabs(snap.lastDeadlineBudgetNs - expectedBudget) < 1e-3);
            CHECK(snap.maxHostCallbackNs >= snap.lastHostCallbackNs);
            CHECK(snap.hasMarginSample);
            const int64_t curMargin = static_cast<int64_t>(std::llround(snap.lastDeadlineBudgetNs)) -
                                      static_cast<int64_t>(snap.lastHostCallbackNs);
            CHECK(snap.minDeadlineMarginNs <= curMargin);
        }
    }
    writer.join();
    bridge.beginStop();
    CHECK(bridge.activeCallbackCount() == 0);
    std::printf("PASS: testCoherentSnapshotPublication\n");
}

void testResetEpochStressAndPending() {
    PrototypeAudioBridge bridge;
    const uint64_t gen = bridge.beginSession(48000.0);
    std::vector<float> outL(256, 0.0f);
    std::vector<float> outR(256, 0.0f);
    std::vector<float> inL(128, 0.25f);

    // 1. Reset requested repeatedly before next callback -> pending snapshot must be zeroed.
    const bool entered = bridge.enterSessionCallback(gen);
    CHECK(entered);
    bridge.render(256, 48000.0, outL.data(), outR.data(), nullptr, nullptr);
    bridge.recordCallbackTiming(256, 48000.0, 200000ULL, 100000ULL, false);
    bridge.leaveCallback();
    const double phaseBefore = bridge.currentPhase();

    bridge.resetMetrics();
    bridge.resetMetrics();
    bridge.resetMetrics();
    CHECK(bridge.currentPhase() == phaseBefore);
    const auto pendingSnap = bridge.snapshot();
    CHECK(pendingSnap.callbackCount == 0);
    CHECK(pendingSnap.maxHostCallbackNs == 0);

    // 2. Concurrent resetMetrics() while callbacks & tap push run continuously.
    std::atomic<bool> stop{false};
    std::thread tapProducer([&]() {
        while (!stop.load(std::memory_order_acquire)) {
            if (bridge.enterSessionCallback(gen)) {
                bridge.inputRing().push(inL.data(), nullptr, 64);
                bridge.leaveCallback();
            }
        }
    });
    std::thread rtConsumer([&]() {
        for (int i = 0; i < 4000; ++i) {
            if (bridge.enterSessionCallback(gen)) {
                bridge.inputRing().pop(outL.data(), outR.data(), 64, 48000.0, 48000.0);
                bridge.render(256, 48000.0, outL.data(), outR.data(), outL.data(), outR.data());
                bridge.recordCallbackTiming(256, 48000.0, 150000ULL, 80000ULL, false);
                bridge.leaveCallback();
            }
            if (i % 200 == 0) {
                bridge.resetMetrics();
            }
        }
        stop.store(true, std::memory_order_release);
    });
    while (!stop.load(std::memory_order_acquire)) {
        const auto s = bridge.snapshot();
        if (s.callbackCount > 0) {
            CHECK(s.lastBufferFrames == 256);
            CHECK(s.sampleRate == 48000.0);
        }
    }
    tapProducer.join();
    rtConsumer.join();
    bridge.beginStop();
    CHECK(bridge.activeCallbackCount() == 0);
    std::printf("PASS: testResetEpochStressAndPending\n");
}

void testSessionGenerationGateAndRestart() {
    PrototypeAudioBridge bridge;
    const uint64_t gen1 = bridge.beginSession(48000.0);
    const bool entered1 = bridge.enterSessionCallback(gen1);
    CHECK(entered1);
    bridge.leaveCallback();

    bridge.beginStop();
    // Stale generation must be rejected immediately.
    CHECK(!bridge.enterSessionCallback(gen1));
    CHECK(bridge.activeCallbackCount() == 0);

    // Restart with new generation succeeds and rejects old generation.
    const uint64_t gen2 = bridge.beginSession(44100.0);
    CHECK(gen2 > gen1);
    CHECK(!bridge.enterSessionCallback(gen1));
    const bool entered2 = bridge.enterSessionCallback(gen2);
    CHECK(entered2);
    bridge.leaveCallback();
    bridge.beginStop();
    CHECK(bridge.activeCallbackCount() == 0);
    std::printf("PASS: testSessionGenerationGateAndRestart\n");
}

}  // namespace

int main() {
    testLockFreeAtomics();
    testSpscWraparoundFullEmptyMonoStereoAndRates();
    testCoherentSnapshotPublication();
    testResetEpochStressAndPending();
    testSessionGenerationGateAndRestart();
    std::printf("ALL PROTOTYPE C++ TESTS PASSED\n");
    return 0;
}
