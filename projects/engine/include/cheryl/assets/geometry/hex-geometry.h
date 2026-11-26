#pragma once

#include <cheryl/maps/hexmap.h>
#include <assets/types/primitives/vertex.h>

#include <array>

namespace CE::Rendering::Geometry {
    inline constexpr std::size_t vertices_per_hexagon = 18;

    // Normalized source rectangle, with a top-left texture origin. The hexagon
    // is inscribed in this rectangle; transparent sprite padding may surround it.
    struct HexUVRect {
        double left{};
        double top{};
        double right = 1.0;
        double bottom = 1.0;
    };

    // Six independent CCW triangles in renderer X-right/Y-up coordinates.
    // Upload with Topology::Triangles and the existing textured 2D pipeline.
    // UVs use bottom-left origin after conversion from HexUVRect. Layout,
    // source rectangle and float representability reject with invalid_args.
    [[nodiscard]] CE_API std::array<Vertex2D, vertices_per_hexagon>
    make_hexagon(const CE::Tilemaps::HexLayout& layout, CE::Tilemaps::HexPoint point, HexUVRect source = {});
}
