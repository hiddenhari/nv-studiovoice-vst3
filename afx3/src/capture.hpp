#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace voice {
// One writer (audio), one or more UI readers. The top word distinguishes
// takes, so stopping/re-recording can invalidate an in-flight block.
struct Capture {
    static constexpr unsigned limit=15*48000, armed=1u<<30, fallback=1u<<29, mask=fallback-1;
    using State=uint64_t;
    static_assert(std::atomic<State>::is_always_lock_free && std::atomic<float>::is_always_lock_free);
    std::atomic<State> state{};
    std::atomic<float> samples[2][limit]{};
    std::atomic<float> input{}, output{};
    unsigned effect=0;
    enum Status { unavailable, ready, bypassed, recovering, waiting };
    std::atomic<int> status{unavailable};
    std::atomic<unsigned> misses{};
    void clear(bool start=false) {
        State prev=state.load();
        state.store((((prev>>32)+1)<<32) | (start?armed:0u));
    }
    void stop() { state.fetch_and(~State(armed)); }
    // Audio-thread only. Commit once per block, never lock or allocate.
    State before{}, pending{};
    unsigned generation=0,skip=0;
    float inPeak{}, outPeak{};
    void begin(unsigned delay=0) {
        before=pending=state.load();
        if(unsigned(before>>32)!=generation) {
            generation=unsigned(before>>32);
            skip=delay; // Never save speech that entered the plugin before Record.
        }
        inPeak=outPeak=0;
    }
    void tap(float live,float original,float enhanced,bool wet) {
        inPeak=std::max(inPeak,std::abs(live));
        outPeak=std::max(outPeak,std::abs(enhanced));
        if(!(pending&armed)) return;
        if(skip) { --skip; return; }
        unsigned i=pending&mask;
        samples[0][i].store(original,std::memory_order_relaxed);
        samples[1][i].store(enhanced,std::memory_order_relaxed);
        if(!wet) pending|=fallback;
        ++pending;
        if(i+1==limit) pending&=~State(armed);
    }
    void finish() {
        if(before!=pending) state.compare_exchange_strong(before,pending);
        auto meter=[](std::atomic<float>& peak,float v) {
            float old=peak.load();
            if(v>old) peak.store(v);
        };
        meter(input,inPeak);
        meter(output,outPeak);
    }
    float sample(bool wet,unsigned i) const {
        return samples[wet][i].load(std::memory_order_relaxed);
    }
};
}
