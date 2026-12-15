#define NOMINMAX
#include <windows.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>
#include "session.hpp"

using namespace voice;
using Clock=std::chrono::steady_clock;
#ifndef GPU_TEST
// Only this test executable recognizes fault markers. No fault controls in the plugin.
int simulate(const char* name) {
    auto map=OpenFileMappingA(FILE_MAP_ALL_ACCESS,FALSE,name);
    auto s=static_cast<Shared*>(MapViewOfFile(map,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
    if(!s) return 2;
    s->ready=1;
    auto end=Clock::now()+std::chrono::seconds(15);
    while(!s->stop && Clock::now()<end) {
        auto p=s->requests.front();
        if(!p) { Sleep(1); continue; }
        Frame f=*p;
        s->requests.pop();
        if(f.samples[0]==-1) return 31;
        if(f.samples[0]==-2) { Sleep(10000); return 32; }
        f.samples.fill(0.75f);
        if(f.index>=modelFrames) s->replies.push(f);
    }
    return 0;
}
#endif

int main(int argc,char** argv) {
#ifndef GPU_TEST
    if(argc==5) return simulate(argv[3]);
#endif
    std::vector<float> x(600*frameSize,0.125f);
    if(argc==2) {
        std::ifstream in(argv[1],std::ios::binary);
        if(!in.read(reinterpret_cast<char*>(x.data()),x.size()*sizeof(float))) return 2;
    }
    Session session;
    session.open();
    if(!session.active) return 3;
    auto* original=session.shared;
    Timeline t;
    t.reset();
    std::array<float,frameSize> out;
    int wetBefore=0, dryDuring=0, wetAfter=0, wetEnd=0;
    int secondDry=0, secondWet=0, stallDry=0, firstReturn=-1;
    auto start=Clock::now();
    for(int i=0;i<600;++i) {
        std::this_thread::sleep_until(start+std::chrono::milliseconds(i*10));
        if(!session.active || original!=session.shared) return 4;
        auto src=x.data()+i*frameSize;
#ifdef GPU_TEST
        if(i==100) original->stop=1; // request orderly exit of just this instance's GPU worker
#else
        if(i==100 || i==200) *src=-1;
        if(i==300) *src=-2;
#endif
        t.process(*original,src,out.data(),frameSize,false);
        for(auto v:out) if(!std::isfinite(v)) return 5;
        if(i<10) continue;
        bool dry=std::equal(out.begin(),out.end(),src-latency);
        if(!t.available && !dry) return 6;
        if(i<100) wetBefore+=!dry;
        if(i>=110 && i<120) dryDuring+=dry;
        if(i>=160 && i<200) wetAfter+=!dry;
        if(i>=120 && !dry && firstReturn<0) firstReturn=(i-100)*10;
        if(i>=210 && i<240) secondDry+=dry;
        if(i>=275 && i<300) secondWet+=!dry;
        if(i>=310 && i<400) stallDry+=dry;
        if(i>=550) wetEnd+=!dry;
#ifndef GPU_TEST
        if(!dry && out.back()!=0.75f) return 7;
#endif
    }
    std::cout<<"wet_before="<<wetBefore<<"/90 dry_during="<<dryDuring
             <<"/10 wet_early="<<wetAfter<<"/40 wet_end="<<wetEnd<<"/50 misses="<<t.misses
             <<" first_recovery_audio_ms="<<firstReturn<<"\n";
    session.close();
#ifndef GPU_TEST
    std::cout<<"second_dry="<<secondDry<<"/30 second_wet="<<secondWet
             <<"/25 stall_dry="<<stallDry<<"/90\n";
    if(wetAfter<20 || secondDry<20 || secondWet<10 || stallDry<80) return 9;
    // Close while the supervisor is in backoff and reuse the same instance.
    for(int i=0;i<3;++i) {
        session.open();
        if(!session.active) return 10;
        session.shared->stop=1;
        Sleep(80);
        auto before=Clock::now();
        session.close();
        if(Clock::now()-before>std::chrono::seconds(2)) return 11;
    }
    std::cout<<"close/reopen cycles passed=3\n";
#endif
    return wetBefore>=60 && dryDuring>=5 && wetEnd>=35 ? 0 : 8;
}
