#pragma once

#include "geography.h"
#include "channels.h"
#include "settlement-sites.h"
#include "regional.h"

#include <functional>
#include <stop_token>

namespace ProcGen {
    inline constexpr std::uint32_t terrain_recipe_version = 1;
    enum class TerrainRecipeStage {
        plates, elevation, landmasses, crust, history, geography, drainage, spill, channels, sites,
        weather, regional, warmup
    };
    // Called synchronously before the named stage. No observer is retained;
    // exceptions propagate without publishing a recipe result.
    using TerrainRecipeObserver = std::function<void(TerrainRecipeStage)>;

    // Fully resolved inputs: application defaults, geological-age policy and
    // stream identities belong to the caller. Budgets retain primitive admission
    // meanings; this recipe does not promise a combined RSS or latency limit.
    struct TerrainSeedRecipe {
        Domain domain;
        StreamKey elevation_random, plate_random;
        ElevationConfiguration elevation;
        ElevationAlgorithm elevation_algorithm;
        LandmassConfiguration landmasses;
        std::uint64_t landmass_seed;
        TectonicConfiguration tectonics;
        Index history_ticks;
        CaveBudgets elevation_budget = elevation_hard_limits;
        TectonicBudgets tectonic_budget = tectonic_hard_limits;
    };
    struct TerrainSeed {
        Elevation elevation;
        TectonicState tectonics;
    };
    // V1 preserves same-key plate seeding/reattachment and primitive numerical
    // order. Borrows only during this call; output owns both results. The initial
    // crust is composed once, then history evolves that state without reseeding.
    // Unsupported/malformed primitive input and cancellation/refusal publish no
    // result. Primitive refusal throws runtime_error with stage/reason; scalar
    // recipe validation throws invalid_argument; allocation exceptions propagate.
    [[nodiscard]] CE_GENERATION_API TerrainSeed generate_terrain_seed(
        const TerrainSeedRecipe&, std::stop_token cancellation = {}, const TerrainRecipeObserver& observer = {});

    // Deep-owned successor of an unchanged source; split the explicit total
    // interval into calls admitted by work/tick budgets. Each sufficient batch
    // preserves per-tick evolution. Total ticks <=tectonic_hard_limits.ticks;
    // zero ticks returns an independent snapshot. Cancellation publishes no
    // intermediate successor. Last-call usage/event counters retain their usual
    // per-call meaning rather than becoming aggregates for the whole interval.
    [[nodiscard]] CE_GENERATION_API TectonicState advance_tectonic_history(
        const TectonicState&, Index ticks, TectonicBudgets = tectonic_hard_limits,
        std::stop_token cancellation = {});

    struct TerrainFieldsInput {
        Domain domain;
        std::span<const Height> heights;
        std::uint64_t geography_seed;
        Height sea_level;
        std::uint32_t region_cells;
        std::span<const Index> outlets;
        Index channel_threshold;
        SettlementOptions sites;
        CaveBudgets drainage_budget = drainage_hard_limits;
        SpillBudgets spill_budget = spill_hard_limits;
        ChannelBudgets channel_budget = channel_hard_limits;
        CaveBudgets site_budget = settlement_hard_limits;
    };
    struct TerrainFields {
        Geography geography;
        Drainage drainage;
        Spill spill;
        Channels channels;
        SettlementSites sites;
    };
    // Finite rectangular geography/drainage/spill/channels/site composition. Sea
    // threshold and explicit outlets are separate inputs: no outside outlet,
    // replenished reservoir, political owner or tile meaning is inferred. The
    // source and outlets remain stable only for the synchronous call; results
    // own their data and no partial result is returned after any stage fails.
    [[nodiscard]] CE_GENERATION_API TerrainFields derive_terrain_fields(
        const TerrainFieldsInput&, std::stop_token cancellation = {}, const TerrainRecipeObserver& observer = {});

    struct RegionalRecipe {
        const ClimateBaseline& climate;
        std::span<const MoistureCell> moisture;
        std::span<const FlowCell> flow;
        std::span<const SoilCell> soil;
        WeatherModel model;
        Index warmup_ticks;
        MoistureBudgets weather_budget = weather_hard_limits;
        RegionalBudgets regional_budget = regional_hard_limits;
    };
    struct RegionalRecipeResult {
        RegionalState state;
        std::optional<RegionalReport> report;
    };
    // Compose weather initialization, soil adoption and optional warmup from an
    // existing authoritative solar baseline plus explicit host initial fields.
    // Zero warmup returns no report. Borrows end at return; the returned state
    // owns its baseline/fields. Warmup reuses the supplied workspace when given.
    // Cancellation checks bracket noncancellable primitive stages and forward to
    // weather/soil ticks; failures leave semantic input fields unchanged. A
    // supplied workspace remains reusable and may retain scratch allocations.
    [[nodiscard]] CE_GENERATION_API RegionalRecipeResult start_regional_recipe(
        const RegionalRecipe&, std::stop_token cancellation = {}, const TerrainRecipeObserver& observer = {});
    [[nodiscard]] CE_GENERATION_API RegionalRecipeResult start_regional_recipe(
        const RegionalRecipe&, WeatherWorkspace&, std::stop_token cancellation = {},
        const TerrainRecipeObserver& observer = {});
}
