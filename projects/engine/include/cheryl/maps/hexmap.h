#pragma once

#include <cheryl/maps/tilemap.h>

#include <array>
#include <cstdint>
#include <optional>

namespace CE::Tilemaps {
    struct HexPoint {
        std::int32_t q{};
        std::int32_t r{};

        [[nodiscard]] bool operator==(const HexPoint&) const = default;
    };

    enum class HexOrientation { Pointy, Flat };

    // X-right/Y-down coordinates. Radius is center-to-corner; origin is the
    // center of axial (0,0), rather than the bounding box's top-left corner.
    struct HexLayout {
        double radius = 1.0;
        LocalPoint origin{};
        HexOrientation orientation = HexOrientation::Pointy;
    };

    // Dense rectangular offset storage with axial access: odd-r for pointy
    // hexagons and odd-q for flat hexagons. No renderer or atlas is retained.
    class CE_TYPE_API HexMap final {
        Map cells_;
        HexOrientation orientation_;

    public:
        CE_API HexMap(Extent extent, std::uint32_t layer_count, HexOrientation orientation = HexOrientation::Pointy);
        HexMap(const HexMap&) = default;
        HexMap(HexMap&&) noexcept = default;
        HexMap& operator=(const HexMap&) = default;
        HexMap& operator=(HexMap&&) noexcept = default;

        [[nodiscard]] Extent extent() const noexcept { return cells_.extent(); }
        [[nodiscard]] std::uint32_t layer_count() const noexcept { return cells_.layer_count(); }
        [[nodiscard]] HexOrientation orientation() const noexcept { return orientation_; }
        [[nodiscard]] CE_API bool contains(HexPoint point) const noexcept;
        [[nodiscard]] CE_API HexPoint axial(Point offset) const;
        [[nodiscard]] CE_API Point offset(HexPoint point) const;
        [[nodiscard]] CE_API TileId get(LayerIndex layer, HexPoint point) const;
        CE_API void set(LayerIndex layer, HexPoint point, TileId tile);
    };

    // Layout queries reject nonfinite/nonpositive or numerically collapsed
    // geometry with invalid_args. Queries do not retain inputs or allocate.
    [[nodiscard]] CE_API LocalPoint hex_center(const HexLayout& layout, HexPoint point);
    [[nodiscard]] CE_API std::array<LocalPoint, 6> hex_corners(const HexLayout& layout, HexPoint point);

    // Cube rounding resolves shared boundaries deterministically. Infinite-map
    // picking rejects coordinates outside int32 axial range with invalid_args.
    [[nodiscard]] CE_API HexPoint pick_hex(const HexLayout& layout, LocalPoint point);
    // Exterior points return nullopt. Orientation must match the map; moved-from
    // maps reject with bad_request. Boundary ownership follows infinite picking.
    [[nodiscard]] CE_API std::optional<HexPoint> pick_hex(const HexMap& map, const HexLayout& layout, LocalPoint point);

    // Directions: (1,0), (1,-1), (0,-1), (-1,0), (-1,1), (0,1).
    // Invalid directions and overflowing neighbors reject with invalid_args.
    [[nodiscard]] CE_API HexPoint hex_neighbor(HexPoint point, std::uint32_t direction);
    [[nodiscard]] CE_API std::array<HexPoint, 6> hex_neighbors(HexPoint point);
    [[nodiscard]] CE_API std::uint64_t hex_distance(HexPoint first, HexPoint second) noexcept;
}
