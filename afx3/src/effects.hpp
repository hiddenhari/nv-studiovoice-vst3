#pragma once
#include <iterator>
namespace voice {
struct Effect {
    const wchar_t* title;
    const char* selector;
    unsigned version;
    int profile;
    unsigned lookahead;
};
inline constexpr Effect effects[]={
#define FX(i,title,key,v,m,d) {L##title,key,v,m,d},
#include "effects.inc"
#undef FX
};
}
