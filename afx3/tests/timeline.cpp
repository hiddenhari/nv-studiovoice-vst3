#include "../src/timeline.hpp"
#include <iostream>
#include <stdexcept>
using namespace voice;
void require(bool b) { if(!b) throw std::runtime_error("timeline mismatch"); }
template<class T> void check() {
    Timeline t;
    Shared s;
    t.reset();
    std::array<T,1024> buf{};
    int n=0;
    for(int repeat=0;repeat<8;++repeat) {
        for(int block:{32,1,128,479,1024,256}) {
            for(int j=0;j<block;++j) buf[j]=T(n+j+1);
            t.process(s,buf.data(),buf.data(),block,false);
            for(int j=0;j<block;++j,++n)
                require(buf[j]==(n<int(latency)?0:n+1-int(latency)));
        }
    }
    require(t.misses>0 && !s.requests.push(Frame{}));
    auto old=t.input.generation;
    t.reset();
    Frame f{};
    f.samples.fill(2);
    f.generation=old;
    f.index=7;
    require(s.replies.push(f));
    for(int j=0;j<10;++j) {
        buf.fill(1);
        t.process(s,buf.data(),buf.data(),480,false);
        for(int i=0;i<480;++i) require(buf[i]==0);
    }
    auto tick=[&](bool bypass,T expected){
        buf.fill(1);
        t.process(s,buf.data(),buf.data(),480,bypass);
        require(buf[479]==expected);
    };
    tick(false,1); // previous generation discarded
    f.generation=t.input.generation;
    require(s.replies.push(f)); // late
    f.index=8;
    require(s.replies.push(f));
    tick(false,2);
    f.index=10;
    require(s.replies.push(f)); // future frame retained
    tick(false,1);
    tick(false,2);
    f.index=11;
    require(s.replies.push(f));
    tick(true,1);
    f.index=12;
    f.samples[4]=NAN;
    require(s.replies.push(f));
    tick(false,1);
    require(t.misses==3);
}
int main(){
    check<float>(); check<double>();
    std::cout<<"Passed: fixed delay, variable blocks, in-place, queue saturation, generation, late/missing/future frames, bypass, NaN\n";
}
