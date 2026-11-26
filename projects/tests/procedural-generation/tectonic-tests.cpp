#include <cheryl/generation/tectonics.h>

#include <algorithm>
#include <array>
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
              {.maximum_height = -1}}) {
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
                               Case{"tectonic_cancellation", cancellation}};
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
