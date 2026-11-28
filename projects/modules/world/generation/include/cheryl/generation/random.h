#pragma once

#include <cstdint>

namespace ProcGen {
    inline constexpr std::uint32_t indexed_random_version = 1;

    // V1 stateless indexed SplitMix64 draw, modulo 2^64. Draw zero mixes seed
    // directly. Independent indices preserve entity identity across load/traversal
    // order; this is a distinct sequence from IntegerStream/derive_stream_state.
    [[nodiscard]] inline std::uint64_t indexed_random(std::uint64_t seed, std::uint64_t index) noexcept {
        auto value = seed + index * UINT64_C(0x9e3779b97f4a7c15);
        value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
        value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
        return value ^ (value >> 31);
    }
}
