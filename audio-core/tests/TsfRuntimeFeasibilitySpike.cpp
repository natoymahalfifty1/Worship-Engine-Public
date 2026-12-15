// TASK 011-C M3-0: Isolated TinySoundFont v0.9 runtime feasibility spike.
// Measures exact malloc/realloc/free behavior across runtime preparation,
// tsf_copy(), tsf_set_max_voices(), note-on, polyphony fill, voice stealing,
// note-off, rendering, and shutdown. Does not link inpraise_audio_core.

#include "TsfAuditAllocator.hpp"
#include <tsf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace {
std::unordered_map<void*, std::size_t>& liveAllocs() {
    static std::unordered_map<void*, std::size_t> map;
    return map;
}
inpraise::tsf_audit::AllocationSnapshot& auditState() {
    static inpraise::tsf_audit::AllocationSnapshot s{};
    return s;
}
} // namespace

namespace inpraise::tsf_audit {
void reset(std::size_t, std::size_t) noexcept {
    liveAllocs().clear();
    auditState() = AllocationSnapshot{};
}
AllocationSnapshot snapshot() noexcept {
    return auditState();
}
} // namespace inpraise::tsf_audit

void* inpraise_tsf_audit_malloc(std::size_t size) noexcept {
    auto& st = auditState();
    ++st.allocatorCalls;
    ++st.mallocCalls;
    st.largestRequestBytes = std::max(st.largestRequestBytes, size);
    void* p = std::malloc(size == 0U ? 1U : size);
    if (p != nullptr) {
        liveAllocs()[p] = size;
        st.liveAllocations = liveAllocs().size();
    }
    return p;
}

void* inpraise_tsf_audit_realloc(void* pointer, std::size_t size) noexcept {
    if (pointer == nullptr) {
        return inpraise_tsf_audit_malloc(size);
    }
    auto& st = auditState();
    ++st.allocatorCalls;
    ++st.reallocCalls;
    st.largestRequestBytes = std::max(st.largestRequestBytes, size);
    auto& map = liveAllocs();
    if (map.find(pointer) == map.end()) {
        ++st.invalidFrees;
    }
    void* p = std::realloc(pointer, size == 0U ? 1U : size);
    if (p != nullptr) {
        map.erase(pointer);
        map[p] = size;
        st.liveAllocations = map.size();
    }
    return p;
}

void inpraise_tsf_audit_free(void* pointer) noexcept {
    if (pointer == nullptr) return;
    auto& st = auditState();
    ++st.freeCalls;
    auto& map = liveAllocs();
    auto it = map.find(pointer);
    if (it == map.end()) {
        ++st.invalidFrees;
        return;
    }
    map.erase(it);
    st.liveAllocations = map.size();
    std::free(pointer);
}

namespace {

using inpraise::tsf_audit::AllocationSnapshot;

AllocationSnapshot delta(const AllocationSnapshot& before, const AllocationSnapshot& after) {
    AllocationSnapshot d{};
    d.allocatorCalls = after.allocatorCalls - before.allocatorCalls;
    d.mallocCalls = after.mallocCalls - before.mallocCalls;
    d.reallocCalls = after.reallocCalls - before.reallocCalls;
    d.freeCalls = after.freeCalls - before.freeCalls;
    d.liveAllocations = after.liveAllocations;
    d.invalidFrees = after.invalidFrees - before.invalidFrees;
    d.doubleFrees = after.doubleFrees - before.doubleFrees;
    return d;
}

void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

void pushId(std::vector<std::uint8_t>& out, const char* value) {
    out.insert(out.end(), value, value + 4);
}

void pushName(std::vector<std::uint8_t>& out, const char* value) {
    const auto len = std::min<std::size_t>(std::strlen(value), 19);
    out.insert(out.end(), value, value + len);
    out.resize(out.size() + 20 - len, 0);
}

std::vector<std::uint8_t> makeChunk(const char* id, const std::vector<std::uint8_t>& body) {
    std::vector<std::uint8_t> out;
    pushId(out, id);
    put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() & 1U) out.push_back(0);
    return out;
}

std::vector<std::uint8_t> makeList(const char* type,
                                   const std::vector<std::vector<std::uint8_t>>& children) {
    std::vector<std::uint8_t> body;
    pushId(body, type);
    for (const auto& c : children) body.insert(body.end(), c.begin(), c.end());
    return makeChunk("LIST", body);
}

// Builds a minimal valid SF2 with a 64-sample sine wave (looped) so rendering
// produces non-silent finite audio.
std::vector<std::uint8_t> buildPlayableSf2() {
    std::vector<std::uint8_t> phdr;
    pushName(phdr, "Spike Sine"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    pushName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    std::vector<std::uint8_t> pbag; put16(pbag, 0); put16(pbag, 0); put16(pbag, 1); put16(pbag, 0);
    std::vector<std::uint8_t> pgen; put16(pgen, 41); put16(pgen, 0); // instrument=0
    std::vector<std::uint8_t> inst;
    pushName(inst, "Spike Inst"); put16(inst, 0); pushName(inst, "EOI"); put16(inst, 1);
    std::vector<std::uint8_t> ibag; put16(ibag, 0); put16(ibag, 0); put16(ibag, 3); put16(ibag, 0);
    std::vector<std::uint8_t> igen;
    put16(igen, 54); put16(igen, 1); // sampleModes = loop continuously
    put16(igen, 38); put16(igen, static_cast<std::uint16_t>(-1200)); // releaseAmpEnv ~0.5s
    put16(igen, 53); put16(igen, 0); // sampleID = 0

    constexpr std::uint32_t kSamples = 128U;
    std::vector<std::uint8_t> smpl;
    for (std::uint32_t i = 0; i < kSamples; ++i) {
        const float phase = 6.2831853f * static_cast<float>(i) / 64.0f;
        const auto pcm = static_cast<std::int16_t>(std::lround(std::sin(phase) * 20000.0f));
        put16(smpl, static_cast<std::uint16_t>(pcm));
    }

    std::vector<std::uint8_t> shdr;
    pushName(shdr, "Sine128");
    put32(shdr, 0); put32(shdr, kSamples - 1U); put32(shdr, 0); put32(shdr, 64U); put32(shdr, 44100);
    shdr.push_back(60); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    pushName(shdr, "EOS");
    put32(shdr, kSamples); put32(shdr, kSamples); put32(shdr, kSamples); put32(shdr, kSamples); put32(shdr, 44100);
    shdr.push_back(0); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);

    const auto sdta = makeList("sdta", {makeChunk("smpl", smpl)});
    const auto pdta = makeList("pdta", {
        makeChunk("phdr", phdr), makeChunk("pbag", pbag), makeChunk("pmod", std::vector<std::uint8_t>(10)),
        makeChunk("pgen", pgen), makeChunk("inst", inst), makeChunk("ibag", ibag),
        makeChunk("imod", std::vector<std::uint8_t>(10)), makeChunk("igen", igen), makeChunk("shdr", shdr)
    });
    std::vector<std::uint8_t> riffBody;
    pushId(riffBody, "sfbk");
    riffBody.insert(riffBody.end(), sdta.begin(), sdta.end());
    riffBody.insert(riffBody.end(), pdta.begin(), pdta.end());
    std::vector<std::uint8_t> out;
    pushId(out, "RIFF");
    put32(out, static_cast<std::uint32_t>(riffBody.size()));
    out.insert(out.end(), riffBody.begin(), riffBody.end());
    return out;
}

bool check(bool cond, const char* msg) {
    if (!cond) std::fprintf(stderr, "FAIL: %s\n", msg);
    return cond;
}

void printPhase(const char* name, const AllocationSnapshot& d) {
    std::printf("  %-26s alloc=%zu (malloc=%zu realloc=%zu free=%zu) live=%zu\n",
                name, d.allocatorCalls, d.mallocCalls, d.reallocCalls, d.freeCalls, d.liveAllocations);
}

bool runPreallocatedCopyAndRenderTest(const std::vector<std::uint8_t>& sf2) {
    constexpr int kMaxVoices = 16;
    constexpr int kFrames = 128;
    bool ok = true;

    std::printf("[M3-0] Preallocated tsf_copy + tsf_set_max_voices (max=%d)\n", kMaxVoices);
    inpraise::tsf_audit::reset();

    auto s0 = inpraise::tsf_audit::snapshot();
    tsf* tmpl = tsf_load_memory(sf2.data(), static_cast<int>(sf2.size()));
    auto s1 = inpraise::tsf_audit::snapshot();
    printPhase("1a. tsf_load_memory", delta(s0, s1));
    ok = ok && check(tmpl != nullptr, "template SF2 loaded");
    if (!tmpl) return false;

    tsf* clone = tsf_copy(tmpl);
    auto s2 = inpraise::tsf_audit::snapshot();
    printPhase("1b. tsf_copy", delta(s1, s2));
    ok = ok && check(clone != nullptr, "tsf_copy succeeded");
    if (!clone) { tsf_close(tmpl); return false; }

    tsf_set_output(clone, TSF_STEREO_INTERLEAVED, 48000, 0.0f);
    const int preallocOk = tsf_set_max_voices(clone, kMaxVoices);
    auto s3 = inpraise::tsf_audit::snapshot();
    printPhase("1c. tsf_set_max_voices", delta(s2, s3));
    ok = ok && check(preallocOk == 1, "tsf_set_max_voices succeeded");

    // 2. First note-on
    tsf_note_on(clone, 0, 60, 0.8f);
    auto s4 = inpraise::tsf_audit::snapshot();
    printPhase("2. first note-on", delta(s3, s4));
    ok = ok && check(delta(s3, s4).allocatorCalls == 0U, "zero alloc on first note-on");

    // 3. Repeated note-on
    for (int k = 61; k < 68; ++k) tsf_note_on(clone, 0, k, 0.7f);
    auto s5 = inpraise::tsf_audit::snapshot();
    printPhase("3. repeated note-on (x7)", delta(s4, s5));
    ok = ok && check(delta(s4, s5).allocatorCalls == 0U, "zero alloc on repeated note-on");

    // 4. Fill remaining max polyphony (total 16)
    for (int k = 68; k < 76; ++k) tsf_note_on(clone, 0, k, 0.7f);
    auto s6 = inpraise::tsf_audit::snapshot();
    printPhase("4. fill max voices (16)", delta(s5, s6));
    ok = ok && check(delta(s5, s6).allocatorCalls == 0U, "zero alloc filling max voices");

    // 5a. Sustained-only overflow (no voices in release)
    for (int k = 76; k < 80; ++k) tsf_note_on(clone, 0, k, 0.7f);
    auto s7 = inpraise::tsf_audit::snapshot();
    printPhase("5a. overflow (all sustain)", delta(s6, s7));
    ok = ok && check(delta(s6, s7).allocatorCalls == 0U, "zero alloc on sustained overflow");

    // 6. Note-off some voices -> enter release, then trigger stealing
    tsf_note_off(clone, 0, 60);
    tsf_note_off(clone, 0, 61);
    auto s8 = inpraise::tsf_audit::snapshot();
    printPhase("6. note-off (x2)", delta(s7, s8));
    ok = ok && check(delta(s7, s8).allocatorCalls == 0U, "zero alloc on note-off");

    std::array<float, kFrames * 2> buf{};
    tsf_render_float(clone, buf.data(), kFrames, 0);
    tsf_note_on(clone, 0, 80, 0.9f);
    tsf_note_on(clone, 0, 81, 0.9f);
    auto s9 = inpraise::tsf_audit::snapshot();
    printPhase("5b. steal released voices", delta(s8, s9));
    ok = ok && check(delta(s8, s9).allocatorCalls == 0U, "zero alloc on voice stealing");

    // 7. Repeated rendering & output verification
    double peak = 0.0;
    bool allFinite = true;
    for (int block = 0; block < 8; ++block) {
        tsf_render_float(clone, buf.data(), kFrames, 0);
        for (float sample : buf) {
            if (!std::isfinite(sample)) allFinite = false;
            peak = std::max(peak, static_cast<double>(std::fabs(sample)));
        }
    }
    tsf_note_off_all(clone);
    auto s10 = inpraise::tsf_audit::snapshot();
    printPhase("7. render x8 + note_off_all", delta(s9, s10));
    ok = ok && check(delta(s9, s10).allocatorCalls == 0U, "zero alloc on render + note_off_all");
    std::printf("  presets=%d active_voices_before_off=%d rendered_peak=%.6f\n",
                tsf_get_presetcount(clone), tsf_active_voice_count(clone), peak);
    ok = ok && check(allFinite && peak > 1e-4, "rendered audio is finite and non-silent");

    // 8. Shutdown (close clone then template)
    tsf_close(clone);
    tsf_close(tmpl);
    auto s11 = inpraise::tsf_audit::snapshot();
    printPhase("8. shutdown (close both)", delta(s10, s11));
    ok = ok && check(s11.liveAllocations == 0U && s11.invalidFrees == 0U && s11.doubleFrees == 0U,
                     "clean shutdown with zero leaks/invalid/double frees");

    // Verify lazy channel allocation caveat via tsf_channel_set_presetindex
    std::printf("[M3-0] Lazy channel init check (tsf_channel_set_presetindex)\n");
    inpraise::tsf_audit::reset();
    tsf* chFont = tsf_load_memory(sf2.data(), static_cast<int>(sf2.size()));
    tsf_set_max_voices(chFont, kMaxVoices);
    auto c0 = inpraise::tsf_audit::snapshot();
    tsf_channel_set_presetindex(chFont, 0, 0);
    auto c1 = inpraise::tsf_audit::snapshot();
    printPhase("channel_set_preset (1st)", delta(c0, c1));
    ok = ok && check(delta(c0, c1).allocatorCalls > 0U,
                     "confirmed tsf_channel_set_presetindex lazily allocates channels");
    tsf_close(chFont);

    return ok;
}

} // namespace

int main() {
    const auto sf2 = buildPlayableSf2();
    bool ok = runPreallocatedCopyAndRenderTest(sf2);
    if (!ok) {
        std::fprintf(stderr, "tsf_runtime_feasibility_spike: FAILED\n");
        return 1;
    }
    std::printf("TinySoundFont runtime feasibility spike: PASS\n");
    return 0;
}
