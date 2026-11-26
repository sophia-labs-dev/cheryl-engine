#include "tectonics.h"
#include "progress.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace ProcGen {
    namespace {
        constexpr Index fixed_storage = 8192;
        constexpr std::int64_t motion_unit = 65536;
        constexpr std::uint32_t vacant_plate = UINT32_MAX;
        struct Stop {
            TectonicFailure failure;
        };

        [[noreturn]] void fail(FailureKind kind, TectonicReason reason) {
            throw Stop{{kind, reason}};
        }
        void cancelled(std::stop_token token) {
            if (token.stop_requested())
                fail(FailureKind::cancelled, TectonicReason::cancelled);
        }
        Index add(Index a, Index b) {
            if (a > std::numeric_limits<Index>::max() - b)
                fail(FailureKind::invalid_input, TectonicReason::overflow);
            return a + b;
        }
        Index multiply(Index a, Index b) {
            if (b && a > std::numeric_limits<Index>::max() / b)
                fail(FailureKind::invalid_input, TectonicReason::overflow);
            return a * b;
        }
        void validate(const Domain& domain, const TectonicConfiguration& config) {
            if (domain.dimensions() != 2)
                fail(FailureKind::invalid_input, TectonicReason::dimensions);
            if (config.plate_count == 0 || config.plate_count > tectonic_max_plates || !std::isfinite(config.cell_metres) ||
                config.cell_metres <= 0 || config.cell_metres > 1e9 || !std::isfinite(config.years_per_tick) ||
                config.years_per_tick <= 0 || config.years_per_tick > 1e9 || !std::isfinite(config.speed_cm_per_year) ||
                config.speed_cm_per_year < 0 || config.speed_cm_per_year > 100 || config.collision_uplift < 0 ||
                config.rift_subsidence < 0 || config.minimum_height > config.sea_level || config.sea_level > config.maximum_height ||
                config.speed_cm_per_year * .01 * config.years_per_tick / config.cell_metres > 1 + 1e-12)
                fail(FailureKind::invalid_input, TectonicReason::parameters);
        }
        TectonicRequirements start_needed(const Domain& domain, TectonicConfiguration config) {
            validate(domain, config);
            const auto plates = std::min(config.plate_count, domain.cells());
            const auto payload = multiply(domain.cells(), sizeof(Height) + sizeof(TectonicCell));
            return {
                domain.cells(), add(fixed_storage, add(payload, multiply(plates, sizeof(TectonicPlate)))),
                add(64, add(multiply(plates, plates + 4), multiply(domain.cells(), plates + 3)))
            };
        }
        TectonicRequirements advance_needed(const TectonicState& state, Index ticks) {
            validate(state.domain(), state.configuration());
            static_cast<void>(add(state.tick(), ticks));
            const auto cells = state.domain().cells();
            const auto plates = static_cast<Index>(state.plates().size());
            return {
                cells,
                add(fixed_storage,
                    add(multiply(cells, 2 * (sizeof(Height) + sizeof(TectonicCell))), multiply(plates, sizeof(TectonicPlate)))),
                add(add(64, add(multiply(3, cells), plates)), multiply(ticks, add(multiply(4, cells), plates)))
            };
        }
        void admit(const TectonicRequirements& needed, TectonicBudgets budget, Index ticks) {
            if (needed.cells > std::min(budget.cells, tectonic_hard_limits.cells))
                fail(FailureKind::budget_refused, TectonicReason::cells);
            if (needed.storage_bytes > std::min(budget.storage_bytes, tectonic_hard_limits.storage_bytes))
                fail(FailureKind::budget_refused, TectonicReason::storage);
            if (needed.work > std::min(budget.work, tectonic_hard_limits.work))
                fail(FailureKind::budget_refused, TectonicReason::work);
            if (ticks > std::min(budget.ticks, tectonic_hard_limits.ticks))
                fail(FailureKind::budget_refused, TectonicReason::ticks);
        }
        Index distance(Index a, Index b, Index extent) {
            const auto difference = a > b ? a - b : b - a;
            return std::min(difference, extent - difference);
        }
        Index shifted(Index coordinate, int shift, Index extent) {
            if (shift < 0)
                return coordinate == 0 ? extent - 1 : coordinate - 1;
            if (shift > 0)
                return coordinate + 1 == extent ? 0 : coordinate + 1;
            return coordinate;
        }
        std::int64_t motion(double speed, const TectonicConfiguration& config) {
            return std::llround(speed * .01 * config.years_per_tick / config.cell_metres * static_cast<double>(motion_unit));
        }
        Height bounded(std::int64_t height, const TectonicConfiguration& config) {
            return static_cast<Height>(
                std::clamp(height, static_cast<std::int64_t>(config.minimum_height), static_cast<std::int64_t>(config.maximum_height))
            );
        }
        bool overrides(const TectonicCell& incoming, const TectonicCell& held) {
            if (incoming.continental != held.continental)
                return incoming.continental;
            if (!incoming.continental && incoming.crust_age != held.crust_age)
                return incoming.crust_age < held.crust_age;
            return incoming.plate < held.plate;
        }
        TectonicMeasurements measure(
            std::span<const Height> heights,
            std::span<const TectonicCell> cells,
            TectonicMeasurements counters,
            std::stop_token token
        ) {
            counters.minimum = counters.maximum = heights.front();
            counters.continental_cells = counters.oceanic_cells = 0;
            for (std::size_t i = 0; i < heights.size(); ++i) {
                if ((i & 1023U) == 0)
                    cancelled(token);
                counters.minimum = std::min(counters.minimum, heights[i]);
                counters.maximum = std::max(counters.maximum, heights[i]);
                if (cells[i].continental)
                    ++counters.continental_cells;
                else
                    ++counters.oceanic_cells;
            }
            counters.range = static_cast<Index>(static_cast<std::int64_t>(counters.maximum) - counters.minimum);
            return counters;
        }
    }

    std::string_view tectonic_reason_text(TectonicReason reason) {
        switch (reason) {
            case TectonicReason::dimensions:
                return "tectonics requires a two-dimensional domain";
            case TectonicReason::shape:
                return "tectonic heights must match the domain cell count";
            case TectonicReason::parameters:
                return "invalid tectonic plates, physical units, height bounds or displacement above one cell per tick";
            case TectonicReason::heights:
                return "initial tectonic heights exceed the configured bounds";
            case TectonicReason::overflow:
                return "tectonic tick, work or storage arithmetic overflow";
            case TectonicReason::cells:
                return "tectonic cell budget refused";
            case TectonicReason::storage:
                return "tectonic storage budget refused";
            case TectonicReason::work:
                return "tectonic work budget refused";
            case TectonicReason::ticks:
                return "tectonic tick interval budget refused";
            case TectonicReason::cancelled:
                return "tectonic operation cancelled";
        }
        return "unknown tectonic failure";
    }

    TectonicState::TectonicState(Domain domain, StreamKey random, TectonicConfiguration config)
    : domain_(std::move(domain)), random_(random), configuration_(config) {}

    TectonicResult<TectonicRequirements> tectonic_start_requirements(const Domain& domain, TectonicConfiguration config) {
        try {
            return start_needed(domain, config);
        } catch (const Stop& stop) {
            return std::unexpected(stop.failure);
        }
    }
    TectonicResult<TectonicRequirements> tectonic_advance_requirements(const TectonicState& state, Index ticks) {
        try {
            return advance_needed(state, ticks);
        } catch (const Stop& stop) {
            return std::unexpected(stop.failure);
        }
    }

    TectonicResult<TectonicState> start_tectonics(
        const Domain& domain,
        std::span<const Height> heights,
        StreamKey random,
        TectonicConfiguration config,
        TectonicBudgets budget,
        std::stop_token token
    ) {
        try {
            cancelled(token);
            const auto needed = start_needed(domain, config);
            if (heights.size() != domain.cells())
                fail(FailureKind::invalid_input, TectonicReason::shape);
            admit(needed, budget, 0);
            for (std::size_t i = 0; i < heights.size(); ++i) {
                if ((i & 1023U) == 0)
                    cancelled(token);
                if (heights[i] < config.minimum_height || heights[i] > config.maximum_height)
                    fail(FailureKind::invalid_input, TectonicReason::heights);
            }
            const auto plate_count = std::min(config.plate_count, domain.cells());
            config.plate_count = plate_count;
            TectonicState state(domain, random, config);
            state.heights_.assign(heights.begin(), heights.end());
            state.cells_.resize(heights.size());
            state.plates_.reserve(static_cast<std::size_t>(plate_count));
            auto stream = IntegerStream::for_stage({derive_stream_state(random), tectonic_plate_stage, 0});
            constexpr std::array<std::array<int, 2>, 8> directions{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}}};
            for (Index p = 0; p < plate_count; ++p) {
                // Disjoint row-major strata guarantee unique sites in O(plates),
                // including one plate per cell, without rejection searches.
                const auto quotient = domain.cells() / plate_count, remainder = domain.cells() % plate_count;
                const auto begin = p * quotient + std::min(p, remainder);
                const auto count = quotient + static_cast<Index>(p < remainder);
                const auto site = begin + stream.next() % count;
                const auto direction = directions[static_cast<std::size_t>(stream.next() % directions.size())];
                const auto scale = direction[0] != 0 && direction[1] != 0 ? 46341.0 / 65536.0 : 1.0;
                state.plates_.push_back(
                    {static_cast<std::uint32_t>(p), site, direction[0] * config.speed_cm_per_year * scale,
                     direction[1] * config.speed_cm_per_year * scale}
                );
            }
            const auto width = domain.extents()[0], height = domain.extents()[1];
            Progress::info("stage=tectonics operation=initialize cells={} plates={}", domain.cells(), plate_count);
            for (Index i = 0; i < domain.cells(); ++i) {
                if ((i & 1023U) == 0)
                    cancelled(token);
                Index nearest = 0, best = std::numeric_limits<Index>::max();
                for (Index p = 0; p < plate_count; ++p) {
                    const auto site = state.plates_[static_cast<std::size_t>(p)].seed_cell;
                    const auto dx = distance(i % width, site % width, width), dy = distance(i / width, site / width, height);
                    const auto squared = add(multiply(dx, dx), multiply(dy, dy));
                    if (squared < best) {
                        best = squared;
                        nearest = p;
                    }
                }
                state.cells_[static_cast<std::size_t>(i)] = {
                    static_cast<std::uint32_t>(nearest), heights[static_cast<std::size_t>(i)] > config.sea_level, 0
                };
            }
            state.measured_ = measure(state.heights_, state.cells_, {}, token);
            state.usage_ = {needed.work, needed.storage_bytes};
            cancelled(token);
            return state;
        } catch (const Stop& stop) {
            return std::unexpected(stop.failure);
        }
    }

    TectonicResult<TectonicState>
    advance_tectonics(const TectonicState& source, Index ticks, TectonicBudgets budget, std::stop_token token) {
        try {
            cancelled(token);
            const auto needed = advance_needed(source, ticks);
            admit(needed, budget, ticks);
            auto state = source;
            std::vector<Height> next_heights(state.heights_.size());
            std::vector<TectonicCell> next_cells(state.cells_.size());
            const auto width = state.domain_.extents()[0], height = state.domain_.extents()[1];
            TectonicMeasurements counters{};
            Progress::info("stage=tectonics operation=advance tick={} ticks={} cells={}", source.tick(), ticks, needed.cells);
            for (Index step = 0; step < ticks; ++step) {
                cancelled(token);
                std::array<int, tectonic_max_plates> east{}, north{};
                for (std::size_t p = 0; p < state.plates_.size(); ++p) {
                    state.east_phase_[p] += motion(state.plates_[p].east_cm_per_year, state.configuration_);
                    state.north_phase_[p] += motion(state.plates_[p].north_cm_per_year, state.configuration_);
                    east[p] = static_cast<int>(state.east_phase_[p] / motion_unit);
                    north[p] = static_cast<int>(state.north_phase_[p] / motion_unit);
                    state.east_phase_[p] %= motion_unit;
                    state.north_phase_[p] %= motion_unit;
                }
                std::fill(next_cells.begin(), next_cells.end(), TectonicCell{vacant_plate, false, 0});
                for (Index i = 0; i < state.domain_.cells(); ++i) {
                    if ((i & 1023U) == 0)
                        cancelled(token);
                    const auto at = static_cast<std::size_t>(i);
                    auto material = state.cells_[at];
                    ++material.crust_age;
                    const auto destination =
                        shifted(i % width, east[material.plate], width) + width * shifted(i / width, north[material.plate], height);
                    const auto to = static_cast<std::size_t>(destination);
                    counters.moved_cells += static_cast<Index>(destination != i);
                    if (next_cells[to].plate == vacant_plate) {
                        next_cells[to] = material;
                        next_heights[to] = state.heights_[at];
                    } else {
                        ++counters.collisions;
                        if (overrides(material, next_cells[to])) {
                            next_cells[to] = material;
                            next_heights[to] = state.heights_[at];
                        }
                        next_heights[to] = bounded(
                            static_cast<std::int64_t>(next_heights[to]) + state.configuration_.collision_uplift, state.configuration_
                        );
                    }
                }
                for (std::size_t i = 0; i < next_cells.size(); ++i) {
                    if ((i & 1023U) == 0)
                        cancelled(token);
                    if (next_cells[i].plate != vacant_plate)
                        continue;
                    ++counters.rifts;
                    next_cells[i] = {state.cells_[i].plate, false, 0};
                    next_heights[i] = bounded(
                        static_cast<std::int64_t>(std::min(state.heights_[i], state.configuration_.sea_level)) -
                            state.configuration_.rift_subsidence,
                        state.configuration_
                    );
                }
                state.heights_.swap(next_heights);
                state.cells_.swap(next_cells);
                ++state.tick_;
            }
            state.measured_ = measure(state.heights_, state.cells_, counters, token);
            state.usage_ = {needed.work, needed.storage_bytes};
            cancelled(token);
            return state;
        } catch (const Stop& stop) {
            return std::unexpected(stop.failure);
        }
    }
}
