#pragma once

#include "elevation.h"

#include <array>
#include <cstdint>
#include <span>
#include <stop_token>
#include <vector>

namespace ProcGen {
    inline constexpr std::uint32_t climatology_recipe_version = 1;
    inline constexpr std::uint32_t biome_classifier_version = 1;

    // Explicit stylized V1 recipe inputs, distinct from the instantaneous solar
    // ClimateBaseline model. Latitude/tilt are degrees; day is in [0,359].
    // Application-selected defaults belong to the caller.
    struct ClimatologyConfiguration {
        static constexpr std::uint32_t year_days = 360;
        double north_latitude, south_latitude;
        double axial_tilt;
        std::uint32_t day_of_year;
        bool operator==(const ClimatologyConfiguration&) const = default;
    };
    enum class Biome : std::uint8_t {
        Ocean, Ice, Tundra, BorealForest, TemperateForest, TemperateRainforest,
        Grassland, Shrubland, Desert, Savanna, TropicalSeasonalForest, TropicalRainforest, Count
    };
    inline constexpr std::size_t biome_count = static_cast<std::size_t>(Biome::Count);

    struct BiomeCell {
        Biome biome = Biome::Ocean;
        float latitude = 0, annual_temperature_c = 0, temperature_amplitude_c = 0;
        float annual_rainfall_mm = 0, driest_month_mm = 0, rain_shadow = 0;
        std::array<float, 12> monthly_rainfall_mm{};
        float temperature_c = 0, rainfall_mm = 0, wetness = 0, snow = 0, dormancy = 0;
        float east_wind_m_s = 0, north_wind_m_s = 0;
        bool operator==(const BiomeCell&) const = default;
    };

    // Independently owned annual climatology/classification and sampled season.
    // Copying deep-copies cells. Array order is x+width*y; counts index Biome values.
    struct BiomeMap {
        std::vector<BiomeCell> cells;
        std::array<std::uint64_t, biome_count> counts{};
        bool operator==(const BiomeMap&) const = default;
    };

    // Requires finite -90<=south<=north<=90, finite tilt in [0,60], and day<360;
    // otherwise throws invalid_argument. No inputs are retained or mutated.
    CE_GENERATION_API void validate_climatology_configuration(const ClimatologyConfiguration& configuration);

    // Fixed V1 Earth-like threshold recipe. Temperature/amplitude are Celsius,
    // annual rain and driest month are millimetres. Returns no ocean class;
    // callers apply their water mask. Pure scalar recipe, no allocation or throws.
    [[nodiscard]] CE_GENERATION_API Biome classify_biome(double annual_temperature_c, double amplitude_c,
        double annual_rainfall_mm, double driest_month_mm) noexcept;

    // Stylized long-term V1 moisture transport over a finite rectangular raster:
    // 10 metres per height tick above sea level, 360-day year, twelve equal months,
    // map-size-normalized fetch, zonal two-pass and meridional one-pass sweeps.
    // This is not a physically scale-invariant climate solver. Equality with sea
    // level is ocean. Input is borrowed synchronously and never mutated; output
    // owns all cells, annual statistics and the requested sampled season.
    // Dimensions/count must match and contain 1..world_max_cells. Invalid inputs
    // throw invalid_argument; observed cancellation throws runtime_error without
    // returning partial output; allocation exceptions propagate.
    [[nodiscard]] CE_GENERATION_API BiomeMap generate_biomes(const ClimatologyConfiguration& configuration,
        std::uint32_t width, std::uint32_t height, std::span<const Height> heights,
        Height sea_level, std::stop_token cancellation = {});

    // Samples day modulo 360 in place. Updates only seasonal temperature/rain,
    // wetness/snow/dormancy/wind; annual statistics, classes and counts stay fixed.
    // Callers synchronize mutation; no references are retained. Config validation
    // throws invalid_argument before mutation. Observed cancellation throws
    // runtime_error and may leave an updated prefix: use a copy for atomic adoption.
    CE_GENERATION_API void sample_season(BiomeMap& biomes, const ClimatologyConfiguration& configuration,
        std::uint64_t day, std::stop_token cancellation = {});
}
