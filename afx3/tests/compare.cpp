#include "../src/timeline.hpp"
#include "../src/replay.hpp"
#include <memory>
#include <iostream>
#include <stdexcept>

using namespace voice;
static void check(bool b) { if(!b) throw std::runtime_error("comparison mismatch"); }

int main() {
    auto clip=std::make_unique<Capture>();
    Timeline t;
    Shared s;
    t.reset();
    std::array<float,480> x{},y{},reference{};
    clip->clear(true);
    for(unsigned j=0;j<12;++j) {
        if(j==10) {
            Frame f{}; f.index=7;f.generation=t.input.generation;
            f.samples.fill(-.25f);
            check(s.replies.push(f));
        }
        x.fill((j+1)/8.f);
        t.process(s,x.data(),y.data(),480,false,clip.get());
        if(j==10) reference=y;
    }
    clip->stop();
    check((clip->state&Capture::mask)==960 && (clip->state&Capture::fallback));
    for(int i=0;i<480;++i) {
        check(clip->sample(false,i)==.125f && clip->sample(true,i)==reference[i]);
        check(clip->sample(false,i+480)==.25f && clip->sample(true,i+480)==.25f);
    }
    Replay r;
    std::array<short,960> pcm;
    check(r.fill(*clip,960,false,pcm.data(),128)==128 && pcm[100]==4096);
    check(r.fill(*clip,960,true,pcm.data(),128)==128 && r.cursor==256 && pcm[127]==-8192);
    r.seek(479,false);
    check(r.fill(*clip,960,false,pcm.data(),960)==481 && pcm[0]==4096 && pcm[1]==8192);
    clip->clear(true);
    clip->begin();
    clip->tap(1,1,1,true);
    clip->clear();
    clip->finish();
    check((clip->state&Capture::mask)==0);
    clip->clear(true);
    clip->begin();
    for(unsigned i=0;i<Capture::limit+1000;++i) clip->tap(.1f,.1f,.2f,true);
    clip->finish();
    check((clip->state&Capture::mask)==Capture::limit && !(clip->state&Capture::armed));
    std::cout<<"Aligned tap, fallback, A/B transition, seek, EOF, concurrent clear and 15s limit passed\n";
}
