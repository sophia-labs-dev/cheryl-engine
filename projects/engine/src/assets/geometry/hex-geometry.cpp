#include <assets/geometry/hex-geometry.h>

#include <internals/exceptions.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace CE::Rendering::Geometry {
    std::array<Vertex2D, vertices_per_hexagon>
    make_hexagon(const CE::Tilemaps::HexLayout& layout, const CE::Tilemaps::HexPoint point, const HexUVRect source) {
        if (!std::isfinite(source.left) || !std::isfinite(source.top) || !std::isfinite(source.right) || !std::isfinite(source.bottom) ||
            source.left < 0.0 || source.top < 0.0 || source.right > 1.0 || source.bottom > 1.0 || source.left >= source.right ||
            source.top >= source.bottom)
            throw Exceptions::invalid_args(CE_HERE, "Hex source must be a nonempty normalized UV rectangle");
        const auto corners = CE::Tilemaps::hex_corners(layout, point);
        const auto center = CE::Tilemaps::hex_center(layout, point);
        const auto bounds = std::minmax_element(corners.begin(), corners.end(), [](const auto a, const auto b) { return a.x < b.x; });
        const auto vertical = std::minmax_element(corners.begin(), corners.end(), [](const auto a, const auto b) { return a.y < b.y; });
        const auto left = bounds.first->x;
        const auto top = vertical.first->y;
        const auto width = bounds.second->x - left;
        const auto height = vertical.second->y - top;
        const auto vertex = [&](const CE::Tilemaps::LocalPoint p) {
            const auto limit = static_cast<double>(std::numeric_limits<float>::max());
            if (std::abs(p.x) > limit || std::abs(p.y) > limit)
                throw Exceptions::invalid_args(CE_HERE, "Hex vertices must be representable as finite floats");
            return Vertex2D{
                static_cast<float>(p.x), static_cast<float>(-p.y), 0.0f,
                static_cast<float>(source.left + (p.x - left) / width * (source.right - source.left)),
                static_cast<float>(1.0 - (source.top + (p.y - top) / height * (source.bottom - source.top)))
            };
        };
        const auto middle = vertex(center);
        std::array<Vertex2D, vertices_per_hexagon> result{};
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const auto a = vertex(corners[(i + 1) % corners.size()]);
            const auto b = vertex(corners[i]);
            // Casting to floats may collapse valid double precision triangles.
            const auto cross = (static_cast<double>(a.x) - middle.x) * (static_cast<double>(b.y) - middle.y) -
                               (static_cast<double>(a.y) - middle.y) * (static_cast<double>(b.x) - middle.x);
            if (!(cross > 0.0))
                throw Exceptions::invalid_args(CE_HERE, "Hex triangles must remain counterclockwise and noncollapsed as floats");
            result[i * 3] = middle;
            result[i * 3 + 1] = a;
            result[i * 3 + 2] = b;
        }
        return result;
    }
}
