#pragma once

#include "elevation.h"

#include <optional>
#include <stop_token>

namespace ProcGen {
    /** Specific refusal/cancellation cause; paired with the broad FailureKind category. */
    enum class TectonicReason {
        dimensions, ///< Domain does not have exactly two axes.
        shape,      ///< Initial height count differs from the domain cell count.
        parameters, ///< Physical scales, plate count, height bounds or per-tick displacement are invalid.
        heights,    ///< An initial height lies outside the configured inclusive bounds.
        overflow,   ///< Tick, storage or work arithmetic is not representable.
        cells,      ///< Cell count exceeds the caller budget or hard cap.
        storage,    ///< Accounted peak payload exceeds the caller budget or hard cap.
        work,       ///< Reserved work exceeds the caller budget or hard cap.
        ticks,      ///< Requested advance interval exceeds the caller budget or hard cap.
        cancelled   ///< The supplied stop token was observed before result publication.
    };
    /** Failed operations publish no state. Allocation/programming exceptions propagate separately. */
    struct TectonicFailure {
        FailureKind kind;      ///< invalid_input for validation/overflow, budget_refused for admission, or cancelled for a stop request.
        TectonicReason reason; ///< Specific cause within kind; no partial successor is retained here.
        bool operator==(const TectonicFailure&) const = default;
    };
    /** Owned success value or a refusal/cancellation cause. */
    template <class T> using TectonicResult = std::expected<T, TectonicFailure>;
    /** Return a borrowed process-lifetime reason string, including a fallback for an unknown value. */
    [[nodiscard]] CE_GENERATION_API std::string_view tectonic_reason_text(TectonicReason);

    /** Physical scale and bounded raster effects, retained by value in each state.
     * Horizontal metres and geological years set displacement; vertical Height ticks
     * keep the caller's datum/scale. Geological ticks do not advance a runtime or weather clock.
     */
    struct TectonicConfiguration {
        Index plate_count = 8;         ///< Requested territories in [1,64]; initialization retains min(requested, cells).
        double cell_metres = 250;      ///< Equal horizontal axis pitch in metres, finite and in (0,1e9].
        double years_per_tick = 5000;  ///< Geological model years per step, finite and in (0,1e9].
        double speed_cm_per_year = 5;  ///< Seeded reference plate speed in centimetres/year, finite and in [0,100].
        Height sea_level = 0;          ///< Initial continental/oceanic threshold in caller height ticks; equality is oceanic.
        Height collision_uplift = 3;   ///< Nonnegative height ticks added per overlapping incoming parcel, with saturation.
        Height rift_subsidence = 2;    ///< Nonnegative height ticks below min(previous height, sea_level) for newly exposed crust.
        Height minimum_height = -1200; ///< Inclusive saturation/initial admission floor, at or below sea_level.
        Height maximum_height = 1200;  ///< Inclusive saturation/initial admission ceiling, at or above sea_level.
        std::optional<double> target_ocean_fraction = std::nullopt; ///< Optional finite [0,1] sea-cell target after every geological step; initialization keeps caller heights.
        std::uint32_t surface_relaxation = 0; ///< Surface relaxation [0,100] after transport and before sea coverage balancing; zero disables height smoothing/support.
        bool operator==(const TectonicConfiguration&) const = default;
    };
    /** Per-call admission budgets; each field is capped independently by tectonic_hard_limits. */
    struct TectonicBudgets {
        Index cells;         ///< Maximum domain cells.
        Index storage_bytes; ///< Maximum peak owned result/scratch payload, including a fixed allowance; excludes caller input and RSS.
        Index work;          ///< Maximum deterministic reserved operation units, independent of wall time or machine instructions.
        Index ticks;         ///< Maximum steps per advance; initialization consumes zero, and total state age is independent.
        bool operator==(const TectonicBudgets&) const = default;
    };
    /** Absolute admission ceiling; larger caller budgets cannot raise these limits. */
    inline constexpr TectonicBudgets tectonic_hard_limits{world_max_cells, 128 * 1024 * 1024, 128'000'000, 256};
    /** Maximum requested/effective seeded territories. */
    inline constexpr Index tectonic_max_plates = 64;
    /** Numeric child-stream discriminator for plate sites/directions; independent of elevation draws. */
    inline constexpr std::uint64_t tectonic_plate_stage = 0x746563746f6e6963;

    /** Immutable plate identity, initialization provenance and prescribed compass velocity. */
    struct TectonicPlate {
        std::uint32_t id;         ///< Zero-based stable index into this state's plates(); a territory may later lose all parcels.
        Index seed_cell;          ///< Original x-fast row-major seed index; retained provenance, not the moving plate's current centre.
        double east_cm_per_year;  ///< Prescribed centimetres/year along positive axis0 (model east).
        double north_cm_per_year; ///< Prescribed centimetres/year along positive axis1/increasing rows (model north).
        bool operator==(const TectonicPlate&) const = default;
    };
    /** Material carried with one height parcel; labels survive motion/overriding until that parcel is replaced. */
    struct TectonicCell {
        std::uint32_t plate; ///< Owning zero-based index into plates().
        bool continental;    ///< Crust label seeded by height > sea_level; rift crust is oceanic regardless of later height.
        Index crust_age;     ///< Geological ticks since initialization or latest rift formation; initial and new rift crust have age zero.
        bool operator==(const TectonicCell&) const = default;
    };
    /** Final terrain/crust summary plus movement events from the call producing this state. */
    struct TectonicMeasurements {
        Height minimum;          ///< Minimum final height, in caller height ticks.
        Height maximum;          ///< Maximum final height, in caller height ticks.
        Index range;             ///< Exact nonnegative final maximum-minus-minimum, in height ticks.
        Index continental_cells; ///< Final retained continental labels, not a sea-level recount.
        Index oceanic_cells;     ///< Final retained oceanic labels; together with continental_cells equals domain.cells().
        Index moved_cells = 0;   ///< Per-call sum of parcels whose destination differs from their source cell, including later collisions.
        Index collisions = 0;    ///< Per-call sum of incoming parcels reaching an already occupied destination.
        Index rifts = 0;         ///< Per-call new oceanic parcels; a destination may be counted again on later ticks.
        bool operator==(const TectonicMeasurements&) const = default;
    };
    /** Value-only admission plan; requirements may exceed caller or hard limits. */
    struct TectonicRequirements {
        Index cells;         ///< Domain cell count.
        Index storage_bytes; ///< Peak result/scratch payload and fixed allowance; excludes input, allocator overhead and RSS.
        Index work;          ///< Deterministic reserved operation units; sufficient budgets do not change output.
    };
    /** Copied admission reservation for the call producing a state; not cumulative cost or measured RSS/time. */
    struct TectonicUsage {
        Index work;          ///< Reserved operation units for initialization or the latest advance call.
        Index storage_bytes; ///< Reserved peak payload bytes for initialization or the latest advance call.
    };

    /** Persistent bounded raster approximation of moving crust on a periodic rectangle.
     * Plate IDs and material properties travel with the heights. Overlapping parcels
     * thicken the overriding crust; uncovered cells form oceanic rifts. This is a
     * physically inspired kinematic model, not a geophysical or mass-conserving solver.
     * Copies own independent storage. Views expire on move/assignment/destruction;
     * moved-from values support only assignment/destruction. Caller synchronizes adoption.
     * domain(), configuration() and the three spans borrow this state; random(), tick(),
     * measurements() and usage() return copied values. Cell arrays use index=x+width*y.
     */
    class CE_TYPE_API TectonicState final {
        Domain domain_;
        StreamKey random_;
        TectonicConfiguration configuration_;
        std::vector<Height> heights_;
        std::vector<TectonicCell> cells_;
        std::vector<TectonicPlate> plates_;
        std::array<std::int64_t, tectonic_max_plates> east_phase_{}, north_phase_{};
        Index tick_ = 0;
        TectonicMeasurements measured_{};
        TectonicUsage usage_{};

        CE_GENERATION_API TectonicState(Domain, StreamKey, TectonicConfiguration);
        friend CE_GENERATION_API TectonicResult<TectonicState>
        start_tectonics(const Domain&, std::span<const Height>, StreamKey, TectonicConfiguration, TectonicBudgets, std::stop_token);
        friend CE_GENERATION_API TectonicResult<TectonicState>
        advance_tectonics(const TectonicState&, Index, TectonicBudgets, std::stop_token);

    public:
        TectonicState(const TectonicState&) = default;
        TectonicState(TectonicState&&) noexcept = default;
        TectonicState& operator=(const TectonicState&) = default;
        TectonicState& operator=(TectonicState&&) noexcept = default;
        [[nodiscard]] const Domain& domain() const noexcept { return domain_; }
        [[nodiscard]] StreamKey random() const noexcept { return random_; }
        [[nodiscard]] const TectonicConfiguration& configuration() const noexcept { return configuration_; }
        [[nodiscard]] std::span<const Height> heights() const noexcept { return heights_; }
        [[nodiscard]] std::span<const TectonicCell> cells() const noexcept { return cells_; }
        [[nodiscard]] std::span<const TectonicPlate> plates() const noexcept { return plates_; }
        [[nodiscard]] Index tick() const noexcept { return tick_; }
        [[nodiscard]] TectonicMeasurements measurements() const noexcept { return measured_; }
        [[nodiscard]] TectonicUsage usage() const noexcept { return usage_; }
    };

    [[nodiscard]] CE_GENERATION_API TectonicResult<TectonicRequirements>
    tectonic_start_requirements(const Domain&, TectonicConfiguration = {});
    [[nodiscard]] CE_GENERATION_API TectonicResult<TectonicRequirements> tectonic_advance_requirements(const TectonicState&, Index ticks);
    [[nodiscard]] CE_GENERATION_API TectonicResult<TectonicState> start_tectonics(
        const Domain&,
        std::span<const Height>,
        StreamKey,
        TectonicConfiguration = {},
        TectonicBudgets = tectonic_hard_limits,
        std::stop_token = {}
    );
    [[nodiscard]] CE_GENERATION_API TectonicResult<TectonicState>
    advance_tectonics(const TectonicState&, Index ticks, TectonicBudgets = tectonic_hard_limits, std::stop_token = {});
}

/** @fn ProcGen::TectonicResult<ProcGen::TectonicRequirements> ProcGen::tectonic_start_requirements(const Domain& domain, TectonicConfiguration configuration)
 * Compute initialization cell/storage/work reservations without allocating field buffers
 * or drawing randomness. Checks two-dimensional shape, scalar configuration and arithmetic;
 * returns invalid_input with dimensions, parameters or overflow on refusal. Heights and
 * caller budgets are checked by start_tectonics(). This query does not enforce hard caps.
 */

/** @fn ProcGen::TectonicResult<ProcGen::TectonicRequirements> ProcGen::tectonic_advance_requirements(const TectonicState& state, Index ticks)
 * Compute successor/scratch and interval work reservations without allocating field buffers
 * or modifying state. Checks configuration and cumulative-tick/work/storage arithmetic;
 * invalid input/overflow returns a failure. The state must be live, including for zero ticks.
 * Caller/hard budgets and cancellation are checked by advance_tectonics(), not this query.
 */

/** @fn const ProcGen::Domain& ProcGen::TectonicState::domain() const noexcept
 * Borrow the periodic two-axis domain; index=x+width*y. The reference expires with this state.
 */
/** @fn ProcGen::StreamKey ProcGen::TectonicState::random() const noexcept
 * Copy the initialization stream identity; advancement consumes no further random draws.
 */
/** @fn const ProcGen::TectonicConfiguration& ProcGen::TectonicState::configuration() const noexcept
 * Borrow retained effective configuration, including plate_count reduced for tiny domains.
 */
/** @fn std::span<const ProcGen::Height> ProcGen::TectonicState::heights() const noexcept
 * Borrow current x-fast row-major heights in caller-defined vertical ticks/datum.
 */
/** @fn std::span<const ProcGen::TectonicCell> ProcGen::TectonicState::cells() const noexcept
 * Borrow current material labels/ages, matching heights() one-for-one and in the same order.
 */
/** @fn std::span<const ProcGen::TectonicPlate> ProcGen::TectonicState::plates() const noexcept
 * Borrow stable ID/seed/velocity metadata; IDs index this span even after a territory disappears.
 */
/** @fn ProcGen::Index ProcGen::TectonicState::tick() const noexcept
 * Copy cumulative geological step count since initialization. Model age in years is tick()*years_per_tick.
 */
/** @fn ProcGen::TectonicMeasurements ProcGen::TectonicState::measurements() const noexcept
 * Copy final-state measurements and the producing call's event counters; zero-step copies reset event counters.
 */
/** @fn ProcGen::TectonicUsage ProcGen::TectonicState::usage() const noexcept
 * Copy the producing call's admission reservation; retained input storage is excluded.
 */

/** @fn ProcGen::TectonicResult<ProcGen::TectonicState> ProcGen::start_tectonics(const Domain& domain, std::span<const Height> heights, StreamKey random, TectonicConfiguration configuration, TectonicBudgets budgets, std::stop_token cancellation)
 * Copy a 2D height field and seed unique periodic nearest-site plate territories.
 * plate_count is [1,64], reduced to the cell count for tiny domains. Heights must
 * lie within the inclusive configured bounds, which must contain sea_level.
 * Height > sea_level initially labels continental crust; crust ages/tick start at zero.
 * Finite positive cell_metres/years_per_tick and nonnegative speed are required;
 * speed*.01*years_per_tick/cell_metres must be <=1 cell/tick. Velocities use eight
 * seeded compass directions, quantized to 1/65536 cell/tick for persistent motion.
 * Initialization is O(cells*plates); sufficient budgets do not change seeded results.
 * Invalid inputs/budget refusal/cancellation return no state; allocation exceptions
 * propagate. Input storage is borrowed only for this synchronous call.
 */

/** @fn ProcGen::TectonicResult<ProcGen::TectonicState> ProcGen::advance_tectonics(const TectonicState& state, Index ticks, TectonicBudgets budgets, std::stop_token cancellation)
 * Return a deep-owned successor without mutating state, including on cancellation,
 * budget refusal or exception. Zero ticks returns an independent equal-time snapshot.
 * Each tick translates each plate's parcels by its accumulated integer-cell motion
 * with periodic wrap; fractional motion persists. Continental crust overrides oceanic;
 * younger oceanic crust overrides older, with lower plate ID breaking ties. Collisions
 * add collision_uplift to the winner, bounded by the configured height range. Vacancies
 * form age-zero oceanic crust at min(previous height, sea_level)-rift_subsidence.
 * Surviving crust ages once/tick. Motion counters summarize this call; other measurements
 * describe the final state. Geological years are independent of weather/simulation time.
 * Nonzero surface_relaxation blends each transported height with its periodic 3x3
 * neighbourhood, with stronger smoothing where plate displacement differs. Shallow
 * shore cells follow surrounding land/sea support; water deeper than the shallow band
 * remains below that band during relaxation. Transport, collision uplift and later
 * sea-coverage balancing can still change deep water. Relaxation changes heights only,
 * preserves plate/crust metadata, reserves 24*cells work units/tick and reuses scratch.
 * It favours connected shores without guaranteeing a landmass count or monotonic connectivity.
 * When target_ocean_fraction is set, each tick adjusts the height datum to retain
 * round(target*cells) sea cells. Equal-height shoreline cells grow in connected
 * fronts from higher terrain, with a stable plate-site fallback for flat terrain.
 * Height bounds, plate ownership, crust labels/ages and fractional motion persist;
 * exposed oceanic crust remains oceanic. This is a terrain-coverage constraint,
 * not conservation of crust mass. A target below one requires maximum_height > sea_level.
 * Work is O(cells*ticks+plates*ticks), plus O(height_range*ticks) when coverage
 * balancing is enabled. Requirements reserve bounded work and peak owned
 * payload before allocation; they exclude the caller's input, allocator overhead and RSS.
 * Replay is deterministic for the same build/numerical configuration and step sequence;
 * advancing N+M ticks equals chaining N then M except per-call counters/usage.
 */
