#define NOMINMAX
#include <windows.h>
#include <nvAudioEffects.h>
#include "effects.hpp"
#include <fstream>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <chrono>
#include <fcntl.h>
#include <io.h>
#include "timeline.hpp"

namespace fs = std::filesystem;

static void check(NvAFX_Status status, const char* action) {
    if (status != NVAFX_STATUS_SUCCESS)
        throw std::runtime_error(std::string(action) + ": AFX status " + std::to_string(status));
}

static HMODULE load(const fs::path& path) {
    auto module = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS);
    if (!module) {
        auto code = GetLastError();
        throw std::runtime_error(path.string() + ": Windows error " + std::to_string(code));
    }
    return module; // This short-lived process owns the modules until exit.
}

template<typename F>
static F resolve(HMODULE module, const char* name) {
    auto proc = GetProcAddress(module, name);
    if (!proc) throw std::runtime_error(std::string("Missing export: ") + name);
    return reinterpret_cast<F>(proc);
}

struct Assets {
    fs::path feature, dll, model, profile;
    Assets(const fs::path& root, const voice::Effect& fx) {
        std::string arch="blackwell";
        std::ifstream config(root/"architecture.txt");
        if(config && !(config>>arch)) throw std::runtime_error("Empty architecture.txt");
        if(arch!="blackwell" && arch!="ada" && arch!="ampere" && arch!="turing")
            throw std::runtime_error("Invalid architecture.txt");
        std::string base=fx.selector;
        std::erase(base,'_');
        feature=root/"features"/("nvafx"+base);
        dll=feature/"bin"/("nvafx"+base+".dll");
        auto dir=feature/"models"/arch;
        auto require=[](const fs::path& path) {
            if(!fs::is_regular_file(path)) throw std::runtime_error("Missing: "+path.string());
        };
        require(root/"bin/NVAudioEffects.dll");
        require(dll);
        model=dir/(std::string(fx.selector)+"_48k.trtpkg");
        // Prefer a version-specific package when NGC ships separate denoisers.
        for(auto& entry:fs::directory_iterator(dir)) {
            auto path=entry.path();
            auto name=path.filename().string();
            if(path.extension()!=".trtpkg") continue;
            if(name.starts_with("studio_voice_mic_profiles")) profile=path;
            if(fx.version && name.starts_with("denoiser") && name.find("48k")!=name.npos &&
               name.find("v"+std::to_string(fx.version))!=name.npos) model=path;
        }
        require(model);
        if(fx.profile>=0 && profile.empty()) throw std::runtime_error("Missing Studio Voice mic profile model");
    }
};

int main(int argc, char** argv) try {
    if(argc<2) throw std::runtime_error("Usage: voice_probe ROOT [--list | --effect SLOT | --worker [SLOT]]");
    const auto root=fs::absolute(argv[1]);
    const std::string mode=argc>2?argv[2]:"";
    if(mode=="--list" && argc==3) {
        for(unsigned i=0;i<std::size(voice::effects);++i) {
            const auto& fx=voice::effects[i];
            std::cout<<i<<" "<<fx.selector<<" version="<<fx.version<<" profile="<<fx.profile<<": ";
            try { Assets files(root,fx); std::cout<<"files present\n"; }
            catch(const std::exception& e) { std::cout<<e.what()<<"\n"; }
        }
        return 0;
    }
    const bool worker=mode=="--worker" && (argc==3 || argc==4);
    const bool live=mode=="--shared" && (argc==5 || argc==6);
    if(argc!=2 && !worker && !live && !(argc==4 && mode=="--effect"))
        throw std::runtime_error("Invalid arguments");
    unsigned slot=(argc==4 || argc==6)?std::stoul(argv[argc-1]):0;
    if(slot>=std::size(voice::effects)) throw std::runtime_error("Unknown effect");
    const auto& fx=voice::effects[slot];
    if (worker && (_setmode(_fileno(stdin), _O_BINARY) < 0 ||
                   _setmode(_fileno(stdout), _O_BINARY) < 0))
        throw std::runtime_error("Cannot configure binary pipes");
    const Assets files(root,fx);
    const auto& feature=files.feature;
    const auto core=root/"bin/NVAudioEffects.dll";
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS))
        throw std::runtime_error("Cannot restrict DLL search");
    for (auto& dir : {root/"bin", root/"bin/external/cuda/bin", root/"bin/external/nvtrt/bin",
                      root/"bin/external/openssl/bin", feature/"bin"})
        if (!AddDllDirectory(dir.c_str())) throw std::runtime_error("Cannot add " + dir.string());

    const auto module = load(core);
    load(files.dll);
#define AFX(name) const auto name = resolve<decltype(&NvAFX_##name)>(module, "NvAFX_" #name)
    AFX(CreateEffect);
    AFX(DestroyEffect);
    AFX(SetString);
    AFX(SetU32);
    AFX(GetU32);
    AFX(Load);
    AFX(Run);
#undef AFX
    NvAFX_Handle handle{};
    check(CreateEffect(fx.selector, &handle), "CreateEffect");
    struct Cleanup {
        NvAFX_Handle handle;
        decltype(&NvAFX_DestroyEffect) destroy;
        ~Cleanup() { if (handle) destroy(handle); }
    } cleanup{handle, DestroyEffect};
    const auto path = files.model.string();
    const auto profile = files.profile.string();
    if(fx.version) check(SetU32(handle,NVAFX_PARAM_EFFECT_VERSION,fx.version),"effect_version");
    if(fx.profile>=0) {
        check(SetString(handle,"mic_profile_model",profile.c_str()),"mic_profile_model");
        check(SetU32(handle,"mic_profile_id",fx.profile),"mic_profile_id");
    }
    check(SetString(handle, NVAFX_PARAM_MODEL_PATH, path.c_str()), "model_path");
    check(SetU32(handle, NVAFX_PARAM_INPUT_SAMPLE_RATE, 48000), "input_sample_rate");
    check(Load(handle), "Load");
    auto query = [&](const char* key) {
        unsigned value{};
        check(GetU32(handle, key, &value), key);
        (worker ? std::cerr : std::cout) << key << "=" << value << '\n';
        return value;
    };
    if (query(NVAFX_PARAM_INPUT_SAMPLE_RATE) != 48000 || query(NVAFX_PARAM_OUTPUT_SAMPLE_RATE) != 48000 ||
        query(NVAFX_PARAM_NUM_INPUT_CHANNELS) != 1 || query(NVAFX_PARAM_NUM_OUTPUT_CHANNELS) != 1)
        throw std::runtime_error("Expected 48 kHz mono");
    auto ni = query(NVAFX_PARAM_NUM_SAMPLES_PER_INPUT_FRAME);
    auto no = query(NVAFX_PARAM_NUM_SAMPLES_PER_OUTPUT_FRAME);
    if (!ni || !no || ni > 48000 || no > 48000) throw std::runtime_error("Invalid frame size");
    std::vector<float> input(ni), output(no);
    if ((live || worker) && (ni != 480 || no != 480)) throw std::runtime_error("Expected 480 samples");
    auto process = [&] {
        std::fill(output.begin(), output.end(), NAN);
        const float* in = input.data();
        float* out = output.data();
        const auto start = std::chrono::steady_clock::now();
        check(Run(handle, &in, &out, ni, 1), "Run");
        const std::chrono::duration<double, std::milli> elapsed =
            std::chrono::steady_clock::now() - start;
        for (float x : output) if (!std::isfinite(x)) throw std::runtime_error("Nonfinite output");
        return elapsed.count();
    };
    for (int i = 0; i < 10; ++i) process();
    if (live) {
        auto reset=resolve<decltype(&NvAFX_Reset)>(module,"NvAFX_Reset");
        auto parent=OpenProcess(SYNCHRONIZE,FALSE,std::stoul(argv[4]));
        auto map=OpenFileMappingA(FILE_MAP_ALL_ACCESS,FALSE,argv[3]);
        auto s=static_cast<voice::Shared*>(MapViewOfFile(map,FILE_MAP_ALL_ACCESS,0,0,sizeof(voice::Shared)));
        if(!parent || !s) throw std::runtime_error("Shared worker not connected");
        uint64_t generation=0,next=0,validFrom=0;
        // Sleep(1) can round up to an entire Windows scheduler tick.
        auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!timer) throw std::runtime_error("Cannot create worker timer");
        s->ready=1;
        while(!s->stop.load() && WaitForSingleObject(parent,0)==WAIT_TIMEOUT) {
            auto item=s->requests.front();
            if(!item) {
                LARGE_INTEGER due{};
                due.QuadPart=-5000; // 0.5 ms, only in the worker process
                if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)) break;
                WaitForSingleObject(timer,20);
                continue;
            }
            auto f=*item;
            s->requests.pop();
            if(f.generation!=generation || f.index!=next) {
                if(generation) check(reset(handle),"Reset");
                generation=f.generation;
                validFrom=f.index+fx.lookahead;
            }
            next=f.index+1;
            std::copy(f.samples.begin(),f.samples.end(),input.begin());
            for(float v:input) if(!std::isfinite(v)) throw std::runtime_error("Nonfinite input");
            process();
            if(f.index>=validFrom) {
                std::copy(output.begin(),output.end(),f.samples.begin());
                f.index=f.index-fx.lookahead+voice::modelFrames;
                s->replies.push(f);
            }
        }
        CloseHandle(timer);
        UnmapViewOfFile(s);
        CloseHandle(map);
        CloseHandle(parent);
    } else if (worker) {
        // Blocking diagnostic transport only. Never call from the host audio thread.
        std::cout << "VOICE1\n" << std::flush;
        for (;;) {
            std::cin.read(reinterpret_cast<char*>(input.data()), ni * sizeof(float));
            if (!std::cin.gcount() && std::cin.eof()) break;
            if (!std::cin) throw std::runtime_error("Incomplete input frame");
            for (float x : input) if (!std::isfinite(x)) throw std::runtime_error("Nonfinite input");
            const double ms = process();
            std::cout.write(reinterpret_cast<const char*>(&ms), sizeof(ms));
            std::cout.write(reinterpret_cast<const char*>(output.data()), no * sizeof(float));
            if (!std::cout.flush()) throw std::runtime_error("Worker output failed");
        }
    }
    cleanup.handle = nullptr;
    check(DestroyEffect(handle), "DestroyEffect");
    if (!worker && !live) std::cout << "Processed ten silent frames with finite output\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
