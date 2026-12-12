#import <Foundation/Foundation.h>
#include "inpraise_audio_core.h"

int main(int argc, const char* argv[]) {
    @autoreleasepool {
        WKAudioFormat fmt = {48000.0, 2U, 512U};
        WKAudioCore* core = wk_core_create(&fmt);
        if (core == nullptr) {
            return 1;
        }
        if (!wk_core_prepare(core, &fmt)) {
            wk_core_destroy(core);
            return 2;
        }
        uint64_t gen = wk_core_begin_session(core);
        if (gen == 0ULL || !wk_core_enter_callback(core, gen)) {
            wk_core_begin_stop(core);
            wk_core_destroy(core);
            return 3;
        }
        float left[128];
        float right[128];
        WKAudioRenderBuffer buf = {left, right, 128U, 48000.0, 0ULL};
        wk_core_render(core, &buf, 500ULL, false);
        wk_core_leave_callback(core);
        WKAudioEngineMetrics m = wk_core_get_metrics(core);
        wk_core_begin_stop(core);
        wk_core_destroy(core);
        return (m.callbackCount == 1ULL && m.lastFrameCount == 128U) ? 0 : 4;
    }
}
