#pragma once

#include <cheryl/export.h>

#include <cstdint>
#include <span>
#include <vector>

namespace CE::Tilemaps {

using GlobeCellId = std::uint32_t;

struct GlobePoint {
    double x=0, y=0, z=0;
    bool operator==(const GlobePoint&) const = default;
};

struct GlobeLatLon {
    double latitude_degrees=0, longitude_degrees=0;
};

struct GlobeRasterCell {
    std::uint32_t column=0, row=0;
    std::uint64_t index=0;
};

struct GlobeCell {
    GlobeCellId id=0;
    GlobePoint centre;
    // Outward winding; neighbours[i] shares corners[i] -> corners[i+1].
    std::vector<GlobePoint> corners;
    std::vector<GlobeCellId> neighbours;
};

class CE_TYPE_API GlobeGrid final {
    std::uint32_t subdivision_;
    std::vector<GlobeCell> cells_;
public:
    static constexpr std::uint32_t max_subdivision=5;
    // IDs reproduce the same subdivision; they are not an axial coordinate.
    CE_API explicit GlobeGrid(std::uint32_t subdivision=0);
    [[nodiscard]] std::uint32_t subdivision() const noexcept { return subdivision_; }
    [[nodiscard]] std::span<const GlobeCell> cells() const noexcept { return cells_; }
    [[nodiscard]] CE_API const GlobeCell& cell(GlobeCellId id) const;
    [[nodiscard]] CE_API GlobeCellId nearest(GlobePoint direction) const;
};

// +Y is north, longitude zero is +X, positive longitude points towards +Z.
[[nodiscard]] CE_API GlobePoint globe_direction(double latitude_degrees, double longitude_degrees);
[[nodiscard]] CE_API GlobeLatLon globe_lat_lon(GlobePoint direction);

// Presentation-only equirectangular sampling of an existing finite raster.
// This does not give its generation, climate or drainage spherical topology.
[[nodiscard]] CE_API GlobeRasterCell globe_raster_cell(GlobePoint direction,
    std::uint32_t width, std::uint32_t height);

}
