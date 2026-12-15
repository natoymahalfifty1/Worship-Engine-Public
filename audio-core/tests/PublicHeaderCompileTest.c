/* Must include inpraise_audio_core.h FIRST with zero prior headers so missing
 * standard C includes (such as <stddef.h> for size_t) fail compilation immediately. */
#include "inpraise_audio_core.h"

int main(void) {
    size_t (*const evictFn)(WKAudioCore*) = &wk_core_evict_unused_samples;
    (void)evictFn;
    return 0;
}
