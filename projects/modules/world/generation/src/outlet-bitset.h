#pragma once

#include <cheryl/generation/maze.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ProcGen::HydrologyDetail {
    // Retain the original inline validation storage and accounting for small
    // worlds; larger domains allocate only the words beyond that inline block.
    class OutletBitset {
        static constexpr Index inline_words = 1024;
        Index cells_;
        std::array<std::uint64_t, inline_words> inline_{};
        std::vector<std::uint64_t> extra_;

        [[nodiscard]] std::uint64_t& word(Index index) noexcept {
            return index < inline_words ? inline_[static_cast<std::size_t>(index)]
                                        : extra_[static_cast<std::size_t>(index - inline_words)];
        }
        [[nodiscard]] const std::uint64_t& word(Index index) const noexcept {
            return index < inline_words ? inline_[static_cast<std::size_t>(index)]
                                        : extra_[static_cast<std::size_t>(index - inline_words)];
        }

    public:
        [[nodiscard]] static constexpr Index word_count(Index cells) noexcept {
            return std::max(inline_words, cells / 64 + static_cast<Index>(cells % 64 != 0));
        }
        [[nodiscard]] static constexpr Index storage_bytes(Index cells) noexcept {
            return fixed_storage_allowance + sizeof(std::uint64_t) * word_count(cells);
        }
        explicit OutletBitset(Index cells)
        : cells_(cells), extra_(static_cast<std::size_t>(word_count(cells) - inline_words), 0) {}

        [[nodiscard]] bool insert(Index index) noexcept {
            if (index >= cells_)
                return false;
            auto& selected = word(index / 64);
            const auto bit = UINT64_C(1) << (index % 64);
            if ((selected & bit) != 0)
                return false;
            selected |= bit;
            return true;
        }
        [[nodiscard]] bool contains(Index index) const noexcept {
            return index < cells_ && (word(index / 64) & (UINT64_C(1) << (index % 64))) != 0;
        }
    };
}
