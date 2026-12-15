#include "../src/dry.hpp"
#include <array>
#include <iostream>
#include <stdexcept>

template<class T>
void check() {
    voice::DryPath<T> line;
    std::array<T, 1024> input{}, output{};
    for (int delay : {0, 1, 479, 1440}) {
        line.prepare(delay);
        int pos = 0;
        for (int block : {32, 64, 511, 128, 1024, 1, 256, 1024, 1024}) {
            bool silent = block == 128;
            bool inplace = block != 511 && block != 256;
            for (int i = 0; i < block; ++i) input[i] = T(pos + i + 1);
            auto out = inplace ? input.data() : output.data();
            line.process(silent ? nullptr : input.data(), out, block, silent);
            for (int i = 0; i < block; ++i) {
                int index = pos + i - delay;
                T expected = index < 0 || (index >= 607 && index < 735) ? T{} : T(index+1);
                if (out[i] != expected) throw std::runtime_error("dry alignment mismatch");
            }
            pos += block;
        }
        line.reset();
        line.process(nullptr, output.data(), 1024, true);
        for (T x : output) if (x != 0) throw std::runtime_error("stale samples after reset");
    }
}
int main() {
    check<float>();
    check<double>();
    std::cout << "Dry path passed: float/double, variable blocks, silence, reset, in-place and separate buffers\n";
}
