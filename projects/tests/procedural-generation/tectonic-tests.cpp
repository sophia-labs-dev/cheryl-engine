#include <cheryl/generation/tectonics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace TectonicAllocation {
    thread_local bool denied = false;
    thread_local std::stop_source* cancel_next = nullptr;
}
void* operator new(std::size_t size) {
    if (TectonicAllocation::denied)
        throw std::bad_alloc();
    if (auto* cancellation = std::exchange(TectonicAllocation::cancel_next, nullptr))
        cancellation->request_stop();
    if (auto* memory = std::malloc(size == 0 ? 1 : size))
        return memory;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* memory) noexcept {
    std::free(memory);
}
void operator delete[](void* memory) noexcept {
    std::free(memory);
}
void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}
void operator delete[](void* memory, std::size_t) noexcept {
    std::free(memory);
}

namespace {
    using namespace ProcGen;
    std::size_t assertions = 0;
    void check(bool condition, const char* expression, int line) {
        ++assertions;
        if (!condition)
            throw std::runtime_error("line " + std::to_string(line) + ": " + expression);
    }
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)
    struct Deny {
        Deny() { TectonicAllocation::denied = true; }
        ~Deny() { TectonicAllocation::denied = false; }
    };
    Domain domain(Index width = 17, Index height = 11) {
        return Domain::checked(std::array<Index, 2>{width, height}).value();
    }
    std::vector<Height> relief(const Domain& shape) {
        std::vector<Height> values(static_cast<std::size_t>(shape.cells()));
        for (std::size_t i = 0; i < values.size(); ++i)
            values[i] = static_cast<Height>(i % 200) - 100;
        return values;
    }
    TectonicState make(const Domain& shape, TectonicConfiguration config = {}, Index seed = 42) {
        const auto values = relief(shape);
        return start_tectonics(shape, values, {seed, 91, 7}, config).value();
    }
    bool same(const TectonicState& a, const TectonicState& b) {
        return a.domain() == b.domain() && a.random() == b.random() && a.configuration() == b.configuration() && a.tick() == b.tick() &&
               std::ranges::equal(a.heights(), b.heights()) && std::ranges::equal(a.cells(), b.cells()) &&
               std::ranges::equal(a.plates(), b.plates()) && a.measurements().minimum == b.measurements().minimum &&
               a.measurements().maximum == b.measurements().maximum && a.measurements().range == b.measurements().range &&
               a.measurements().continental_cells == b.measurements().continental_cells &&
               a.measurements().oceanic_cells == b.measurements().oceanic_cells;
    }
    template <class T> void error_is(const TectonicResult<T>& result, FailureKind kind, TectonicReason reason) {
        CHECK(!result);
        CHECK(result.error().kind == kind);
        CHECK(result.error().reason == reason);
    }
    void inspect(const TectonicState& state) {
        CHECK(state.heights().size() == state.domain().cells());
        CHECK(state.cells().size() == state.domain().cells());
        CHECK(state.plates().size() == state.configuration().plate_count);
        Index continental = 0;
        for (std::size_t i = 0; i < state.cells().size(); ++i) {
            CHECK(state.cells()[i].plate < state.plates().size());
            CHECK(state.cells()[i].crust_age <= state.tick());
            CHECK(state.heights()[i] >= state.configuration().minimum_height);
            CHECK(state.heights()[i] <= state.configuration().maximum_height);
            continental += static_cast<Index>(state.cells()[i].continental);
        }
        CHECK(state.measurements().minimum == *std::ranges::min_element(state.heights()));
        CHECK(state.measurements().maximum == *std::ranges::max_element(state.heights()));
        CHECK(state.measurements().continental_cells == continental);
        CHECK(state.measurements().oceanic_cells + continental == state.domain().cells());
    }
    Index water_cells(const TectonicState& state) {
        return static_cast<Index>(std::ranges::count_if(state.heights(), [&](Height value) {
            return value <= state.configuration().sea_level;
        }));
    }
    Index roughness(const TectonicState& state) {
        const auto width = state.domain().extents()[0], height = state.domain().extents()[1];
        Index result = 0;
        for (Index i = 0; i < state.domain().cells(); ++i) {
            const auto x = i % width, y = i / width;
            for (const auto adjacent : {(x + 1) % width + width * y, x + width * ((y + 1) % height)})
                result += static_cast<Index>(std::abs(static_cast<std::int64_t>(state.heights()[static_cast<std::size_t>(i)]) -
                    state.heights()[static_cast<std::size_t>(adjacent)]));
        }
        return result;
    }
    double largest_land_fraction(const TectonicState& state) {
        const auto width = state.domain().extents()[0], height = state.domain().extents()[1];
        std::vector<bool> visited(state.heights().size());
        std::vector<Index> frontier;
        Index land = 0, largest = 0;
        for (Index i = 0; i < state.domain().cells(); ++i) {
            if (state.heights()[static_cast<std::size_t>(i)] <= state.configuration().sea_level) continue;
            ++land;
            if (visited[static_cast<std::size_t>(i)]) continue;
            frontier.clear();
            frontier.push_back(i);
            visited[static_cast<std::size_t>(i)] = true;
            for (std::size_t next = 0; next < frontier.size(); ++next) {
                const auto cell = frontier[next], x = cell % width, y = cell / width;
                const std::array<Index, 4> adjacent{(x + width - 1) % width + width * y, (x + 1) % width + width * y,
                    x + width * ((y + height - 1) % height), x + width * ((y + 1) % height)};
                for (const auto other : adjacent) {
                    if (visited[static_cast<std::size_t>(other)] ||
                        state.heights()[static_cast<std::size_t>(other)] <= state.configuration().sea_level) continue;
                    visited[static_cast<std::size_t>(other)] = true;
                    frontier.push_back(other);
                }
            }
            largest = std::max(largest, static_cast<Index>(frontier.size()));
        }
        return land == 0 ? 0 : static_cast<double>(largest) / static_cast<double>(land);
    }
    void persistent() {
        const auto shape = domain();
        auto values = relief(shape);
        const auto state = start_tectonics(shape, values, {42, 91, 7}).value();
        const auto snapshot = state;
        CHECK(state.tick() == 0);
        CHECK(std::ranges::equal(state.heights(), values));
        CHECK(state.heights().data() != values.data());
        values[0] = 999;
        CHECK(state.heights()[0] == -100);
        CHECK(same(state, make(shape)));
        CHECK(!std::ranges::equal(state.cells(), make(shape, {}, 43).cells()));
        auto unrelated = IntegerStream::for_stage({1, 2, 3});
        for (unsigned i = 0; i < 100; ++i)
            static_cast<void>(unrelated.next());
        CHECK(same(state, make(shape)));
        const auto advanced = advance_tectonics(state, 7).value();
        const auto chained = advance_tectonics(advance_tectonics(state, 2).value(), 5).value();
        CHECK(same(advanced, chained));
        CHECK(advanced.tick() == 7);
        CHECK(same(state, snapshot));
        CHECK(std::ranges::equal(advanced.plates(), state.plates()));
        CHECK(advanced.heights().data() != state.heights().data());
        const auto zero = advance_tectonics(advanced, 0).value();
        CHECK(same(advanced, zero));
        CHECK(zero.heights().data() != advanced.heights().data());
        inspect(state);
        inspect(advanced);
    }
    TectonicState cardinal(TectonicConfiguration config) {
        config.plate_count = 1;
        for (Index seed = 0; seed < 32; ++seed) {
            auto state = make(domain(7, 5), config, seed);
            const auto plate = state.plates()[0];
            if (plate.east_cm_per_year == 0 || plate.north_cm_per_year == 0)
                return state;
        }
        throw std::runtime_error("Cardinal seed fixture was not found");
    }
    void transport() {
        const auto state = cardinal({});
        const auto next = advance_tectonics(state, 1).value();
        const auto plate = state.plates()[0];
        const int dx = plate.east_cm_per_year > 0 ? 1 : plate.east_cm_per_year < 0 ? -1 : 0;
        const int dy = plate.north_cm_per_year > 0 ? 1 : plate.north_cm_per_year < 0 ? -1 : 0;
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 7; ++x) {
                const auto from = static_cast<std::size_t>(x + 7 * y);
                const auto to = static_cast<std::size_t>((x + dx + 7) % 7 + 7 * ((y + dy + 5) % 5));
                CHECK(next.heights()[to] == state.heights()[from]);
                CHECK(next.cells()[to].continental == state.cells()[from].continental);
                CHECK(next.cells()[to].crust_age == 1);
            }
        CHECK(next.measurements().collisions == 0 && next.measurements().rifts == 0);
        CHECK(next.measurements().moved_cells == state.domain().cells());
        const auto slow = cardinal({.years_per_tick = 2500});
        const auto first = advance_tectonics(slow, 1).value();
        CHECK(std::ranges::equal(first.heights(), slow.heights()));
        const auto second = advance_tectonics(first, 1).value();
        CHECK(!std::ranges::equal(second.heights(), slow.heights()));
        CHECK(same(second, advance_tectonics(slow, 2).value()));
        const auto still = make(domain(), {.plate_count = 1, .speed_cm_per_year = 0});
        const auto unchanged = advance_tectonics(still, 17).value();
        CHECK(still.configuration().surface_relaxation == 0);
        CHECK(std::ranges::equal(unchanged.heights(), still.heights()));
        for (std::size_t i = 0; i < still.cells().size(); ++i) {
            const auto before = still.cells()[i], after = unchanged.cells()[i];
            CHECK(after.plate == before.plate && after.continental == before.continental && after.crust_age == 17);
        }
    }
    void boundaries() {
        for (const auto& shape : {domain(1, 1), domain(1, 13), domain(17, 1), domain(2, 2)}) {
            const auto state = make(shape);
            CHECK(state.plates().size() == std::min<Index>(8, shape.cells()));
            const auto next = advance_tectonics(state, 8).value();
            CHECK(next.tick() == 8);
            inspect(next);
            CHECK(same(next, advance_tectonics(advance_tectonics(state, 3).value(), 5).value()));
        }
        const auto still = make(domain(), {.speed_cm_per_year = 0});
        const auto next = advance_tectonics(still, 9).value();
        CHECK(std::ranges::equal(still.heights(), next.heights()));
        CHECK(next.measurements().moved_cells == 0 && next.measurements().collisions == 0 && next.measurements().rifts == 0);
        for (const auto& cell : next.cells())
            CHECK(cell.crust_age == 9);
        const auto maximum = domain(1024, 512);
        CHECK(tectonic_start_requirements(maximum)->work <= tectonic_hard_limits.work);
        CHECK(tectonic_start_requirements(maximum)->storage_bytes <= tectonic_hard_limits.storage_bytes);
    }
    void interactions() {
        const auto shape = domain(19, 13);
        const std::vector<Height> heights(static_cast<std::size_t>(shape.cells()), 100);
        const TectonicConfiguration config{.collision_uplift = 100, .rift_subsidence = 100, .minimum_height = -1, .maximum_height = 101};
        bool exercised = false;
        for (Index seed = 0; seed < 16; ++seed) {
            const auto state = start_tectonics(shape, heights, {seed, 91, 7}, config).value();
            const auto next = advance_tectonics(state, 8).value();
            inspect(next);
            if (next.measurements().collisions == 0)
                continue;
            CHECK(next.measurements().rifts == next.measurements().collisions);
            CHECK(next.measurements().minimum == -1);
            CHECK(next.measurements().maximum == 101);
            CHECK(next.measurements().continental_cells < state.measurements().continental_cells);
            CHECK(next.measurements().oceanic_cells > 0);
            CHECK(std::ranges::any_of(next.cells(), [](auto cell) { return !cell.continental && cell.crust_age == 0; }));
            CHECK(std::ranges::all_of(state.heights(), [](Height value) { return value == 100; }));
            exercised = true;
            break;
        }
        CHECK(exercised);
    }
    void balance() {
        const auto shape = domain(33, 21);
        for (const double fraction : {0.0, .15, .65, 1.0}) {
            const auto state = make(shape, {.target_ocean_fraction = fraction});
            const auto snapshot = state;
            const auto expected = static_cast<Index>(std::llround(fraction * static_cast<double>(shape.cells())));
            auto current = state;
            for (unsigned step = 0; step < 64; ++step) {
                current = advance_tectonics(current, 1).value();
                CHECK(static_cast<Index>(std::ranges::count_if(current.heights(), [](Height value) { return value <= 0; })) == expected);
                inspect(current);
            }
            CHECK(same(current, advance_tectonics(state, 64).value()));
            CHECK(same(current, advance_tectonics(advance_tectonics(state, 30).value(), 34).value()));
            CHECK(same(state, snapshot));
            CHECK(std::ranges::equal(current.plates(), state.plates()));
        }

        const std::vector<Height> flat(static_cast<std::size_t>(shape.cells()), -20);
        const auto state = start_tectonics(shape, flat, {42, 91, 7},
            {.plate_count = 1, .speed_cm_per_year = 0, .target_ocean_fraction = .65}).value();
        const auto next = advance_tectonics(state, 1).value();
        const auto land = static_cast<Index>(std::ranges::count_if(next.heights(), [](Height value) { return value > 0; }));
        CHECK(land == shape.cells() - static_cast<Index>(std::llround(.65 * static_cast<double>(shape.cells()))));
        CHECK(std::ranges::all_of(next.cells(), [](auto cell) { return !cell.continental && cell.crust_age == 1; }));
        std::vector<bool> visited(static_cast<std::size_t>(shape.cells()));
        std::vector<Index> frontier;
        for (Index i = 0; i < shape.cells(); ++i) {
            if (next.heights()[static_cast<std::size_t>(i)] > 0) {
                frontier.push_back(i);
                visited[static_cast<std::size_t>(i)] = true;
                break;
            }
        }
        for (std::size_t i = 0; i < frontier.size(); ++i) {
            const auto cell = frontier[i], x = cell % 33, y = cell / 33;
            const std::array<Index, 4> adjacent{(x + 32) % 33 + y * 33, (x + 1) % 33 + y * 33,
                x + (y + 20) % 21 * 33, x + (y + 1) % 21 * 33};
            for (const auto other : adjacent) {
                if (visited[static_cast<std::size_t>(other)] || next.heights()[static_cast<std::size_t>(other)] <= 0) continue;
                visited[static_cast<std::size_t>(other)] = true;
                frontier.push_back(other);
            }
        }
        CHECK(frontier.size() == land);
        CHECK(same(next, advance_tectonics(next, 0).value()));
        CHECK(std::ranges::equal(state.heights(), flat));

        const auto requirements = tectonic_advance_requirements(state, 3).value();
        TectonicBudgets exact{requirements.cells, requirements.storage_bytes, requirements.work, 3};
        CHECK(same(advance_tectonics(state, 3, exact).value(), advance_tectonics(state, 3).value()));
        --exact.storage_bytes;
        {
            Deny deny;
            error_is(advance_tectonics(state, 3, exact), FailureKind::budget_refused, TectonicReason::storage);
        }
        const auto wide = make(shape, {.minimum_height = std::numeric_limits<Height>::min(),
            .maximum_height = std::numeric_limits<Height>::max(), .target_ocean_fraction = .65});
        {
            Deny deny;
            error_is(advance_tectonics(wide, 1), FailureKind::budget_refused, TectonicReason::storage);
        }
        CHECK(same(wide, advance_tectonics(wide, 0).value()));
        std::stop_source cancelled;
        TectonicAllocation::cancel_next = &cancelled;
        error_is(advance_tectonics(state, 3, tectonic_hard_limits, cancelled.get_token()),
            FailureKind::cancelled, TectonicReason::cancelled);
        CHECK(std::ranges::equal(state.heights(), flat));
    }
    void relaxation() {
        const auto shape = domain(15, 11);
        std::vector<Height> heights(static_cast<std::size_t>(shape.cells()), -200);
        for (Index y = 2; y <= 8; ++y)
            for (Index x = 3; x <= 11; ++x)
                heights[static_cast<std::size_t>(x + 15 * y)] = 900;
        const auto island = std::size_t{0}, pond = std::size_t{6 + 15 * 5}, rift = std::size_t{9 + 15 * 5};
        heights[island] = 1;
        heights[pond] = -1;
        heights[rift] = -100;
        const auto state = start_tectonics(shape, heights, {42, 91, 7},
            {.plate_count = 1, .speed_cm_per_year = 0, .surface_relaxation = 70}).value();
        const auto snapshot = state;
        const auto next = advance_tectonics(state, 1).value();
        CHECK(next.heights()[island] <= 0);
        CHECK(next.heights()[pond] > 0);
        CHECK(next.heights()[rift] < 0);
        CHECK(advance_tectonics(state, 24)->heights()[rift] < 0);
        CHECK(roughness(next) < roughness(state));
        CHECK(next.measurements().moved_cells == 0 && next.measurements().collisions == 0 && next.measurements().rifts == 0);
        CHECK(std::ranges::equal(next.plates(), state.plates()));
        for (std::size_t i = 0; i < state.cells().size(); ++i) {
            const auto before = state.cells()[i], after = next.cells()[i];
            CHECK(after.plate == before.plate && after.continental == before.continental && after.crust_age == 1);
        }
        CHECK(!next.cells()[pond].continental && next.cells()[island].continental);
        CHECK(same(state, snapshot));
        CHECK(std::ranges::equal(state.heights(), heights));
        inspect(next);

        for (const Height sea : {std::numeric_limits<Height>::min(), Height{0}, std::numeric_limits<Height>::max()}) {
            const std::array<Height, 4> extremes{std::numeric_limits<Height>::min(), std::numeric_limits<Height>::max(),
                std::numeric_limits<Height>::max(), std::numeric_limits<Height>::min()};
            const auto extreme = start_tectonics(domain(2, 2), extremes, {42, 91, 7},
                {.plate_count = 1, .speed_cm_per_year = 0, .sea_level = sea,
                 .minimum_height = std::numeric_limits<Height>::min(), .maximum_height = std::numeric_limits<Height>::max(),
                 .surface_relaxation = 100}).value();
            inspect(advance_tectonics(extreme, 3).value());
        }

        for (const auto& small : {domain(1, 1), domain(1, 13), domain(17, 1), domain(2, 2), domain(33, 21)}) {
            for (const double fraction : {0.0, .65, 1.0}) {
                const TectonicConfiguration config{.target_ocean_fraction = fraction, .surface_relaxation = 70};
                const auto initial = make(small, config), saved = initial;
                const auto evolved = advance_tectonics(initial, 24).value();
                CHECK(same(evolved, advance_tectonics(advance_tectonics(initial, 9).value(), 15).value()));
                CHECK(same(evolved, advance_tectonics(initial, 24).value()));
                CHECK(water_cells(evolved) == static_cast<Index>(std::llround(fraction * static_cast<double>(small.cells()))));
                CHECK(same(initial, saved));
                inspect(evolved);
            }
        }

        const auto baseline = make(shape), enabled = make(shape, {.surface_relaxation = 70});
        CHECK(same(advance_tectonics(enabled, 9).value(), advance_tectonics(advance_tectonics(enabled, 2).value(), 7).value()));
        CHECK(same(enabled, advance_tectonics(enabled, 0).value()));
        const auto plain_start = tectonic_start_requirements(shape).value();
        const auto relaxed_start = tectonic_start_requirements(shape, {.surface_relaxation = 70}).value();
        CHECK(plain_start.storage_bytes == relaxed_start.storage_bytes && plain_start.work == relaxed_start.work);
        const auto plain = tectonic_advance_requirements(baseline, 3).value();
        const auto relaxed = tectonic_advance_requirements(enabled, 3).value();
        CHECK(plain.storage_bytes == relaxed.storage_bytes);
        CHECK(relaxed.work - plain.work == 24 * shape.cells() * 3);
        CHECK(tectonic_advance_requirements(baseline, 0)->work == tectonic_advance_requirements(enabled, 0)->work);
        const TectonicBudgets exact{relaxed.cells, relaxed.storage_bytes, relaxed.work, 3};
        CHECK(same(advance_tectonics(enabled, 3, exact).value(), advance_tectonics(enabled, 3).value()));
        for (const auto reason : {TectonicReason::cells, TectonicReason::storage, TectonicReason::work, TectonicReason::ticks}) {
            auto budget = exact;
            if (reason == TectonicReason::cells) --budget.cells;
            if (reason == TectonicReason::storage) --budget.storage_bytes;
            if (reason == TectonicReason::work) --budget.work;
            if (reason == TectonicReason::ticks) --budget.ticks;
            Deny deny;
            error_is(advance_tectonics(enabled, 3, budget), FailureKind::budget_refused, reason);
        }
        std::stop_source stopped;
        stopped.request_stop();
        error_is(advance_tectonics(enabled, 3, tectonic_hard_limits, stopped.get_token()), FailureKind::cancelled, TectonicReason::cancelled);
        std::stop_source during;
        TectonicAllocation::cancel_next = &during;
        error_is(advance_tectonics(enabled, 3, tectonic_hard_limits, during.get_token()), FailureKind::cancelled, TectonicReason::cancelled);
        CHECK(same(enabled, make(shape, {.surface_relaxation = 70})));
    }
    void coherence() {
        const auto shape = domain(32, 24);
        std::vector<Height> heights(static_cast<std::size_t>(shape.cells()));
        // Two broad connected continental hills separated by a deep ocean basin.
        // The same initial geography is used for each seeded plate motion.
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 32; ++x) {
                const auto first = 96 - 2 * ((x - 8) * (x - 8) + (y - 12) * (y - 12));
                const auto second = 72 - 2 * ((x - 24) * (x - 24) + (y - 8) * (y - 8));
                heights[static_cast<std::size_t>(x + 32 * y)] = static_cast<Height>(std::clamp(std::max(first, second), -107, 143));
            }
        std::array<double, 2> total{};
        for (const Index seed : {Index{1}, Index{42}, Index{345}}) {
            for (std::size_t variant = 0; variant < total.size(); ++variant) {
                const auto relaxation = variant == 0 ? 0u : 70u;
                auto state = start_tectonics(shape, heights, {seed, 91, 7},
                    {.minimum_height = -107, .maximum_height = 143, .target_ocean_fraction = .65,
                     .surface_relaxation = relaxation}).value();
                for (unsigned step = 0; step < 1000; ++step) {
                    state = advance_tectonics(state, 1).value();
                    total[variant] += largest_land_fraction(state);
                    CHECK(water_cells(state) == static_cast<Index>(std::llround(.65 * static_cast<double>(shape.cells()))));
                }
                CHECK(state.tick() == 1000);
                inspect(state);
            }
        }
        // Connectivity fluctuates with collisions; compare the time/seed average.
        CHECK(total[1] > total[0]);
    }
    void invalid() {
        const auto shape = domain(3, 2);
        const auto heights = relief(shape);
        const auto volume = Domain::checked(std::array<Index, 3>{3, 2, 1}).value();
        error_is(start_tectonics(volume, heights, {}), FailureKind::invalid_input, TectonicReason::dimensions);
        error_is(start_tectonics(shape, std::span<const Height>(heights).first(1), {}), FailureKind::invalid_input, TectonicReason::shape);
        for (const auto& config :
             {TectonicConfiguration{.plate_count = 0},
              {.plate_count = 65},
              {.cell_metres = 0},
              {.cell_metres = std::numeric_limits<double>::quiet_NaN()},
              {.years_per_tick = 0},
              {.speed_cm_per_year = -1},
              {.speed_cm_per_year = 6},
              {.collision_uplift = -1},
              {.rift_subsidence = -1},
              {.minimum_height = 1},
              {.maximum_height = -1},
              {.target_ocean_fraction = -.1},
              {.target_ocean_fraction = 1.1},
              {.target_ocean_fraction = std::numeric_limits<double>::quiet_NaN()},
              {.target_ocean_fraction = std::numeric_limits<double>::infinity()},
              {.maximum_height = 0, .target_ocean_fraction = .65},
              {.surface_relaxation = 101},
              {.surface_relaxation = std::numeric_limits<std::uint32_t>::max()}}) {
            error_is(start_tectonics(shape, heights, {}, config), FailureKind::invalid_input, TectonicReason::parameters);
        }
        auto outside = heights;
        outside[0] = -1201;
        error_is(start_tectonics(shape, outside, {}), FailureKind::invalid_input, TectonicReason::heights);
        const auto huge = Domain::checked(std::array<Index, 2>{std::numeric_limits<Index>::max(), 1}).value();
        error_is(tectonic_start_requirements(huge), FailureKind::invalid_input, TectonicReason::overflow);
    }
    void limits() {
        const auto shape = domain();
        const auto heights = relief(shape);
        const auto start = tectonic_start_requirements(shape).value();
        const TectonicBudgets exact{start.cells, start.storage_bytes, start.work, 0};
        CHECK(same(start_tectonics(shape, heights, {42, 91, 7}, {}, exact).value(), make(shape)));
        for (const auto reason : {TectonicReason::cells, TectonicReason::storage, TectonicReason::work}) {
            auto budget = exact;
            if (reason == TectonicReason::cells)
                --budget.cells;
            if (reason == TectonicReason::storage)
                --budget.storage_bytes;
            if (reason == TectonicReason::work)
                --budget.work;
            Deny deny;
            error_is(start_tectonics(shape, heights, {}, {}, budget), FailureKind::budget_refused, reason);
        }
        const auto state = make(shape), snapshot = state;
        const auto advance = tectonic_advance_requirements(state, 5).value();
        const TectonicBudgets admitted{advance.cells, advance.storage_bytes, advance.work, 5};
        CHECK(same(advance_tectonics(state, 5, admitted).value(), advance_tectonics(state, 5).value()));
        for (const auto reason : {TectonicReason::cells, TectonicReason::storage, TectonicReason::work, TectonicReason::ticks}) {
            auto budget = admitted;
            if (reason == TectonicReason::cells)
                --budget.cells;
            if (reason == TectonicReason::storage)
                --budget.storage_bytes;
            if (reason == TectonicReason::work)
                --budget.work;
            if (reason == TectonicReason::ticks)
                --budget.ticks;
            Deny deny;
            error_is(advance_tectonics(state, 5, budget), FailureKind::budget_refused, reason);
        }
        error_is(advance_tectonics(state, 257), FailureKind::budget_refused, TectonicReason::ticks);
        bool propagated = false;
        try {
            Deny deny;
            static_cast<void>(advance_tectonics(state, 1));
        } catch (const std::bad_alloc&) {
            propagated = true;
        }
        CHECK(propagated);
        CHECK(same(state, snapshot));
    }
    void cancellation() {
        const auto shape = domain();
        const auto heights = relief(shape);
        const auto state = make(shape), snapshot = state;
        std::stop_source stopped;
        stopped.request_stop();
        error_is(
            start_tectonics(shape, heights, {}, {}, tectonic_hard_limits, stopped.get_token()), FailureKind::cancelled,
            TectonicReason::cancelled
        );
        error_is(advance_tectonics(state, 3, tectonic_hard_limits, stopped.get_token()), FailureKind::cancelled, TectonicReason::cancelled);
        std::stop_source during_start;
        TectonicAllocation::cancel_next = &during_start;
        error_is(
            start_tectonics(shape, heights, {}, {}, tectonic_hard_limits, during_start.get_token()), FailureKind::cancelled,
            TectonicReason::cancelled
        );
        std::stop_source during_advance;
        TectonicAllocation::cancel_next = &during_advance;
        error_is(
            advance_tectonics(state, 3, tectonic_hard_limits, during_advance.get_token()), FailureKind::cancelled, TectonicReason::cancelled
        );
        CHECK(same(state, snapshot));
        CHECK(std::ranges::equal(heights, relief(shape)));
    }
}

int main(int argc, char** argv) {
    struct Case {
        std::string_view name;
        void (*run)();
    };
    constexpr std::array cases{Case{"tectonic_persistent", persistent},    Case{"tectonic_transport", transport},
                               Case{"tectonic_boundaries", boundaries},    Case{"tectonic_interactions", interactions},
                               Case{"tectonic_invalid", invalid},          Case{"tectonic_limits", limits},
                               Case{"tectonic_cancellation", cancellation}, Case{"tectonic_balance", balance},
                               Case{"tectonic_relaxation", relaxation},     Case{"tectonic_coherence", coherence}};
    const std::string_view selection = argc == 2 ? argv[1] : "all";
    unsigned passed = 0;
    try {
        for (const auto& test : cases) {
            if (selection != "all" && selection != test.name)
                continue;
            test.run();
            ++passed;
            std::cout << "PASS " << test.name << '\n';
        }
        CHECK(passed != 0);
        std::cout << passed << " tectonic cases, " << assertions << " assertions\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Tectonic check failed: " << error.what() << '\n';
        return 1;
    }
}
