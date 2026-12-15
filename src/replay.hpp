#pragma once
#include "capture.hpp"
#include <array>

namespace voice {
struct Replay {
    unsigned cursor=0;
    float amount=0;
    void seek(unsigned pos,bool wet) { cursor=pos; amount=wet?1.f:0.f; }
    unsigned fill(const Capture& clip, unsigned length,bool wet,short* dest,unsigned count) {
        unsigned i=0;
        while(i<count && cursor<length) {
            amount=std::clamp(amount+(wet?1.f:-1.f)/96.f,0.f,1.f);
            auto a=clip.sample(false,cursor), b=clip.sample(true,cursor);
            float v=a+(b-a)*amount;
            dest[i++]=short(std::clamp(v*32768.f,-32768.f,32767.f));
            ++cursor;
        }
        return i;
    }
};
}
