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

        let metrics = wk_core_get_metrics(core)
        wk_core_begin_stop(core)

        guard metrics.callbackCount == 1, metrics.currentModWheel == 96, metrics.lastFrameCount == 256 else {
            fputs("FAIL: unexpected metrics from InPraiseCore\n", stderr)
            exit(1)
        }

        print("SwiftConsumerSmoke PASSED (callbacks=\(metrics.callbackCount), modWheel=\(metrics.currentModWheel))")
    }
}
