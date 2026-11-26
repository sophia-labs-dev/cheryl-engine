#pragma once

#include "cave.h"
#include "world-limits.h"

namespace ProcGen {
    using Height = std::int32_t;
    enum class ElevationReason { dimensions, extent, spacing, height_range, overflow, cells, storage, work, algorithm, version, index, detail };
    struct ElevationFailure {
        FailureKind kind;
        ElevationReason reason;
        bool operator==(const ElevationFailure&) const = default;
    };
    template <class T> using ElevationResult = std::expected<T, ElevationFailure>;
    [[nodiscard]] CE_GENERATION_API std::string_view elevation_reason_text(ElevationReason reason);
    inline constexpr Index elevation_max_spacing = 4096;
    inline constexpr Index elevation_max_detail_levels = 8;
    inline constexpr CaveBudgets elevation_hard_limits{world_max_cells, 8 * 1024 * 1024, 32'000'000};
    inline constexpr std::uint64_t elevation_lattice_stage = 0x656c65766174696f;
    inline constexpr std::uint64_t elevation_layer_stage = 0x656c65766c617965;
    struct ElevationConfiguration {
        Index spacing = 4;             // integer lattice pitch along both axes, in [1,4096] cells
        Height low = -100, high = 100; // inclusive anchor height interval, never normalized
        Index detail_levels = 1; // layered_value: [1,8] independently sampled scales, pitch halves down to one
        std::uint32_t persistence = 50; // layered_value: [1,100] percent of the previous scale's weight
        std::uint32_t ridge_strength = 0; // layered_value: [0,100] percent folded-ridge blend on detail scales
        bool operator==(const ElevationConfiguration&) const = default;
    };
    enum class ElevationAlgorithm : std::uint32_t { lattice_bilinear = 1, layered_value = 2 };
    struct ElevationReplay {
        Domain domain;
        StreamKey random;
        ElevationConfiguration requested;
        CaveBudgets budgets;
        ElevationAlgorithm algorithm = ElevationAlgorithm::lattice_bilinear;
        std::uint32_t version = 1; // numerical recipe version within the selected algorithm
        bool operator==(const ElevationReplay&) const = default;
    };
    struct ElevationRequirements {
        Index cells;
        std::array<Index, 2> lattice;
        Index lattice_samples, storage_bytes, minimum_work;
    };
    struct ElevationMeasurements {
        Height minimum, maximum;
        Index range; // achieved maximum-minimum, may be less than requested interval
        bool operator==(const ElevationMeasurements&) const = default;
    };
    enum class Surface { land, water };
    // Equality is water. This threshold does not imply ocean connectivity or
    // lake/drainage simulation. Sea level uses the SAME height ticks/datum.
    [[nodiscard]] CE_GENERATION_API Surface classify_sea(Height height, Height sea_level);
    struct SeaMeasurements {
        Height sea_level;
        Index land, water, work;
        bool operator==(const SeaMeasurements&) const = default;
    };
    // Independently owned signed integer heights, index=x+width*y (axis0=x
    // fastest, positive y advances rows). One vertical tick above arbitrary0;
    // no meters, physical aspect ratio or realism guarantee. Copies deep-copy.
    // Spans expire on destruction/move/assignment; moved-from only supports
    // destruction/assignment. Borrowing input extent/descriptor ends at return.
    class CE_TYPE_API Elevation {
        ElevationReplay replay_;
        std::vector<Height> heights_;
        ElevationMeasurements measured_;
        Usage usage_;
        CE_GENERATION_API Elevation(ElevationReplay replay, std::vector<Height> heights, ElevationMeasurements measured, Usage usage);
        friend CE_GENERATION_API ElevationResult<Elevation> replay_elevation(const ElevationReplay& replay);
    public:
        [[nodiscard]] const ElevationReplay& descriptor() const { return replay_; }
        [[nodiscard]] const ElevationConfiguration& effective() const { return replay_.requested; }
        [[nodiscard]] std::span<const Height> heights() const { return heights_; }
        [[nodiscard]] CE_GENERATION_API ElevationResult<Height> height(Index index) const;
        [[nodiscard]] ElevationMeasurements measurements() const { return measured_; }
        [[nodiscard]] Usage usage() const { return usage_; }
    };
    // Lattice axis count=ceil((extent-1)/spacing)+1; origin0, pitch spacing.
    // Includes a bracketing anchor outside the finite domain when needed; no
    // periodic wrap/clamping of last segment or cross-domain cropping guarantee.
    // Unit axes have one anchor. Peak4096+4*C+4*L, not RSS. Work minimum7*C+3*L;
    // actual7*C+2*L+raw draws. Every rejection draw consumes work too.
    [[nodiscard]] CE_GENERATION_API ElevationResult<ElevationRequirements> elevation_requirements(const Domain& domain, ElevationConfiguration config);
    // layered_value/v1 keeps the first lattice shape in lattice and sums all
    // scales in lattice_samples. Peak4096+12*C+4*max(L); minimum work is
    // (2+9*detail_levels)*C+3*sum(L), with every extra rejection draw charged.
    // lattice_bilinear requires the default detail options; it keeps V1 costs.
    [[nodiscard]] CE_GENERATION_API ElevationResult<ElevationRequirements>
    elevation_requirements(const Domain& domain, ElevationConfiguration config, ElevationAlgorithm algorithm);
    // V1 child stream: for_stage({derive_stream_state(random),lattice_stage,0}).
    // Sample nonnegative offsets in [0,high-low], x-fast lattice order, including
    // flat ranges/bound1. Interpolate four unsigned offsets with bilinear weights
    // totaling spacing^2; divide ONCE, then add low. This rounds toward -infinity,
    // not toward zero, including negative heights. Exact signed32 full range fits
    // checked u64 intermediates at spacing<=4096. Bilinear V1 has no range
    // normalization or detail scales; layered_value V1 is specified separately.
    // Sufficient budgets affect admission only. Invalid/unsupported/budget failure
    // publishes nothing; allocation/programming exceptions propagate.
    [[nodiscard]] CE_GENERATION_API ElevationResult<Elevation> replay_elevation(const ElevationReplay& replay);
    [[nodiscard]] CE_GENERATION_API ElevationResult<Elevation>
    generate_elevation(std::span<const Index> extents, StreamKey random, ElevationConfiguration config, CaveBudgets budget);
    // Explicit algorithm selection; the four-argument overload stays bilinear.
    // layered_value/v1 samples each scale from for_stage({derive_stream_state(random),
    // elevation_layer_stage,level}), in x-fast order. Cubic smoothstep uses Q16
    // integer fractions; interpolate unsigned offsets and floor each scale.
    // The base weight is65536; each detail weight is max(1,previous*persistence/100).
    // Details blend value with range-abs(2*value-range), then weights are summed
    // and divided once before adding low. No output-range normalization or
    // floating-point arithmetic; version1 fixes this numerical recipe.
    [[nodiscard]] CE_GENERATION_API ElevationResult<Elevation>
    generate_elevation(std::span<const Index> extents, StreamKey random, ElevationConfiguration config, CaveBudgets budget,
                       ElevationAlgorithm algorithm);
    // Independent analysis: no allocation/mutation, one charged unit per cell,
    // exact early work admission; returned summary borrows nothing. Sea level is
    // analysis metadata, not an elevation generation/replay parameter.
    [[nodiscard]] CE_GENERATION_API ElevationResult<SeaMeasurements> measure_sea(const Elevation& field, Height sea_level, Index work_budget);
}
