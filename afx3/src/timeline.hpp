#pragma once
#include "capture.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace voice {
constexpr unsigned frameSize=480, modelFrames=7, delayFrames=10;
constexpr unsigned latency=delayFrames*frameSize;
struct Frame {
    uint64_t generation{}, index{};
    std::array<float,frameSize> samples{};
};

// Single producer, single consumer, same Windows x64 build on both sides.
static_assert(std::atomic<unsigned>::is_always_lock_free);
struct Queue {
    std::array<Frame,16> frames{};
    std::atomic<unsigned> head{}, tail{};
    bool push(const Frame& f) {
        unsigned h=head.load(std::memory_order_relaxed);
        if(h-tail.load(std::memory_order_acquire)>=frames.size()) return false;
        frames[h%frames.size()]=f;
        head.store(h+1,std::memory_order_release);
        return true;
    }
    const Frame* front() const {
        unsigned t=tail.load(std::memory_order_relaxed);
        return t==head.load(std::memory_order_acquire)?nullptr:&frames[t%frames.size()];
    }
    void pop() { tail.store(tail.load(std::memory_order_relaxed)+1,std::memory_order_release); }
};
struct Shared {
    std::atomic<unsigned> ready{}, stop{};
    Queue requests, replies;
    std::atomic<unsigned> recovering{};
};

struct Timeline {
    Frame input{}, wet{};
    std::array<double,latency> dry{};
    unsigned pos=0, cursor=0;
    uint64_t misses=0;
    bool available=false;
    float mix=0;
    void reset() {
        ++input.generation;
        input.index=pos=cursor=0;
        dry.fill(0);
        available=false;
        mix=0;
        misses=0;
    }
    void select(Queue& replies) {
        available=false;
        if(input.index<delayFrames) return;
        // Workers normalize reply tags to original frame + modelFrames.
        const auto wanted=input.index-delayFrames+modelFrames;
        for(unsigned i=0;i<replies.frames.size();++i) {
            auto f=replies.front();
            if(!f || (f->generation==input.generation && f->index>wanted)) break;
            if(f->generation==input.generation && f->index==wanted) {
                wet=*f;
                available=true;
                for(float v:wet.samples) if(!std::isfinite(v)) available=false;
            }
            replies.pop();
            if(available) break;
        }
        if(!available) ++misses;
    }
    template<class T> void process(Shared& s,const T* x,T* y,int n,bool bypass,Capture* clip=nullptr) {
        if(clip) clip->begin(latency);
        for(int i=0;i<n;++i) {
            if(pos==0) select(s.replies);
            double v=x?x[i]:0;
            double original=dry[cursor];
            dry[cursor]=v;
            cursor=(cursor+1)%latency;
            input.samples[pos]=float(v);
            if(!available) mix=0;
            else if(bypass) mix=std::max(0.f,mix-1.f/96);
            else mix=std::min(1.f,mix+1.f/96);
            y[i]=T(mix==0?original:original+mix*(wet.samples[pos]-original));
            if(clip) clip->tap(float(v),float(original),float(y[i]),available && !bypass);
            if(++pos==frameSize) {
                if(!s.recovering.load()) s.requests.push(input); // A full queue creates a detectable index gap.
                ++input.index;
                pos=0;
            }
        }
        if(clip) clip->finish();
    }
};
}
