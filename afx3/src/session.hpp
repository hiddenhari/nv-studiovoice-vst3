#pragma once
#include "timeline.hpp"
#include <windows.h>
#include <string>
#include <new>
#include <thread>

namespace voice {
// The mapping and published latency stay fixed from open through close.
// Only the supervisor touches the process handle after startup.
struct Session {
    Shared* shared{};
    bool active=false;
    Session()=default;
    Session(const Session&)=delete;
    ~Session(){ close(); }

    void close() noexcept {
        active=false;
        closing=true;
        if(supervisor.joinable()) supervisor.join();
        if(!retire()) {
            CloseHandle(child);
            child=nullptr;
        }
        if(shared) { UnmapViewOfFile(shared); shared=nullptr; }
        if(mapping) { CloseHandle(mapping); mapping=nullptr; }
    }
    void open(unsigned selection=0) noexcept {
        close();
        effect=selection;
        closing=false;
        try {
            if(createMapping() && launch()) {
                supervisor=std::thread([this]{ supervise(); });
                active=true;
            }
        } catch(...) { active=false; }
        if(!active) close();
    }

private:
    unsigned effect{};
    HANDLE mapping{},child{};
    wchar_t name[48]{};
    std::atomic<bool> closing{false};
    std::thread supervisor;

    bool createMapping() {
        GUID id{};
        if(FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,name,48)) return false;
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),name);
        if(!mapping || GetLastError()==ERROR_ALREADY_EXISTS) return false;
        auto view=MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared));
        if(!view) return false;
        shared=new(view) Shared{};
        return true;
    }
    bool launch() {
        shared->stop=0;
        shared->ready=0;
        std::wstring cmd=L"\"" VOICE_EXE L"\" \"" VOICE_ROOT L"\" --shared ";
        cmd+=name;
        cmd+=L" "+std::to_wstring(GetCurrentProcessId());
        if(effect) cmd+=L" "+std::to_wstring(effect);
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        PROCESS_INFORMATION pi{};
        if(!CreateProcessW(VOICE_EXE,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                           nullptr,nullptr,&startup,&pi)) return false;
        CloseHandle(pi.hThread);
        child=pi.hProcess;
        auto deadline=GetTickCount64()+10000;
        while(!closing && GetTickCount64()<deadline) {
            if(WaitForSingleObject(child,10)!=WAIT_TIMEOUT) return false;
            if(shared->ready.load()) {
                shared->recovering=0;
                return true;
            }
        }
        return false;
    }
    bool retire() noexcept {
        if(!child) return true;
        shared->stop=1;
        if(WaitForSingleObject(child,250)!=WAIT_OBJECT_0) {
            // Only terminate the private worker created by this session.
            TerminateProcess(child,1);
            if(WaitForSingleObject(child,1000)!=WAIT_OBJECT_0) return false;
        }
        CloseHandle(child);
        child=nullptr;
        return true;
    }
    void supervise() noexcept {
        unsigned failures=0;
        while(!closing) {
            auto started=GetTickCount64();
            auto progress=started;
            auto& q=shared->requests;
            unsigned tail=q.tail.load();
            while(!closing && WaitForSingleObject(child,25)==WAIT_TIMEOUT) {
                const auto now=GetTickCount64();
                const auto consumed=q.tail.load();
                // An idle host is not a hung worker.
                if(consumed!=tail || consumed==q.head.load()) progress=now;
                tail=consumed;
                if(now-progress>=750) break;
            }
            if(closing) return;
            shared->recovering=1;
            if(GetTickCount64()-started>=5000) failures=0;
            while(!closing) {
                // Never introduce a second queue consumer before the old one is gone.
                if(!retire()) return;
                q.tail.store(q.head.load());
                unsigned delay=250u<<std::min(failures,4u);
                if(failures<5) ++failures;
                auto until=GetTickCount64()+delay;
                while(!closing && GetTickCount64()<until) Sleep(10);
                if(closing) return;
                try { if(launch()) break; } catch(...) {}
            }
        }
    }
};
}
