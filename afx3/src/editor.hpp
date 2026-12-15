#pragma once
#include "link.hpp"
#include "replay.hpp"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "effects.hpp"
#include <commctrl.h>
#include <mmsystem.h>
#include <objidl.h>
#include <gdiplus.h>
#include <commdlg.h>
#pragma comment(lib,"comdlg32.lib")
#include <vector>
#include <cstring>
#include <cwchar>

namespace voice {
// The editor alone owns the preview device. No preview samples enter the host.
struct Preview {
    struct Block { WAVEHDR h{}; short pcm[960]{}; };
    Block blocks[4]{};
    HWAVEOUT device{};
    Replay stream;
    unsigned next=0, start=0;
    bool error=false;
    ~Preview(){ close(); }
    void close() {
        if(!device) return;
        waveOutReset(device);
        for(auto& b:blocks) if(b.h.dwFlags&WHDR_PREPARED)
            waveOutUnprepareHeader(device,&b.h,sizeof(b.h));
        waveOutClose(device);
        device=nullptr;
    }
    void play(unsigned at,bool wet) {
        close();
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,1,48000,96000,2,16,0};
        next=0;
        start=at;
        stream.seek(at,wet);
        error=waveOutOpen(&device,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR;
        if(error) device=nullptr;
    }
    unsigned tick(const Capture& clip,unsigned length,bool wet) {
        for(int i=0;i<4 && stream.cursor<length;++i) {
            auto& b=blocks[next];
            if(b.h.dwFlags&WHDR_INQUEUE) break;
            if(b.h.dwFlags&WHDR_PREPARED) waveOutUnprepareHeader(device,&b.h,sizeof b.h);
            b.h={};
            b.h.lpData=reinterpret_cast<char*>(b.pcm);
            b.h.dwBufferLength=2*stream.fill(clip,length,wet,b.pcm,960);
            if(waveOutPrepareHeader(device,&b.h,sizeof b.h) ||
               waveOutWrite(device,&b.h,sizeof b.h)) {
                error=true; close(); return 0;
            }
            next=(next+1)%4;
        }
        bool queued=false;
        for(auto& b:blocks) queued|=(b.h.dwFlags&WHDR_INQUEUE)!=0;
        if(!queued) {close(); return 0;}
        MMTIME time{};
        time.wType=TIME_SAMPLES;
        if(waveOutGetPosition(device,&time,sizeof time)==0 && time.wType==TIME_SAMPLES)
            return std::min(length,start+unsigned(time.u.sample));
        return stream.cursor;
    }
};

struct Editor final : Steinberg::Vst::EditorView {
    static constexpr int W=552,H=484;
    Link::Clip& clip;
    Preview player;
    HWND win{};
    ULONG_PTR token{};
    bool wet=true;
    unsigned pos=0;
    unsigned ticks=0;
    float levels[2]{};
    Editor(Steinberg::Vst::EditController* c,Link::Clip& source):EditorView(c),clip(source) {
        rect=Steinberg::ViewRect(0,0,W,H);
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token,&input,nullptr);
    }
    ~Editor() override {
        detach();
        if(token) Gdiplus::GdiplusShutdown(token);
    }
    Steinberg::tresult PLUGIN_API isPlatformTypeSupported(Steinberg::FIDString t) override {
        return t && !strcmp(t,Steinberg::kPlatformTypeHWND)?Steinberg::kResultTrue:Steinberg::kResultFalse;
    }
    Steinberg::tresult PLUGIN_API attached(void* parent,Steinberg::FIDString type) override {
        if(!parent || win || isPlatformTypeSupported(type)!=Steinberg::kResultTrue || !token)
            return Steinberg::kResultFalse;
        win=CreateWindowExW(0,L"STATIC",L"Studio Voice",WS_CHILD|WS_VISIBLE|SS_NOTIFY,
                            0,0,W,H,(HWND)parent,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!win || !SetWindowSubclass(win,proc,1,(DWORD_PTR)this)) {
            detach();return Steinberg::kResultFalse;
        }
        SetTimer(win,1,15,nullptr);
        return EditorView::attached(parent,type);
    }
    void detach() {
        player.close();
        if(clip) clip->stop();
        if(win) DestroyWindow(win);
        win=nullptr;
    }
    Steinberg::tresult PLUGIN_API removed() override { detach();return EditorView::removed(); }
    static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) {
        auto& e=*reinterpret_cast<Editor*>(ref);
        switch(m) {
        case WM_ERASEBKGND:return 1;
        case WM_PRINTCLIENT:e.paint((HDC)w);return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            auto dc=BeginPaint(h,&ps);e.paint(dc);EndPaint(h,&ps);return 0;
        }
        case WM_LBUTTONDOWN:e.click(LOWORD(l),HIWORD(l));InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_TIMER:
            if(w!=1) break;
            e.tick();
            if(++e.ticks%2==0) InvalidateRect(h,nullptr,FALSE);
            return 0;
        case WM_NCDESTROY:
            KillTimer(h,1);
            RemoveWindowSubclass(h,proc,id);
            e.win=nullptr;
            e.player.close();
            if(e.clip) e.clip->stop();
            break;
        }
        return DefSubclassProc(h,m,w,l);
    }
    void tick() {
        if(!clip) return;
        levels[0]=std::max(clip->input.exchange(0),levels[0]*.89f);
        levels[1]=std::max(clip->output.exchange(0),levels[1]*.89f);
        if(player.device) pos=player.tick(*clip,clip->state.load()&Capture::mask,wet);
    }
    bool expanded=true, saveError=false;
    static constexpr int rows=214, rowH=56, button=200, wave=230, width=258;
    // Snapshot on the editor thread before entering the modal save dialog.
    void save(unsigned n) {
        std::vector<short> data(n*2);
        for(unsigned i=0;i<n;++i)
            for(int k=0;k<2;++k)
                data[i*2+k]=short(std::clamp(clip->sample(k!=0,i),-1.f,1.f)*32767);
        wchar_t path[MAX_PATH]=L"Microphone test.wav";
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=win;
        dialog.lpstrFile=path;
        dialog.nMaxFile=MAX_PATH;
        dialog.lpstrFilter=L"Stereo WAV (left: input, right: output)\0*.wav\0";
        dialog.lpstrDefExt=L"wav";
        dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if(!GetSaveFileNameW(&dialog)) {saveError=CommDlgExtendedError()!=0;return;}
        DWORD header[]={0x46464952,36+4*n,0x45564157,0x20746d66,16,0x00020001,
                        48000,192000,0x00100004,0x61746164,4*n};
        HANDLE file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        saveError=true;
        if(file==INVALID_HANDLE_VALUE) return;
        DWORD count{};
        saveError=!(WriteFile(file,header,sizeof header,&count,nullptr) && count==sizeof header &&
                    WriteFile(file,data.data(),4*n,&count,nullptr) && count==4*n);
        if(!CloseHandle(file)) saveError=true;
    }
    void click(int x,int y) {
        if(x>=440 && x<528 && y>=21 && y<59) {
            auto c=getController();
            double v=c->getParamNormalized(1)>.5?0.:1.;
            c->beginEdit(1); c->setParamNormalized(1,v); c->performEdit(1,v); c->endEdit(1);
            return;
        }
        if(x<24 || x>=528) return;
        if(y>=144 && y<184) { expanded=!expanded;return; }
        if(!expanded || !clip) return;
        auto state=clip->state.load();
        unsigned n=state&Capture::mask;
        bool rec=state&Capture::armed;
        if(y>=rows && y<rows+3*rowH) {
            int row=(y-rows)/rowH;
            bool icon=std::abs(x-button)<=21;
            if(!row && icon) {
                if(rec) clip->stop();
                else if(clip->status==Capture::ready && getController()->getParamNormalized(1)<.5) {
                    player.close();player.error=saveError=false;pos=0;clip->clear(true);
                }
            } else if(row && n && !rec) {
                bool output=row==2;
                if(icon) {
                    if(player.device && wet==output) player.close();
                    else {
                        wet=output;
                        if(!player.device) player.play(pos>=n?0:pos,wet);
                    }
                } else if(x>=wave && x<wave+width) {
                    wet=output;
                    pos=unsigned(uint64_t(x-wave)*n/width);
                    if(player.device) player.play(pos,wet);
                }
            }
        } else if(y>=382 && y<419 && n && !rec) {
            if(x>=40 && x<258) save(n);
            else if(x>=390 && x<512) {
                player.close();pos=0;
                if(x>=452) {clip->clear();player.error=saveError=false;}
            }
        }
        tick();
    }
    void paint(HDC dc);
};
}
inline void voice::Editor::paint(HDC dc) {
    using namespace Gdiplus;
    Bitmap image(W,H,PixelFormat32bppPARGB);
    Graphics g(&image);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    constexpr ARGB bg=0xff1a1a1a, panel=0xff282828, edge=0xff383838, dim=0xffb4b4b4,
                   ink=0xffdedede, green=0xff76b900, disabled=0xff686868, red=0xffff7768;
    g.Clear(bg);
    auto box=[&](int x,int y,int w,int h,ARGB color) {
        SolidBrush b(color);
        g.FillRectangle(&b,x,y,w,h);
    };
    auto label=[&](const wchar_t* s,int x,int y,int w,int h,int size,ARGB color,bool bold=false,bool center=false) {
        Font font(L"Segoe UI",float(size),bold?FontStyleBold:FontStyleRegular,UnitPixel);
        StringFormat fmt;
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        SolidBrush b(color);
        g.DrawString(s,-1,&font,RectF(float(x),float(y),float(w),float(h)),&fmt,&b);
    };
    auto st=clip?clip->state.load():0;
    unsigned n=st&Capture::mask;
    bool rec=st&Capture::armed;
    bool on=getController()->getParamNormalized(1)<.5;
    int mode=clip?clip->status.load():Capture::unavailable;
    bool ready=mode==Capture::ready && on;
    const wchar_t* status=!clip?L"Controller disconnected":mode==Capture::unavailable?L"Check model / GPU / 48 kHz mono":
        mode==Capture::recovering?L"Recovering  /  dry output":!on || mode==Capture::bypassed?L"Bypassed":
        ready?L"Engine active":L"Waiting for audio";
    box(0,0,W,72,panel);
    label(L"MICROPHONE EFFECTS",22,6,350,23,14,green,true);
    label(clip?effects[clip->effect].title:L"NV Audio Effects",21,25,410,38,23,ink,true);
    SolidBrush track(on?green:disabled),thumb(ink);
    g.FillEllipse(&track,484,26,20,20);
    box(494,26,24,20,on?green:disabled);
    g.FillEllipse(&track,508,26,20,20);
    g.FillEllipse(&thumb,on?510:486,28,16,16);
    wchar_t buf[120]{};
    for(int k=0;k<2;++k) {
        int y=78+k*28;
        label(k?L"Output":L"Input",22,y,70,26,13,dim);
        float db=20*std::log10(std::max(levels[k],1e-5f));
        for(int i=0;i<37;++i)
            box(92+i*10,y+10,8,6,db>=-60+i*1.66f?(i>=35?red:i>=27?0xffe5a344:green):edge);
        if(db<-60) wcscpy_s(buf,L"---");
        else swprintf_s(buf,L"%.1f",db);
        label(buf,466,y,62,26,13,ink,false,true);
    }
    Pen border(edge),arrow(ink,2);
    g.DrawRectangle(&border,24,144,503,expanded?289:40);
    if(expanded) {
        g.DrawLine(&arrow,34,162,38,166);g.DrawLine(&arrow,38,166,42,162);
    } else {
        g.DrawLine(&arrow,36,160,40,164);g.DrawLine(&arrow,40,164,36,168);
    }
    label(L"Test microphone effects",48,144,295,40,16,ink,true);
    if(rec || n) {
        unsigned time=rec?n:pos;
        swprintf_s(buf,L"%02u.%u s   /   %02u.%u s",time/48000,time/4800%10,
                   rec?15:n/48000,rec?0:n/4800%10);
        label(buf,360,144,150,40,13,rec?red:dim,false,true);
    }
    if(expanded) {
        label(L"Record up to 15 seconds to hear how this effect changes your audio.",
              42,178,470,28,13,dim);
        g.DrawRectangle(&border,44,rows,463,3*rowH);
        bool playable=n && !rec;
        for(int row=0;row<3;++row) {
            int top=rows+row*rowH, y=top+rowH/2;
            if(row) box(45,top,462,1,edge);
            label(row==0?L"Record speech":row==1?L"Input audio":L"Output audio",
                  62,top,116,rowH,14,ink);
            if(!row) {
                ARGB color=rec?red:ready?ink:disabled;
                Pen ring(color,2);
                g.DrawEllipse(&ring,button-13,y-13,26,26);
                SolidBrush dot(color);
                if(rec) box(button-6,y-6,12,12,color);
                else g.FillEllipse(&dot,button-7,y-7,14,14);
                if(rec) label(L"Recording",wave,top,width,rowH,13,red);
                continue;
            }
            bool output=row==2, playing=player.device && wet==output;
            if(playing) {
                box(button-5,y-7,4,14,green);box(button+2,y-7,4,14,green);
            } else {
                Pen play(playable?ink:dim,1.5f);
                Point points[]={{button-4,y-7},{button+8,y},{button-4,y+7}};
                g.DrawPolygon(&play,points,3);
            }
            box(wave,y-16,width,32,0xff1f1f1f);
            if(!n) continue;
            constexpr unsigned bars=width/3;
            for(unsigned i=0;i<bars;++i) {
                float peak=0;
                unsigned a=n*i/bars,b=n*(i+1)/bars;
                for(unsigned j=a;j<b;j+=std::max(1u,(b-a)/96))
                    peak=std::max(peak,std::abs(clip->sample(output,j)));
                int h=std::clamp(int(15*std::sqrt(std::min(1.f,peak))),1,15);
                box(wave+i*3,y-h,2,2*h,a<pos?ink:output?green:dim);
            }
            if(!rec) box(wave+int((width-1ull)*pos/n),y-16,1,32,ink);
        }
        ARGB action=playable?dim:disabled;
        Pen download(action);
        g.DrawLine(&download,52,392,52,403);
        g.DrawLine(&download,47,398,52,403);g.DrawLine(&download,52,403,57,398);
        box(45,407,15,1,action);
        label(L"Save recorded audio samples",69,383,230,34,13,action);
        if(playable) {
            label(L"Stop",390,383,62,34,13,ink,false,true);
            label(L"Clear",452,383,60,34,13,ink,false,true);
        }
        label(saveError?L"Could not save WAV":player.error?L"Default output unavailable":
              (st&Capture::fallback)?L"Take includes dry fallback or bypass":
              L"Preview only   /   Windows default output",42,410,462,20,12,
              saveError||player.error?red:dim);
    }
    box(26,458,8,8,ready?green:dim);
    label(status,44,445,245,32,13,dim,true);
    if(clip && mode!=Capture::unavailable) {
        swprintf_s(buf,L"48 kHz    /    100 ms    /    %u missed",clip->misses.load());
        label(buf,290,445,242,32,13,dim,false,true);
    }
    Graphics target(dc);
    target.DrawImage(&image,0,0);
}

