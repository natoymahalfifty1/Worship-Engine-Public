import Foundation
import InPraiseCore

@main
struct SwiftConsumerSmoke {
    static func main() {
        var fmt = WKAudioFormat(sampleRate: 48000.0, channelCount: 2, maxFramesPerSlice: 512)
        guard let core = wk_core_create(&fmt) else {
            fputs("FAIL: wk_core_create returned nil\n", stderr)
            exit(1)
        }
        defer { wk_core_destroy(core) }

        guard wk_core_atomics_lock_free(core) else {
            fputs("FAIL: wk_core_atomics_lock_free returned false\n", stderr)
            exit(1)
        }
        guard wk_core_prepare(core, &fmt) else {
            fputs("FAIL: wk_core_prepare returned false\n", stderr)
            exit(1)
        }

        let gen = wk_core_begin_session(core)
        guard gen > 0 else {
            wk_core_begin_stop(core)
            fputs("FAIL: wk_core_begin_session returned 0\n", stderr)
            exit(1)
        }

        var midi = WKAudioMidiEvent(status: 0xB0, data1: 1, data2: 96, sampleOffset: 64)
        guard wk_core_enqueue_midi(core, &midi) else {
            wk_core_begin_stop(core)
            fputs("FAIL: wk_core_enqueue_midi failed\n", stderr)
            exit(1)
        }

        guard wk_core_enter_callback(core, gen) else {
            wk_core_begin_stop(core)
            fputs("FAIL: wk_core_enter_callback failed\n", stderr)
            exit(1)
        }

        var left = [Float](repeating: 1.0, count: 256)
        var right = [Float](repeating: 1.0, count: 256)
        left.withUnsafeMutableBufferPointer { lPtr in
            right.withUnsafeMutableBufferPointer { rPtr in
                var buf = WKAudioRenderBuffer(
                    left: lPtr.baseAddress,
                    right: rPtr.baseAddress,
                    frameCount: 256,
                    sampleRate: 48000.0,
                    sampleTime: 0
                )
                wk_core_render(core, &buf, 1000, false)
            }
        }
        wk_core_leave_callback(core)

        var channelMix = WKAudioChannelMix(enabled: true, muted: false, volume: 0.75, gain: 1.0, pan: -0.25)
        var busMix = WKAudioBusMix(enabled: true, solo: false, volume: 0.85, gain: 1.0, pan: 0.1)
        guard wk_core_set_channel_mix(core, 0, &channelMix),
              wk_core_set_bus_mix(core, 0, &busMix),
              wk_core_set_solo_slots(core, 0b0000_0000_0000_0001) else {
            fputs("FAIL: live-patch mix/solo C ABI calls failed\n", stderr)
            exit(1)
        }

        let slotTransposes = [Int8](repeating: 0, count: Int(WK_AUDIO_MAX_SLOTS))
        let busTransposes = [Int8](repeating: 0, count: Int(WK_AUDIO_MAX_BUSES))
        let transposeOk = slotTransposes.withUnsafeBufferPointer { slotPtr in
            busTransposes.withUnsafeBufferPointer { busPtr in
                wk_core_set_transpose(core, 2, true, slotPtr.baseAddress, 0, busPtr.baseAddress, 0)
            }
        }
        guard transposeOk else {
            fputs("FAIL: wk_core_set_transpose failed\n", stderr)
            exit(1)
        }

        let patchUpdatePtr = UnsafeMutablePointer<WKAudioPatchUpdate>.allocate(capacity: 1)
        defer { patchUpdatePtr.deallocate() }
        UnsafeMutableRawPointer(patchUpdatePtr).initializeMemory(
            as: UInt8.self,
            repeating: 0,
            count: MemoryLayout<WKAudioPatchUpdate>.stride
        )
        patchUpdatePtr.pointee.abiVersion = WK_AUDIO_PATCH_ABI_VERSION
        patchUpdatePtr.pointee.updateFlags = UInt32(
            WK_PATCH_FLAG_MASTER.rawValue | WK_PATCH_FLAG_EFFECTS.rawValue | WK_PATCH_FLAG_MIDI.rawValue
        )
        patchUpdatePtr.pointee.masterVolume = 0.9
        patchUpdatePtr.pointee.slotMask = 1
        patchUpdatePtr.pointee.slots.0.engineType = UInt8(WK_ENGINE_SAMPLER.rawValue)
        patchUpdatePtr.pointee.slots.0.hasArpeggiator = true
        patchUpdatePtr.pointee.slots.0.arpeggiator.enabled = true
        patchUpdatePtr.pointee.slots.0.arpeggiator.continuous = true
        patchUpdatePtr.pointee.slots.0.arpeggiator.channel = 3
        patchUpdatePtr.pointee.slots.0.hasMidiTransposer = true
        patchUpdatePtr.pointee.slots.0.midiTransposer.enabled = true
        patchUpdatePtr.pointee.slots.0.tone.bigReverb.enabled = true
        patchUpdatePtr.pointee.slots.0.tone.bigReverb.style = 1
        patchUpdatePtr.pointee.slots.0.tone.reverb.wet = 42.5
        guard wk_core_enqueue_patch_update(core, patchUpdatePtr, false) else {
            fputs("FAIL: wk_core_enqueue_patch_update failed\n", stderr)
            exit(1)
        }

        guard wk_core_enter_callback(core, gen) else {
            fputs("FAIL: wk_core_enter_callback (patch render) failed\n", stderr)
            exit(1)
        }
        left.withUnsafeMutableBufferPointer { lPtr in
            right.withUnsafeMutableBufferPointer { rPtr in
                var patchRenderBuf = WKAudioRenderBuffer(
                    left: lPtr.baseAddress,
                    right: rPtr.baseAddress,
                    frameCount: 256,
                    sampleRate: 48000.0,
                    sampleTime: 256
                )
                wk_core_render(core, &patchRenderBuf, 200_000, false)
            }
        }
        wk_core_leave_callback(core)

        let snapshotPtr = UnsafeMutablePointer<WKAudioPatchSnapshot>.allocate(capacity: 1)
        defer { snapshotPtr.deallocate() }
        UnsafeMutableRawPointer(snapshotPtr).initializeMemory(
            as: UInt8.self,
            repeating: 0,
            count: MemoryLayout<WKAudioPatchSnapshot>.stride
        )
        guard wk_core_try_get_patch_snapshot(core, snapshotPtr) else {
            fputs("FAIL: wk_core_try_get_patch_snapshot failed\n", stderr)
            exit(1)
        }

        let metrics = wk_core_get_metrics(core)
        wk_core_begin_stop(core)

        guard metrics.callbackCount == 2,
              metrics.currentModWheel == 96,
              metrics.lastFrameCount == 256,
              metrics.appliedPatchEpoch > 0,
              snapshotPtr.pointee.patchEpoch == metrics.appliedPatchEpoch,
              snapshotPtr.pointee.soloSlotMask == 1,
              snapshotPtr.pointee.globalTranspose == 2,
              snapshotPtr.pointee.masterVolume == 0.9,
              snapshotPtr.pointee.slots.0.hasArpeggiator,
              snapshotPtr.pointee.slots.0.arpeggiator.continuous,
              snapshotPtr.pointee.slots.0.arpeggiator.channel == 3,
              snapshotPtr.pointee.slots.0.hasMidiTransposer,
              snapshotPtr.pointee.slots.0.midiTransposer.enabled,
              snapshotPtr.pointee.slots.0.tone.bigReverb.style == 1,
              snapshotPtr.pointee.slots.0.tone.reverb.wet == 42.5 else {
            fputs("FAIL: unexpected metrics or patch snapshot from InPraiseCore\n", stderr)
            exit(1)
        }

        print("SwiftConsumerSmoke PASSED (callbacks=\(metrics.callbackCount), modWheel=\(metrics.currentModWheel), patchEpoch=\(metrics.appliedPatchEpoch))")
    }
}
