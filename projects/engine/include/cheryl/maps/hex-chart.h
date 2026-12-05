#pragma once

#include <cheryl/maps/hexmap.h>
#include <cheryl/math/spatial.h>

#include <array>
#include <cstdint>
#include <optional>

namespace CE::Tilemaps {

// Presentation of the existing row-major world cells as pointy odd-r hexagons.
// A cell ID always refers to row * width + column in the source simulation.
// Optional longitude wrapping belongs to this chart; it does not change the
// simulation's finite drainage, geography or political adjacency.
class CE_TYPE_API HexChart final {
    std::uint32_t columns_, rows_;
    CE::Tilemaps::HexLayout layout_;

    [[nodiscard]] std::optional<std::uint32_t> cell(CE::Tilemaps::HexPoint point,
        bool wrap_longitude) const noexcept;

public:
    // Nonzero int32-sized axes and at most UINT32_MAX source cells are required.
    CE_API HexChart(std::uint32_t columns, std::uint32_t rows);

    [[nodiscard]] std::uint32_t width() const noexcept { return columns_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return rows_; }
    [[nodiscard]] const CE::Tilemaps::HexLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] CE_API CE::Tilemaps::HexPoint axial(std::uint32_t cell) const;
    [[nodiscard]] CE_API CE::Math::Point2D centre(std::uint32_t cell) const;
    [[nodiscard]] CE_API std::array<CE::Math::Point2D,6> corners(std::uint32_t cell) const;

    // Shared edges/corners use the SDK's deterministic cube rounding. Finite
    // exterior points return nullopt. Nonfinite points throw invalid_argument.
    // Wrapped picking accepts any longitude, including negative/multiple turns;
    // north and south remain bounded. The horizontal period is exactly width().
    [[nodiscard]] CE_API std::optional<std::uint32_t> pick(CE::Math::Point2D point,
        bool wrap_longitude = false) const;
    // SDK directions: E, NE, NW, W, SW, SE. Invalid directions/cell IDs throw.
    [[nodiscard]] CE_API std::optional<std::uint32_t> neighbour(std::uint32_t cell,
        std::uint32_t direction, bool wrap_longitude = false) const;

    [[nodiscard]] CE_API CE::Math::Bounds2D bounds() const noexcept;
    // Inclusive source cell coordinates; invalid/outside scopes throw.
    [[nodiscard]] CE_API CE::Math::Bounds2D chart_bounds(std::uint32_t min_x, std::uint32_t min_y,
        std::uint32_t max_x, std::uint32_t max_y) const;
    // Half-open source tile-edge coordinates. Returns a conservative enclosure
    // of all touched hexes, clipped to the chart. Empty/outside scopes return {}.
    [[nodiscard]] CE_API CE::Math::Bounds2D chart_bounds(CE::Math::Bounds2D source) const;
};

}
