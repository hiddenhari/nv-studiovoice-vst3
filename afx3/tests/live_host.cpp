#define NOMINMAX
#include <windows.h>
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/base/ipluginbase.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>
#include <set>
#include <string>
#include "../src/effects.hpp"
#include "pluginterfaces/vst/ivsteditcontroller.h"
using namespace Steinberg;
using namespace Steinberg::Vst;
void ok(bool b) { if (!b) throw std::runtime_error("host check failed"); }
int main(int argc,char** argv) try {
    bool scan=argc==3 && std::string(argv[2])=="--scan";
    ok(scan || argc==4 || argc==5);
    auto dll=LoadLibraryA(argv[1]);
    ok(dll!=nullptr);
    auto init=(bool(*)())GetProcAddress(dll,"InitDll");
    auto factory=(IPluginFactory*(*)())GetProcAddress(dll,"GetPluginFactory");
    ok(init && init() && factory);
    auto f=factory();
    PClassInfo info{};
    if(scan) {
        std::set<std::string> ids;
        ok(f->countClasses()==std::size(voice::effects)+1);
        for(int i=0;i<f->countClasses()-1;++i) {
            ok(f->getClassInfo(i,&info)==0);
            ok(ids.emplace(info.cid,sizeof(info.cid)).second);
            IComponent* component{};
            ok(f->createInstance(info.cid,IComponent::iid,(void**)&component)==0);
            TUID controller{};
            ok(component->getControllerClassId(controller)==0);
            IEditController* editor{};
            ok(f->createInstance(controller,IEditController::iid,(void**)&editor)==0);
            std::cout<<i<<": "<<info.name<<"\n";
            editor->release();
            component->release();
        }
        f->release();
        ((bool(*)())GetProcAddress(dll,"ExitDll"))();
        FreeLibrary(dll);
        return 0;
    }
    IComponent* c{};
    IAudioProcessor* p{};
    ok(f->getClassInfo(argc==5?std::stoi(argv[4]):0,&info)==0);
    std::cout<<"effect="<<info.name<<"\n";
    ok(f->createInstance(info.cid,IComponent::iid,(void**)&c)==0);
    ok(c->initialize(nullptr)==0 && c->queryInterface(IAudioProcessor::iid,(void**)&p)==0);
    ProcessSetup setup{kRealtime,kSample32,128,48000};
    ok(p->setupProcessing(setup)==0);
    int delay=p->getLatencySamples();
    std::cout<<"latency_samples="<<delay<<std::endl;
    ok(c->setActive(true)==0); p->setProcessing(true);
    std::ifstream file(argv[2],std::ios::binary|std::ios::ate);
    ok(file.good() && file.tellg()>0);
    int n=int(file.tellg())/4;
    int total=n+delay;
    std::vector<float> x(total),y(total);
    ok(bool(file.seekg(0).read((char*)x.data(),n*4)));
    AudioBusBuffers a{},b{};
    a.numChannels=b.numChannels=1;
    ProcessData data{};
    data.numInputs=data.numOutputs=1;
    data.inputs=&a;data.outputs=&b;
    data.symbolicSampleSize=kSample32;
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<total;i+=128){
        if(delay) std::this_thread::sleep_until(start+std::chrono::microseconds(1000000LL*i/48000));
        float* in=x.data()+i;
        float* out=y.data()+i;
        a.channelBuffers32=&in;b.channelBuffers32=&out;
        data.numSamples=std::min(128,total-i);
        ok(p->process(data)==0);
    }
    int changed=0;
    for(int i=0;i<n;++i) changed+=x[i]!=y[i+delay];
    std::cout<<"changed_samples="<<changed<<"/"<<n<<"\n";
    ok(bool(std::ofstream(argv[3],std::ios::binary).write((char*)y.data(),total*4)));
    p->setProcessing(false); c->setActive(false);
    p->release(); c->terminate(); c->release(); f->release();
    ((bool(*)())GetProcAddress(dll,"ExitDll"))();
    FreeLibrary(dll);
    return 0;
} catch(std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}

