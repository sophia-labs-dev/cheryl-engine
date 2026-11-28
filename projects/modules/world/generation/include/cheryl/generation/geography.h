#pragma once

#include "tectonics.h"

#include <cstdint>
#include <span>
#include <stop_token>
#include <vector>

namespace ProcGen {
    enum class LandmassAlgorithm { Continents, Archipelago, Noise };
    inline constexpr std::uint32_t landmass_recipe_version = 1;
    inline constexpr std::uint32_t geography_partition_version = 1;

    // Explicit recipe values: application defaults and presentation belong to callers.
    struct LandmassConfiguration {
        LandmassAlgorithm algorithm;
        double ocean_fraction;
        std::uint32_t continent_count;
        std::uint32_t region_cells;
        bool operator==(const LandmassConfiguration&) const = default;
    };

    inline constexpr std::uint32_t no_geographic_id = UINT32_MAX;

    // Inclusive coordinates in a finite x-fast raster; adjacency does not wrap.
    struct GeographicBounds {
        std::uint32_t min_x = 0, min_y = 0, max_x = 0, max_y = 0;
        bool operator==(const GeographicBounds&) const = default;
    };
    struct Continent {
        std::uint32_t id = 0;
        std::uint64_t seed = 0;
        std::uint32_t cells = 0;
        GeographicBounds bounds;
        std::vector<std::uint32_t> regions;
        bool operator==(const Continent&) const = default;
    };
    struct GeographicRegion {
        std::uint32_t id = 0, continent = 0;
        std::uint64_t seed = 0;
        std::uint32_t cells = 0;
        GeographicBounds bounds;
        bool operator==(const GeographicRegion&) const = default;
    };

    // Independently owned snapshot labels. Copying deep-copies all arrays. IDs and
    // seeds reproduce this snapshot, without persistent identity across terrain changes.
    struct Geography {
        std::vector<Continent> continents;
        std::vector<GeographicRegion> regions;
        std::vector<std::uint32_t> continent_ids, region_ids;
        std::uint64_t water_cells = 0, land_cells = 0;

        [[nodiscard]] CE_GENERATION_API double ocean_fraction() const noexcept;
        bool operator==(const Geography&) const = default;
    };

    // Throws invalid_argument for unsupported algorithms, nonfinite/out-of-range
    // ocean fractions, influence counts outside 1..32, or region sizes outside
    // 1..world_max_cells. No allocation, retained input or randomness.
    CE_GENERATION_API void validate_landmass_configuration(const LandmassConfiguration& configuration);

    // Stylized plate-aware V1 crust synthesis. Borrows inputs only during this
    // synchronous call; returns owned heights and never mutates input. Plates must
    // be initialized and age zero, noise must match the two-axis domain, and the
    // domain must contain 1..world_max_cells. Continental influence uses plate
    // sites and relative velocities on the periodic tectonic raster. Exact rounded
    // ocean quota uses deterministic ranked score/seed/cell ties. Heights fit the
    // model bounds with offsets limited to [-180,240] about sea level; the ceiling
    // must exceed sea level. The fixed numeric recipe includes indexed stage draws.
    // Invalid input throws invalid_argument; observed cancellation throws
    // runtime_error without returning a partial field; allocation exceptions propagate.
    [[nodiscard]] CE_GENERATION_API std::vector<Height> compose_landmasses(
        const LandmassConfiguration& configuration, std::uint64_t seed,
        const TectonicState& plates, std::span<const Height> noise,
        std::stop_token cancellation = {});

    // V1 finite four-neighbor land components and connected bounded regions.
    // Equality with sea level is water, which receives no_geographic_id. Every land
    // cell belongs to exactly one region of at most region_cells cells; leftovers
    // are retained. Dimensions/count must match, contain 1..world_max_cells, and
    // region_cells must be in 1..world_max_cells. Inputs are borrowed only for the
    // synchronous call and never mutated. Returned arrays own their storage.
    // Invalid input throws invalid_argument; observed cancellation throws
    // runtime_error without publishing partial output; allocation exceptions propagate.
    [[nodiscard]] CE_GENERATION_API Geography describe_geography(
        std::uint64_t seed, std::uint32_t width, std::uint32_t height,
        std::span<const Height> heights, Height sea_level,
        std::uint32_t region_cells, std::stop_token cancellation = {});
}
