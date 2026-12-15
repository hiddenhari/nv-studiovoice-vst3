#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace voice {
// One per channel. Configure only while suspended. Empty history = no worker.
template<class T> class DryPath {
    std::vector<T> history;
    std::size_t cursor = 0;
public:
    void prepare(std::size_t latency) {
        history.assign(latency, T{});
        cursor = 0;
    }
    void reset() noexcept {
        std::fill(history.begin(), history.end(), T{});
        cursor = 0;
    }
    void process(const T* in, T* out, int count, bool silent) noexcept {
        if (history.empty()) {
            if (silent) std::fill_n(out, count, T{});
            else if (in != out) std::copy_n(in, count, out);
            return;
        }
        for (int i = 0; i < count; ++i) {
            const T sample = silent ? T{} : in[i];
            out[i] = history[cursor];
            history[cursor] = sample;
            if (++cursor == history.size()) cursor = 0;
        }
    }
};
}
