#define NOMINMAX
#include <windows.h>
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>
using namespace Steinberg;
using namespace Steinberg::Vst;
void ok(bool b) { if (!b) throw std::runtime_error("host check failed"); }
int main(int argc,char** argv) try {
    ok(argc==4);
    auto dll=LoadLibraryA(argv[1]);
    ok(dll!=nullptr);
    auto init=(bool(*)())GetProcAddress(dll,"InitDll");
    auto factory=(IPluginFactory*(*)())GetProcAddress(dll,"GetPluginFactory");
    ok(init && init() && factory);
    auto f=factory();
    PClassInfo info{};
    IComponent* c{};
    IAudioProcessor* p{};
    ok(f->getClassInfo(0,&info)==0);
    ok(f->createInstance(info.cid,IComponent::iid,(void**)&c)==0);
    HostApplication app;
    ok(c->initialize(&app)==0 && c->queryInterface(IAudioProcessor::iid,(void**)&p)==0);
    IEditController* ec{};
    ok(c->getControllerClassId(info.cid)==kResultOk);
    ok(f->createInstance(info.cid,IEditController::iid,(void**)&ec)==0);
    ok(ec->initialize(&app)==0);
    IConnectionPoint *pc{}, *cc{};
    ok(c->queryInterface(IConnectionPoint::iid,(void**)&pc)==0);
    ok(ec->queryInterface(IConnectionPoint::iid,(void**)&cc)==0);
    ok(cc->connect(pc)==0 && pc->connect(cc)==0);
    auto view=ec->createView(ViewType::kEditor);
    ok(view!=nullptr);
    ViewRect size;
    ok(view->getSize(&size)==0);
    int width=size.getWidth(),height=size.getHeight();
    auto parent=CreateWindowExW(0,L"STATIC",L"Editor test",WS_POPUP,0,0,width,height,nullptr,nullptr,nullptr,nullptr);
    ok(parent && view->attached(parent,kPlatformTypeHWND)==0);
    auto child=GetWindow(parent,GW_CHILD);
    ok(child!=nullptr);
    auto click=[&](int x,int y){SendMessageW(child,WM_LBUTTONDOWN,0,MAKELPARAM(x,y));};
    auto render=[&](const char* name){
        HDC dc=CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        auto& h=bi.bmiHeader;
        h.biSize=sizeof(h);h.biWidth=width;h.biHeight=height;h.biPlanes=1;h.biBitCount=32;
        void* bits{};
        auto bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        auto old=SelectObject(dc,bmp);
        SendMessageW(child,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT);
        GdiFlush();
        BITMAPFILEHEADER header{};
        header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(h);
        header.bfSize=header.bfOffBits+width*height*4;
        std::ofstream stream(std::string(argv[3])+name+".bmp",std::ios::binary);
        stream.write((char*)&header,sizeof(header)).write((char*)&h,sizeof(h)).write((char*)bits,width*height*4);
        ok(stream.good());
        SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    };
    ProcessSetup setup{kRealtime,kSample32,128,48000};
    ok(p->setupProcessing(setup)==0);
    int delay=p->getLatencySamples();
    std::cout<<"latency_samples="<<delay<<std::endl;
    ok(c->setActive(true)==0); p->setProcessing(true);
    std::ifstream file(argv[2],std::ios::binary|std::ios::ate);
    ok(file.good() && file.tellg()>0);
    int n=int(file.tellg())/4;
    ok(delay==4800);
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
        if(i==240*128) click(200,242);
        if(i%1024==0) SendMessageW(child,WM_TIMER,1,0);
        if(i==2000*128) {
            click(200,242);
            render("enhanced");
            click(360,298);
            render("original");
            click(435,354);
            render("seek");
            click(485,400);
            render("clear");
            click(38,164);render("collapsed");
        }
    }
    int changed=0;
    for(int i=0;i<n;++i) changed+=x[i]!=y[i+delay];
    std::cout<<"changed_samples="<<changed<<"/"<<n<<"\n";
    view->removed();view->release();DestroyWindow(parent);
    pc->disconnect(cc);cc->disconnect(pc);pc->release();cc->release();
    ec->terminate();ec->release();
    p->setProcessing(false); c->setActive(false);
    p->release(); c->terminate(); c->release(); f->release();
    ((bool(*)())GetProcAddress(dll,"ExitDll"))();
    FreeLibrary(dll);
    return 0;
} catch(std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}

