#pragma once

#include <cheryl/export.h>
#include <cheryl/maps/hex-chart.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stop_token>
#include <vector>

namespace ProcGen {
    inline constexpr std::uint32_t no_hex_region_id = UINT32_MAX;
    inline constexpr std::uint64_t hex_region_max_cells = 262144;
    inline constexpr std::uint64_t hex_region_max_source_cells = 524288;
    inline constexpr std::size_t hex_region_max_route_cells = 2097152;

    // Caller-resolved facts; region and classification are opaque labels. Water
    // and exterior cells do not participate in region borders or routing.
    struct HexRegionSourceCell {
        std::uint32_t region = no_hex_region_id, classification = 0;
        double elevation = 0, vegetation = 0, travel_penalty = 0;
        bool water = true;
    };
    struct HexRegionInput {
        std::uint32_t columns = 0, rows = 0, region = no_hex_region_id;
        std::uint64_t seed = 0;
        double waterline = 0;
        CE::Math::Bounds2D bounds{};
        std::span<const HexRegionSourceCell> cells;
        double relief_amplitude = 7, vegetation_amplitude = .13;
    };
    struct HexRegionCell {
        CE::Tilemaps::HexPoint axial{};
        CE::Math::Point2D centre{};
        std::array<CE::Math::Point2D,6> corners{};
        std::uint32_t source_cell = no_hex_region_id, region = no_hex_region_id, classification = 0;
        double elevation = 0, vegetation = 0, travel_penalty = 0;
        bool water = true;
        bool operator==(const HexRegionCell&) const = default;
    };
    struct HexRegionBorder {
        std::uint32_t first = no_hex_region_id, second = no_hex_region_id;
        CE::Math::Point2D from{}, to{};
        bool operator==(const HexRegionBorder&) const = default;
    };
    // Storage-free query descriptor. All nonempty descriptors must describe the
    // pointy odd-r grid returned by generation; zero columns/rows denote empty.
    struct HexRegionGrid {
        CE::Tilemaps::HexLayout layout{};
        std::int32_t first_column = 0, first_row = 0;
        std::uint32_t columns = 0, rows = 0;
    };
    [[nodiscard]] CE_GENERATION_API std::optional<std::uint32_t>
    pick_hex_region(const HexRegionGrid&, CE::Math::Point2D);
    [[nodiscard]] CE_GENERATION_API std::optional<std::uint32_t>
    hex_region_neighbour(const HexRegionGrid&, std::uint32_t cell, unsigned direction);

    struct HexRegionMap {
        std::uint32_t region = no_hex_region_id, refinement = 4;
        CE::Math::Bounds2D bounds{};
        HexRegionGrid grid{};
        std::vector<HexRegionCell> cells{};
        std::vector<HexRegionBorder> borders{};
        [[nodiscard]] std::optional<std::uint32_t> pick(CE::Math::Point2D point) const {
            return pick_hex_region(grid,point);
        }
        [[nodiscard]] std::optional<std::uint32_t> neighbour(std::uint32_t cell, unsigned direction) const {
            return hex_region_neighbour(grid,cell,direction);
        }
    };
    // Borrow at most hex_region_max_source_cells input cells only during the synchronous call. Retain the complete scope,
    // lowering requested refinement [2,8] until <=hex_region_max_cells; refuse if
    // refinement 2 still exceeds it. Output owns all fields. Finite valid inputs
    // are required; invalid_argument/out_of_range report malformed input, and
    // runtime_error reports cancellation. No partial result or input mutation.
    // V1 uses indexed integer hashing and ordered double/libm arithmetic; replay
    // is scoped to the same build/numerical configuration. No spherical topology.
    [[nodiscard]] CE_GENERATION_API HexRegionMap generate_hex_region(
        const HexRegionInput&, std::uint32_t refinement = 4, std::stop_token cancellation = {});

    struct HexRegionTransition {
        std::uint32_t first = no_hex_region_id, second = no_hex_region_id;
        double cost = 0;
    };
    struct HexRegionTravel {
        double base = 1, elevation = .015, vegetation = .25, region_change = 2;
    };
    struct HexRegionRouting {
        std::vector<std::uint32_t> parent;
        std::vector<double> cost;
        std::uint32_t start = no_hex_region_id;
    };
    // Bounded six-neighbor Dijkstra. Costs are base + absolute elevation delta
    // times elevation + destination vegetation times vegetation + destination
    // travel_penalty, plus an undirected region-change override/default.
    // base>0 and all other costs must be finite/nonnegative. Overrides must have
    // distinct, valid endpoints and unique unordered pairs. Equal costs retain
    // the first predecessor; queue order is (cost,cell). Positive mathematical
    // edge costs may round to equal accumulated doubles at large magnitudes.
    // Water/absent labels are
    // excluded; cross_regions=false also excludes other region labels. A
    // nonfinite accumulated cost refuses the whole call with invalid_argument.
    [[nodiscard]] CE_GENERATION_API HexRegionRouting route_hex_region(
        const HexRegionMap&, std::uint32_t start, bool cross_regions,
        std::span<const HexRegionTransition> transitions = {}, HexRegionTravel travel = {},
        std::stop_token cancellation = {});
    struct HexRegionPath {
        std::vector<std::uint32_t> cells;
        std::vector<CE::Math::Point2D> geometry;
    };
    // Empty result means unreachable. Geometry uses exactly the validated cell
    // witness, with no smoothing across excluded cells. Refuse oversized output
    // or a malformed witness; caller may share remaining output allowance across
    // several requests. The map/tree must belong to the same unchanged result.
    [[nodiscard]] CE_GENERATION_API HexRegionPath trace_hex_region_route(
        const HexRegionMap&, const HexRegionRouting&, std::uint32_t destination,
        std::size_t maximum_cells = hex_region_max_route_cells);
}
