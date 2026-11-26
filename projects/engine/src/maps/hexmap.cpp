#include <cheryl/maps/hexmap.h>

#include <internals/exceptions.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace CE::Tilemaps {
    namespace {
        constexpr double root_three = 1.7320508075688772935;
        constexpr std::array<HexPoint, 6> directions{{{1, 0}, {1, -1}, {0, -1}, {-1, 0}, {-1, 1}, {0, 1}}};

        bool valid_orientation(const HexOrientation orientation) {
            return orientation == HexOrientation::Pointy || orientation == HexOrientation::Flat;
        }

        Extent checked_extent(const Extent extent, const HexOrientation orientation) {
            const auto limit = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
            if (!valid_orientation(orientation) || extent.columns > limit || extent.rows > limit)
                throw Exceptions::invalid_args(CE_HERE, "Hex map needs a valid orientation and int32-sized axes");
            return extent;
        }

        void validate_layout(const HexLayout& layout) {
            if (!valid_orientation(layout.orientation) || !std::isfinite(layout.radius) || layout.radius <= 0.0 ||
                !std::isfinite(layout.origin.x) || !std::isfinite(layout.origin.y) || !std::isfinite(root_three * layout.radius) ||
                layout.radius * 0.5 <= 0.0)
                throw Exceptions::invalid_args(CE_HERE, "Hex layout requires finite origin and finite positive representable radius");
        }

        LocalPoint center(const HexLayout& layout, const HexPoint point) {
            const auto q = static_cast<double>(point.q);
            const auto r = static_cast<double>(point.r);
            const auto result =
                layout.orientation == HexOrientation::Pointy
                    ? LocalPoint{layout.origin.x + root_three * layout.radius * (q + r * 0.5), layout.origin.y + 1.5 * layout.radius * r}
                    : LocalPoint{layout.origin.x + 1.5 * layout.radius * q, layout.origin.y + root_three * layout.radius * (r + q * 0.5)};
            if (!std::isfinite(result.x) || !std::isfinite(result.y) || result.x - layout.radius == result.x ||
                result.x + layout.radius == result.x || result.y - layout.radius == result.y || result.y + layout.radius == result.y)
                throw Exceptions::invalid_args(CE_HERE, "Hex geometry has nonfinite or collapsed coordinates");
            return result;
        }

        std::optional<HexPoint> rounded_point(const HexLayout& layout, const LocalPoint point) {
            if (!std::isfinite(point.x) || !std::isfinite(point.y))
                throw Exceptions::invalid_args(CE_HERE, "Picked hex position must be finite");
            const auto x = (point.x - layout.origin.x) / layout.radius;
            const auto y = (point.y - layout.origin.y) / layout.radius;
            const auto q = layout.orientation == HexOrientation::Pointy ? x / root_three - y / 3.0 : 2.0 * x / 3.0;
            const auto r = layout.orientation == HexOrientation::Pointy ? 2.0 * y / 3.0 : y / root_three - x / 3.0;
            const auto minimum = static_cast<double>(std::numeric_limits<std::int32_t>::min());
            const auto maximum = static_cast<double>(std::numeric_limits<std::int32_t>::max());
            if (!std::isfinite(q) || !std::isfinite(r) || q < minimum - 1.0 || q > maximum + 1.0 || r < minimum - 1.0 || r > maximum + 1.0)
                return std::nullopt;
            auto rounded_q = std::round(q);
            auto rounded_r = std::round(r);
            const auto s = -q - r;
            const auto rounded_s = std::round(s);
            const auto dq = std::abs(rounded_q - q);
            const auto dr = std::abs(rounded_r - r);
            const auto ds = std::abs(rounded_s - s);
            if (dq > dr && dq > ds)
                rounded_q = -rounded_r - rounded_s;
            else if (dr > ds)
                rounded_r = -rounded_q - rounded_s;
            if (rounded_q < minimum || rounded_q > maximum || rounded_r < minimum || rounded_r > maximum)
                return std::nullopt;
            return HexPoint{static_cast<std::int32_t>(rounded_q), static_cast<std::int32_t>(rounded_r)};
        }

        Point offset_point(const HexPoint point, const HexOrientation orientation) noexcept {
            const auto q = static_cast<std::int64_t>(point.q);
            const auto r = static_cast<std::int64_t>(point.r);
            // Signed remainder is normalized before halving, including negatives.
            const auto half_q = (q - ((q % 2 + 2) % 2)) / 2;
            const auto half_r = (r - ((r % 2 + 2) % 2)) / 2;
            return orientation == HexOrientation::Pointy ? Point{q + half_r, r} : Point{q, r + half_q};
        }
    }

    HexMap::HexMap(const Extent extent, const std::uint32_t layer_count, const HexOrientation orientation)
    : cells_(checked_extent(extent, orientation), layer_count), orientation_(orientation) {}

    bool HexMap::contains(const HexPoint point) const noexcept {
        const auto p = offset_point(point, orientation_);
        const auto size = extent();
        return p.column >= 0 && p.row >= 0 && p.column < size.columns && p.row < size.rows;
    }

    HexPoint HexMap::axial(const Point point) const {
        const auto size = extent();
        if (point.column < 0 || point.row < 0 || point.column >= size.columns || point.row >= size.rows)
            throw Exceptions::bad_request(CE_HERE, "Hex offset cell is outside the map");
        return orientation_ == HexOrientation::Pointy
                   ? HexPoint{static_cast<std::int32_t>(point.column - point.row / 2), static_cast<std::int32_t>(point.row)}
                   : HexPoint{static_cast<std::int32_t>(point.column), static_cast<std::int32_t>(point.row - point.column / 2)};
    }

    Point HexMap::offset(const HexPoint point) const {
        if (!contains(point))
            throw Exceptions::bad_request(CE_HERE, "Axial hex cell is outside the map");
        return offset_point(point, orientation_);
    }

    TileId HexMap::get(const LayerIndex layer, const HexPoint point) const {
        return cells_.get(layer, offset(point));
    }

    void HexMap::set(const LayerIndex layer, const HexPoint point, const TileId tile) {
        cells_.set(layer, offset(point), tile);
    }

    LocalPoint hex_center(const HexLayout& layout, const HexPoint point) {
        validate_layout(layout);
        return center(layout, point);
    }

    std::array<LocalPoint, 6> hex_corners(const HexLayout& layout, const HexPoint point) {
        validate_layout(layout);
        const auto c = center(layout, point);
        const auto half = layout.radius * 0.5;
        const auto across = root_three * half;
        // Clockwise in Y-down coordinates. Exact repeated components keep
        // shared boundaries aligned without evaluating separate trig functions.
        const std::array<LocalPoint, 6> offsets =
            layout.orientation == HexOrientation::Pointy
                ? std::array<
                      LocalPoint,
                      6>{{{across, -half}, {across, half}, {0, layout.radius}, {-across, half}, {-across, -half}, {0, -layout.radius}}}
                : std::array<LocalPoint, 6>{
                      {{layout.radius, 0}, {half, across}, {-half, across}, {-layout.radius, 0}, {-half, -across}, {half, -across}}
                  };
        std::array<LocalPoint, 6> result{};
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[i] = {c.x + offsets[i].x, c.y + offsets[i].y};
            if (!std::isfinite(result[i].x) || !std::isfinite(result[i].y))
                throw Exceptions::invalid_args(CE_HERE, "Hex corners must be finite");
        }
        for (std::size_t i = 0; i < result.size(); ++i)
            if (result[i].x == result[(i + 1) % 6].x && result[i].y == result[(i + 1) % 6].y)
                throw Exceptions::invalid_args(CE_HERE, "Hex corners must remain distinct");
        return result;
    }

    HexPoint pick_hex(const HexLayout& layout, const LocalPoint point) {
        validate_layout(layout);
        static_cast<void>(center(layout, {}));
        const auto result = rounded_point(layout, point);
        if (!result)
            throw Exceptions::invalid_args(CE_HERE, "Picked hex is outside the axial coordinate range");
        static_cast<void>(hex_corners(layout, *result));
        return *result;
    }

    std::optional<HexPoint> pick_hex(const HexMap& map, const HexLayout& layout, const LocalPoint point) {
        validate_layout(layout);
        const auto extent = map.extent();
        if (extent.columns == 0 || extent.rows == 0)
            throw Exceptions::bad_request(CE_HERE, "Cannot pick a moved-from hex map");
        if (layout.orientation != map.orientation())
            throw Exceptions::invalid_args(CE_HERE, "Hex layout orientation must match the map");
        for (const auto column : {std::int64_t{0}, static_cast<std::int64_t>(extent.columns - 1)})
            for (const auto row : {std::int64_t{0}, static_cast<std::int64_t>(extent.rows - 1)})
                static_cast<void>(hex_corners(layout, map.axial({column, row})));
        const auto result = rounded_point(layout, point);
        return result && map.contains(*result) ? result : std::nullopt;
    }

    HexPoint hex_neighbor(const HexPoint point, const std::uint32_t direction) {
        if (direction >= directions.size())
            throw Exceptions::invalid_args(CE_HERE, "Hex neighbor direction must be in [0,6)");
        const auto q = static_cast<std::int64_t>(point.q) + directions[direction].q;
        const auto r = static_cast<std::int64_t>(point.r) + directions[direction].r;
        if (q < std::numeric_limits<std::int32_t>::min() || q > std::numeric_limits<std::int32_t>::max() ||
            r < std::numeric_limits<std::int32_t>::min() || r > std::numeric_limits<std::int32_t>::max())
            throw Exceptions::invalid_args(CE_HERE, "Hex neighbor exceeds the axial coordinate range");
        return {static_cast<std::int32_t>(q), static_cast<std::int32_t>(r)};
    }

    std::array<HexPoint, 6> hex_neighbors(const HexPoint point) {
        std::array<HexPoint, 6> result{};
        for (std::uint32_t i = 0; i < result.size(); ++i)
            result[i] = hex_neighbor(point, i);
        return result;
    }

    std::uint64_t hex_distance(const HexPoint first, const HexPoint second) noexcept {
        const auto q = static_cast<std::int64_t>(first.q) - second.q;
        const auto r = static_cast<std::int64_t>(first.r) - second.r;
        return static_cast<std::uint64_t>(std::max({std::abs(q), std::abs(r), std::abs(q + r)}));
    }
}
