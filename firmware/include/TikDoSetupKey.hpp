#pragma once
#include <array>
#include <cstdint>

namespace tikdo {
using SetupKey = std::array<char, 13>;

// 12 independently sampled five-bit symbols. Never use a fallback password.
template<typename Random>
SetupKey makeSetupKey(Random random) {
    constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    static_assert(sizeof(alphabet) == 33);
    SetupKey key{};
    for (unsigned i = 0; i < key.size() - 1; ++i) key[i] = alphabet[random() & 31u];
    return key;
}
}
