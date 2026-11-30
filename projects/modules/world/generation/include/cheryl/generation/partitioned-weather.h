#pragma once

#include "regional.h"

#include <memory>
#include <stop_token>

namespace ProcGen {
    /** Canonical rectangular patch address; edge patches may have smaller cores. */
    struct WeatherPatchId {
        std::uint32_t x = 0, y = 0; ///< Nonnegative coarse-core column/row, ordered lexicographically.
        bool operator==(const WeatherPatchId&) const = default;
        auto operator<=>(const WeatherPatchId&) const = default;
    };
    /** Per-operation limits, each capped by the implementation hard maximum.
     * Storage is a conservative payload estimate covering the current owner,
     * replacement, scratch and temporary terrain halos. It is not a process RSS
     * guarantee and excludes unrelated retained snapshots, input arrays and allocator overhead.
     */
    struct PartitionedWeatherBudgets {
        Index cells = 600'000; ///< Maximum simultaneously owning coarse/fine leaf cells; hard maximum 600,000.
        Index storage_bytes = 512 * 1024 * 1024; ///< Payload bytes; hard maximum 512 MiB.
        Index work = 4'000'000'000; ///< Charged numerical work units per advance, hard maximum four billion.
        Index active_patches = 9; ///< Complete active set size; hard maximum 64, default nine.
        Index ticks = 10; ///< Outer ticks per advance; hard maximum ten.
        Index substeps_per_tick = 64; ///< Common CFL subdivisions; hard maximum 64.
    };
    /** Complete construction recipe. Width/height must be supplied; other defaults form a 25 km atlas with 5 km refinement. */
    struct PartitionedWeatherConfig {
        std::uint32_t width = 0, height = 0; ///< Row-major coarse shape, axes 1..1024 and product at most world_max_cells.
        double cell_metres = 25'000; ///< Coarse metric pitch, finite 1..25,000 m.
        double detail_metres = 5'000; ///< Target upper bound 1..5,000 m; ceil(coarse/target) subdivisions, at most eight.
        double height_metres = 10; ///< Metres per input Height tick, finite .001..1,000.
        double north_latitude = 80, south_latitude = -80; ///< Explicit first/last coarse-row latitude, -90..90, descending; a single row uses the midpoint.
        std::uint32_t patch_coarse_cells = 6; ///< Core edge in coarse cells, 1..32.
        std::uint32_t halo_cells = 4; ///< Fine terrain-derivation halo, 1..8; full footprint must fit 256 km.
        std::uint32_t workers = 1; ///< Independent cell-loop workers, 1..4; shared-face reductions retain deterministic order.
        SolarCalendar calendar{86400, 360, 60, 43200, 23.5}; ///< Absolute forcing clock; default 60-second ticks in a 360-day year.
        ClimateModel climate{}; ///< Validated solar, lapse and thermal parameters.
        WeatherModel model{}; ///< Validated wind, source and moisture rules; boundary applies only at the real world perimeter.
        ClimateRevision revision{1, 1}; ///< Nonzero caller labels for terrain and surface inputs.
        Index initial_tick = 36; ///< Completed initial simulation tick; advances continue from this value.
        PartitionedWeatherBudgets budgets{}; ///< Caller resource limits, capped by hard limits.
    };
    /** One coarse source cell. Reservoir depths are millimetres over horizontal cell area; copied by start(). */
    struct WeatherInitialCell {
        Height height = 0; ///< Terrain height relative to the climate model datum, scaled by height_metres.
        ClimateSurface surface{}; ///< Explicit finite/replenished water fractions and thermal surface properties.
        MoistureCell water{}; ///< Vapour, cloud, finite surface reservoir and reference air temperature.
        FlowCell flow{}; ///< Surface kelvin, artificial wave potential and east/north wind in m/s.
        SoilCell soil{}; ///< Soil capacity, stored water, infiltration and evaporation parameters.
    };
    /** Value sample; owns its fields and borrows no simulation storage. */
    struct WeatherSample {
        ClimateCell climate{}; ///< Terrain/surface context with solar fields sampled at the current clock.
        MoistureCell water{}; ///< Vapour, cloud, finite surface reservoir and reference air temperature.
        FlowCell flow{}; ///< Surface kelvin, artificial wave potential and east/north wind in m/s.
        SoilCell soil{}; ///< Soil capacity, stored water, infiltration and evaporation parameters.
    };
    /** Admission and numerical work statistics for this owner. */
    struct PartitionedWeatherUsage {
        Index leaf_cells = 0, fine_cells = 0, faces = 0; ///< Owning cells, fine cells, and unique interface segments including exterior faces.
        Index storage_bytes = 0; ///< Conservative operation payload allowance, not resident bytes.
        Index work = 0; ///< Last advance's charged work units; zero immediately after start/activation.
        Index substeps_per_tick = 0; ///< Last advance's common subdivisions, zero before advancing.
        Index patch_count = 0; ///< Number of active fine cores, excluding terrain halos.
    };
    /** Successful completed advance and combined atmospheric/soil water accounting. */
    struct PartitionedWeatherReport {
        Index from_tick = 0, to_tick = 0, seconds_per_tick = 0; ///< Completed tick endpoints and duration in seconds.
        RegionalLedger water{}; ///< m3 ledger over owning areas; rain not infiltrated is an explicit overflow export.
        PartitionedWeatherUsage usage{}; ///< Resource/work statistics for this successful advance.
    };

    /** Owns weather on a finite metric atlas with an explicit climate latitude band.
     * Coarse cells cover the world; active patches replace covered coarse cells
     * with equal-area fine cells. Each nonconforming face is visited once.
     * This is a finite planar game-world model, not a spherical projection.
     * Published values are immutable; copies share immutable geometry and copy
     * evolving reservoirs. Caller synchronizes owner replacement and borrowed views.
     * There is no default empty state. Moved-from values support assignment and destruction only.
     * Numerical forcing uses global metric coordinates. Periodic nonzero forcing
     * wavelengths must divide both full-world fine-grid axes.
     */
    class CE_TYPE_API PartitionedWeatherState {
        struct Data;
        std::shared_ptr<const Data> data_;
        CE_GENERATION_API explicit PartitionedWeatherState(std::shared_ptr<const Data>);
    public:
        CE_GENERATION_API PartitionedWeatherState(const PartitionedWeatherState&);
        CE_GENERATION_API PartitionedWeatherState& operator=(const PartitionedWeatherState&);
        PartitionedWeatherState(PartitionedWeatherState&&) noexcept = default;
        PartitionedWeatherState& operator=(PartitionedWeatherState&&) noexcept = default;
        [[nodiscard]] static CE_GENERATION_API PartitionedWeatherState start(
            PartitionedWeatherConfig, std::span<const WeatherInitialCell>, std::stop_token = {});
        [[nodiscard]] CE_GENERATION_API PartitionedWeatherState activate(
            std::span<const WeatherPatchId>, std::stop_token = {}) const;
        [[nodiscard]] CE_GENERATION_API PartitionedWeatherState advance(Index ticks, std::stop_token = {}) const;
        [[nodiscard]] CE_GENERATION_API PartitionedWeatherState with_calendar(SolarCalendar) const;
        [[nodiscard]] CE_GENERATION_API WeatherSample sample(std::uint32_t coarse_cell) const;
        [[nodiscard]] CE_GENERATION_API WeatherSample sample_metres(double east, double south) const;
        [[nodiscard]] CE_GENERATION_API std::span<const MoistureCell> water() const;
        [[nodiscard]] CE_GENERATION_API std::span<const FlowCell> flow() const;
        [[nodiscard]] CE_GENERATION_API std::span<const SoilCell> soil() const;
        [[nodiscard]] CE_GENERATION_API std::span<const WeatherPatchId> patches() const;
        [[nodiscard]] CE_GENERATION_API const PartitionedWeatherConfig& config() const;
        [[nodiscard]] CE_GENERATION_API Index tick() const;
        [[nodiscard]] CE_GENERATION_API PartitionedWeatherUsage usage() const;
        [[nodiscard]] CE_GENERATION_API const std::optional<PartitionedWeatherReport>& report() const;
        [[nodiscard]] CE_GENERATION_API double water_volume_m3() const;
    };
}

/** @fn ProcGen::PartitionedWeatherState ProcGen::PartitionedWeatherState::start(PartitionedWeatherConfig, std::span<const WeatherInitialCell>, std::stop_token)
 * @brief Copy validated row-major coarse inputs and construct one bounded weather owner.
 * Coarse pitch is finite metres in [1,25000]; target detail is at most 5000.
 * An integer subdivision rounds actual fine pitch down to this target. Axes are 1..1024, coarse cells at most world_max_cells.
 * Active working patches, including halos, obey the regional 256 km/10 km limits.
 * Initial arrays are borrowed only during this call. Invalid inputs throw
 * invalid_argument; admission, numerical failures and cancellation throw runtime_error.
 * Allocation exceptions propagate. No partially constructed state is published.
 */
/** @fn ProcGen::PartitionedWeatherState ProcGen::PartitionedWeatherState::activate(std::span<const WeatherPatchId>, std::stop_token) const
 * @brief Replace the complete active set at a completed tick, conservatively.
 * At most 64 requested IDs are accepted before allocation; IDs are sorted and deduplicated internally. Out-of-world IDs
 * throw invalid_argument. Unchanged patches retain fine state; retired patches
 * restrict by area; new patches prolong the current coarse reservoirs.
 * Combined budgets include the retained mesh and apply before replacement allocation.
 * Failure preserves this owner; an unchanged set may share the immutable complete state.
 */
/** @fn ProcGen::PartitionedWeatherState ProcGen::PartitionedWeatherState::advance(Index, std::stop_token) const
 * @brief Advance 1..admitted ticks with a common stable substep schedule.
 * Every face transfers equal and opposite volumes; covered coarse cells are
 * summaries only. A successful report checks the combined atmospheric/soil
 * water ledger. Cancellation or any failure preserves the input owner.
 */
/** @fn ProcGen::PartitionedWeatherState ProcGen::PartitionedWeatherState::with_calendar(SolarCalendar) const
 * @brief Replace solar forcing context without resetting reservoirs or the tick.
 * Explicit calendar jumps change forcing and do not imply hidden catchup steps.
 */
/** @fn ProcGen::WeatherSample ProcGen::PartitionedWeatherState::sample_metres(double, double) const
 * @brief Sample the owning coarse or fine cell at finite east/south metres from the northwest corner.
 * Coordinates must be inside the half-open world footprint; otherwise out_of_range.
 * This uses the rectangular numerical grid, independently of any rendered hex chart.
 * Returned fields own their values; there is no interpolation between owning cells.
 */

/** @fn ProcGen::WeatherSample ProcGen::PartitionedWeatherState::sample(std::uint32_t) const
 * @brief Sample a row-major coarse ID, throwing out_of_range outside width*height.
 * Evolving fields are area-averaged fine summaries where covered; climate is
 * the original coarse terrain context, with current solar forcing.
 */
/** @fn std::span<const ProcGen::MoistureCell> ProcGen::PartitionedWeatherState::water() const
 * @brief Borrow row-major coarse atmospheric/surface summaries, including covered fine areas.
 * Flow and soil accessors use the same shape. Views expire with owner destruction,
 * assignment or move; an advance leaves views of its input owner valid.
 */
/** @fn std::span<const ProcGen::FlowCell> ProcGen::PartitionedWeatherState::flow() const
 * @brief Borrow coarse wind/temperature summaries with the same lifetime as water().
 */
/** @fn std::span<const ProcGen::SoilCell> ProcGen::PartitionedWeatherState::soil() const
 * @brief Borrow coarse soil summaries with the same lifetime as water().
 */
/** @fn std::span<const ProcGen::WeatherPatchId> ProcGen::PartitionedWeatherState::patches() const
 * @brief Borrow the canonical sorted unique active fine-core IDs; lifetime follows the owner.
 */
/** @fn const ProcGen::PartitionedWeatherConfig& ProcGen::PartitionedWeatherState::config() const
 * @brief Borrow the retained validated recipe, including the current calendar.
 */
/** @fn ProcGen::Index ProcGen::PartitionedWeatherState::tick() const
 * @brief Read the completed absolute simulation tick, preserved by activation and calendar changes.
 */
/** @fn ProcGen::PartitionedWeatherUsage ProcGen::PartitionedWeatherState::usage() const
 * @brief Copy the owner's admission and most recent advance statistics.
 */
/** @fn const std::optional<ProcGen::PartitionedWeatherReport>& ProcGen::PartitionedWeatherState::report() const
 * @brief Borrow the last successful advance report; empty after start, activation or calendar changes.
 */
/** @fn double ProcGen::PartitionedWeatherState::water_volume_m3() const
 * @brief Sum finite atmospheric, surface and soil water once per owning horizontal area.
 * Covered coarse summaries and infinite replenishment sources are excluded.
 */
