#pragma once
#include "capture.hpp"
#include <memory>
#include <map>
#include <mutex>
#include <string>

namespace voice {
// Match VST3 components via a message, not their creation order. No raw
// pointers in messages. Bridged hosts in another process get a disconnected UI.
struct Link {
    using Clip=std::shared_ptr<Capture>;
    inline static std::mutex lock;
    inline static std::map<std::string,std::weak_ptr<Capture>> clips;
    inline static std::atomic<unsigned long long> serial{};
    Clip clip=std::make_shared<Capture>();
    std::string id="voice.clip."+std::to_string(++serial);
    Link() { std::lock_guard guard(lock); clips[id]=clip; }
    ~Link() { std::lock_guard guard(lock); clips.erase(id); }
    static Clip find(const char* key) {
        std::lock_guard guard(lock);
        auto it=clips.find(key);
        return it==clips.end()?nullptr:it->second.lock();
    }
};
}
