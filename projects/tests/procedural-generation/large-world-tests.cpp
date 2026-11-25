#include <cheryl/generation/channels.h>
#include <cheryl/generation/world-limits.h>
#include <cheryl/generation/regional.h>
#include <cheryl/generation/settlement-sites.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
    using namespace ProcGen;
    constexpr Index width = 640, height = 480, count = width * height, threshold = 24;
    constexpr StreamKey key{42, UINT64_C(0x67656f6772617068), 7};
    constexpr ElevationConfiguration terrain{7, -80, 120};
    std::size_t assertions = 0;

    void check(bool valid, const char* expression, int line) {
        ++assertions;
        if (!valid)
            throw std::runtime_error("line " + std::to_string(line) + ": " + expression);
    }
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

    std::size_t offset(Index index) { return static_cast<std::size_t>(index); }

    template <class T, class Error> T value(std::expected<T, Error> result, const char* stage) {
        if (!result)
            throw std::runtime_error(std::string(stage) + " refused: kind=" +
                                     std::to_string(static_cast<int>(result.error().kind)) + ", reason=" +
                                     std::to_string(static_cast<int>(result.error().reason)));
        return std::move(*result);
    }

    void near(double actual, double expected, double tolerance = 1e-10) {
        CHECK(std::isfinite(actual));
        CHECK(std::isfinite(expected));
        CHECK(std::abs(actual - expected) <= tolerance * std::max({1.0, std::abs(actual), std::abs(expected)}));
    }

    template <class Function> void neighbors(Index cell, Function inspect) {
        if (cell % width > 0) inspect(cell - 1);
        if (cell % width + 1 < width) inspect(cell + 1);
        if (cell >= width) inspect(cell - width);
        if (cell + width < count) inspect(cell + width);
    }

    bool adjacent(Index a, Index b) {
        const auto ax = a % width, ay = a / width, bx = b % width, by = b / width;
        return (ax > bx ? ax - bx : bx - ax) + (ay > by ? ay - by : by - ay) == 1;
    }

    ClimateContext context(double metres = 250) {
        ClimateContext result;
        result.expected_revision = {1, 1};
        result.frame = {metres, metres, 10, 0, 40, 0, RowNorth::decreasing};
        result.calendar = {86'400, 360, 1, 0, 23.5};
        return result;
    }

    void refused_caps() {
        const std::array<Index, 2> axes{world_max_cells + 1, 1};
        const auto domain = value(Domain::checked(axes), "oversized domain");
        const std::array<Index, 1> outlet{0};
        const auto elevation = generate_elevation(axes, key, terrain, elevation_hard_limits);
        CHECK(!elevation);
        CHECK(elevation.error().kind == FailureKind::budget_refused);
        CHECK(elevation.error().reason == ElevationReason::cells);
        // Admission must reject these domains before inspecting absent payloads.
        const auto drainage = analyze_drainage({domain, {}, {}}, drainage_hard_limits);
        CHECK(!drainage);
        CHECK(drainage.error().kind == FailureKind::budget_refused);
        CHECK(drainage.error().reason == DrainageReason::cells);
        const auto spill = analyze_spill({domain, {}, outlet}, spill_hard_limits);
        CHECK(!spill);
        CHECK(spill.error().kind == FailureKind::budget_refused);
        CHECK(spill.error().reason == SpillReason::cells);
        const auto channels = extract_channels({domain, {}, {}, outlet}, threshold, channel_hard_limits);
        CHECK(!channels);
        CHECK(channels.error().kind == FailureKind::budget_refused);
        CHECK(channels.error().reason == ChannelReason::cells);

        const std::array<Index, 2> long_axes{regional_max_axis + 1, 1};
        const auto long_domain = value(Domain::checked(long_axes), "over-axis domain");
        CHECK(long_domain.cells() < world_max_cells);
        const std::vector<Height> heights(offset(long_domain.cells()), 0);
        const std::vector<ClimateSurface> surface(offset(long_domain.cells()));
        const auto climate = derive_climate({long_domain, heights, surface, {1, 1}}, context(1), 0, climate_hard_limits);
        CHECK(!climate);
        CHECK(climate.error().kind == FailureKind::budget_refused);
        CHECK(climate.error().reason == ClimateReason::cells);
    }

    std::vector<Index> outlets() {
        std::vector<Index> result;
        for (Index cell = 0; cell < count; ++cell)
            if (cell % width == 0 || cell % width + 1 == width || cell < width || cell >= count - width)
                result.push_back(cell);
        CHECK(result.back() == count - 1);
        // Exact sentinels straddle the former fixed 65,536-cell outlet bitset.
        result.push_back(65'535);
        result.push_back(65'536);
        return result;
    }

    void check_drainage(const Elevation& elevation, const Drainage& drainage, const std::vector<bool>& declared) {
        CHECK(drainage.descriptor().domain == elevation.descriptor().domain);
        CHECK(drainage.cells().size() == count);
        CHECK(std::ranges::equal(drainage.source_heights(), elevation.heights()));
        std::vector<Index> units(offset(count), 1), incoming(offset(count), 0), order;
        order.reserve(offset(count));
        for (Index i = 0; i < count; ++i) {
            const auto& cell = drainage.cells()[offset(i)];
            CHECK(cell.terminal < count);
            Index receiver = no_receiver;
            std::int64_t maximum_drop = 0;
            if (!declared[offset(i)]) {
                neighbors(i, [&](Index next) {
                    const auto drop = static_cast<std::int64_t>(elevation.heights()[offset(i)]) - elevation.heights()[offset(next)];
                    if (drop > maximum_drop || (drop == maximum_drop && drop > 0 && next < receiver)) {
                        maximum_drop = drop;
                        receiver = next;
                    }
                });
            }
            CHECK(cell.receiver == receiver);
            if (receiver == no_receiver) {
                CHECK(cell.terminal == i);
                CHECK(cell.kind == (declared[offset(i)] ? TerminalKind::outlet : TerminalKind::sink));
            } else {
                CHECK(cell.kind == TerminalKind::none);
                CHECK(cell.terminal == drainage.cells()[offset(receiver)].terminal);
                ++incoming[offset(receiver)];
            }
        }
        for (Index i = 0; i < count; ++i)
            if (incoming[offset(i)] == 0) order.push_back(i);
        for (std::size_t cursor = 0; cursor < order.size(); ++cursor) {
            const auto cell = order[cursor];
            const auto receiver = drainage.cells()[offset(cell)].receiver;
            if (receiver != no_receiver) {
                units[offset(receiver)] += units[offset(cell)];
                if (--incoming[offset(receiver)] == 0) order.push_back(receiver);
            }
        }
        CHECK(order.size() == count);
        Index terminal_units = 0;
        for (Index i = 0; i < count; ++i) {
            CHECK(drainage.cells()[offset(i)].contributing == units[offset(i)]);
            if (drainage.cells()[offset(i)].receiver == no_receiver) terminal_units += units[offset(i)];
        }
        CHECK(terminal_units == count);
    }

    std::vector<Index> check_spill(const Elevation& elevation, const Spill& spill, const std::vector<bool>& declared) {
        CHECK(spill.descriptor().domain == elevation.descriptor().domain);
        CHECK(spill.cells().size() == count);
        std::vector<Index> by_rank(offset(count), no_receiver);
        for (Index i = 0; i < count; ++i) {
            const auto& cell = spill.cells()[offset(i)];
            CHECK(cell.original == elevation.heights()[offset(i)]);
            CHECK(cell.effective >= cell.original);
            CHECK(cell.depth == static_cast<Index>(static_cast<std::int64_t>(cell.effective) - cell.original));
            CHECK(cell.rank < count);
            CHECK(by_rank[offset(cell.rank)] == no_receiver);
            by_rank[offset(cell.rank)] = i;
            CHECK(cell.outlet < count);
            CHECK(declared[offset(cell.outlet)]);
            if (declared[offset(i)]) {
                CHECK(cell.parent == no_receiver);
                CHECK(cell.outlet == i);
                CHECK(cell.depth == 0);
            } else {
                CHECK(cell.parent < count);
                CHECK(adjacent(i, cell.parent));
                const auto& parent = spill.cells()[offset(cell.parent)];
                CHECK(parent.rank < cell.rank);
                CHECK(parent.outlet == cell.outlet);
                CHECK(cell.effective == std::max(cell.original, parent.effective));
                auto escape = std::numeric_limits<Height>::max();
                neighbors(i, [&](Index next) {
                    escape = std::min(escape, std::max(cell.original, spill.cells()[offset(next)].effective));
                });
                CHECK(cell.effective == escape);
            }
        }
        return by_rank;
    }

    void check_channels(const Spill& spill, const Channels& channels, std::span<const Index> by_rank) {
        CHECK(channels.descriptor().domain == spill.descriptor().domain);
        CHECK(channels.mask().size() == count);
        CHECK(channels.contributing().size() == count);
        CHECK(std::ranges::equal(channels.routing(), spill.cells()));
        std::vector<Index> units(offset(count), 1), incoming(offset(count), 0);
        std::vector<bool> nodes(offset(count), false), covered(offset(count), false);
        std::vector<unsigned char> links(offset(count), 0);
        for (Index rank = count; rank > 0; --rank) {
            const auto cell = by_rank[offset(rank - 1)];
            const auto parent = spill.cells()[offset(cell)].parent;
            if (parent != no_receiver) units[offset(parent)] += units[offset(cell)];
        }
        Index selected = 0, terminal_units = 0;
        for (Index i = 0; i < count; ++i) {
            const auto& cell = spill.cells()[offset(i)];
            CHECK(channels.contributing()[offset(i)] == units[offset(i)]);
            const auto expected = units[offset(i)] < threshold ? 0 :
                channel_selected | (cell.depth > 0 ? channel_through_fill : 0);
            CHECK(channels.mask()[offset(i)] == expected);
            if (cell.parent == no_receiver) terminal_units += units[offset(i)];
            if (expected != 0) {
                ++selected;
                if (cell.parent != no_receiver) {
                    CHECK(units[offset(cell.parent)] >= threshold);
                    ++incoming[offset(cell.parent)];
                }
            }
        }
        CHECK(selected > 0);
        CHECK(selected == channels.measurements().selected_cells);
        CHECK(terminal_units == count);
        for (const auto node : channels.nodes()) {
            CHECK(node.cell < count);
            CHECK(!nodes[offset(node.cell)]);
            CHECK(channels.mask()[offset(node.cell)] != 0);
            const auto roles = (incoming[offset(node.cell)] == 0 ? channel_source : 0) |
                (incoming[offset(node.cell)] >= 2 ? channel_junction : 0) |
                (spill.cells()[offset(node.cell)].parent == no_receiver ? channel_outlet : 0);
            CHECK(node.roles == roles);
            nodes[offset(node.cell)] = covered[offset(node.cell)] = true;
        }
        Index path_end = 0;
        for (const auto edge : channels.edges()) {
            CHECK(edge.from < channels.nodes().size());
            CHECK(edge.to < channels.nodes().size());
            CHECK(edge.offset == path_end);
            CHECK(edge.count >= 2);
            CHECK(path_end <= channels.path_cells().size());
            CHECK(edge.count <= channels.path_cells().size() - offset(path_end));
            const auto path = channels.path_cells().subspan(offset(edge.offset), offset(edge.count));
            CHECK(path.front() == channels.nodes()[offset(edge.from)].cell);
            CHECK(path.back() == channels.nodes()[offset(edge.to)].cell);
            Index filled = 0;
            for (std::size_t i = 0; i < path.size(); ++i) {
                const auto cell = path[i];
                CHECK(cell < count);
                CHECK(channels.mask()[offset(cell)] != 0);
                covered[offset(cell)] = true;
                filled += static_cast<Index>(spill.cells()[offset(cell)].depth > 0);
                if (i + 1 < path.size()) {
                    CHECK(spill.cells()[offset(cell)].parent == path[i + 1]);
                    CHECK(++links[offset(cell)] == 1);
                }
                if (i > 0 && i + 1 < path.size()) CHECK(!nodes[offset(cell)]);
            }
            CHECK(filled == edge.fill_points);
            path_end += edge.count;
        }
        CHECK(path_end == channels.path_cells().size());
        CHECK(channels.nodes().size() == channels.measurements().nodes);
        CHECK(channels.edges().size() == channels.measurements().edges);
        for (Index i = 0; i < count; ++i) {
            const auto selected_cell = channels.mask()[offset(i)] != 0;
            const auto terminal = spill.cells()[offset(i)].parent == no_receiver;
            CHECK(covered[offset(i)] == selected_cell);
            CHECK(nodes[offset(i)] == (selected_cell && (incoming[offset(i)] != 1 || terminal)));
            CHECK(links[offset(i)] == static_cast<unsigned char>(selected_cell && !terminal));
        }
    }

    void geography(const Elevation& elevation) {
        const auto chosen = outlets();
        std::vector<bool> declared(offset(count), false);
        for (const auto outlet : chosen) {
            CHECK(!declared[offset(outlet)]);
            declared[offset(outlet)] = true;
        }
        const DrainageInput input{elevation.descriptor().domain, elevation.heights(), chosen};
        const auto drainage = value(analyze_drainage(input, drainage_hard_limits), "large drainage");
        check_drainage(elevation, drainage, declared);
        CHECK(drainage.measurements().outlets == chosen.size());
        const auto spill = value(analyze_spill(input, spill_hard_limits), "large spill");
        const auto by_rank = check_spill(elevation, spill, declared);
        CHECK(spill.measurements().outlets == chosen.size());
        const ChannelInput channel_input{input.domain, input.heights, spill.cells(), chosen};
        const auto channels = value(extract_channels(channel_input, threshold, channel_hard_limits), "large channels");
        check_channels(spill, channels, by_rank);

        for (const std::array<Index, 2> invalid : {std::array<Index, 2>{65'536, 65'536}, {count - 1, count}}) {
            const auto bad_drainage = analyze_drainage({input.domain, input.heights, invalid}, drainage_hard_limits);
            CHECK(!bad_drainage);
            CHECK(bad_drainage.error().kind == FailureKind::invalid_input);
            CHECK(bad_drainage.error().reason == DrainageReason::outlets);
            const auto bad_spill = analyze_spill({input.domain, input.heights, invalid}, spill_hard_limits);
            CHECK(!bad_spill);
            CHECK(bad_spill.error().kind == FailureKind::invalid_input);
            CHECK(bad_spill.error().reason == SpillReason::outlets);
            const auto bad_channels = extract_channels({input.domain, input.heights, spill.cells(), invalid}, threshold, channel_hard_limits);
            CHECK(!bad_channels);
            CHECK(bad_channels.error().kind == FailureKind::invalid_input);
            CHECK(bad_channels.error().reason == ChannelReason::outlets);
        }

        const SettlementOptions options{4, 0, UINT32_MAX, 8};
        const auto sites = value(select_settlement_sites(elevation, options, settlement_hard_limits), "large settlement sites");
        CHECK(sites.achieved() == options.requested);
        for (const auto site : sites.sites()) {
            CHECK(site.x > 0 && site.x + 1 < width);
            CHECK(site.y > 0 && site.y + 1 < height);
            CHECK(site.index == site.x + width * site.y);
            CHECK(site.height == elevation.heights()[offset(site.index)]);
            CHECK(site.height > options.sea_level);
            for (const auto other : sites.sites()) {
                if (site.index == other.index) continue;
                const auto distance = (site.x > other.x ? site.x - other.x : other.x - site.x) +
                    (site.y > other.y ? site.y - other.y : other.y - site.y);
                CHECK(distance >= options.minimum_spacing);
            }
        }
    }

    RegionalState regional_state(const Elevation& elevation) {
        const std::vector<ClimateSurface> surfaces(offset(count));
        const auto invalid_context = context(1000);
        const auto invalid = derive_climate(elevation, surfaces, {1, 1}, invalid_context, 36, climate_hard_limits);
        CHECK(!invalid);
        CHECK(invalid.error().kind == FailureKind::unsupported);
        CHECK(invalid.error().reason == ClimateReason::projection);
        const auto baseline = value(derive_climate(elevation, surfaces, {1, 1}, context(), 36, climate_hard_limits), "large climate");
        CHECK(baseline.descriptor().domain == elevation.descriptor().domain);
        CHECK(baseline.descriptor().elevation == elevation.descriptor());
        CHECK(baseline.cells().size() == count);
        CHECK(static_cast<double>(width) * baseline.descriptor().context.frame.dx_metres <= regional_max_extent_metres);
        CHECK(static_cast<double>(height) * baseline.descriptor().context.frame.dy_metres <= regional_max_extent_metres);
        const std::vector<MoistureCell> water(offset(count), {.vapour_mm = 1, .cloud_mm = 1});
        std::vector<FlowCell> flow;
        flow.reserve(offset(count));
        for (std::size_t i = 0; i < baseline.cells().size(); ++i) {
            const auto& cell = baseline.cells()[i];
            CHECK(cell.height_tick == elevation.heights()[i]);
            near(cell.z_metres, 10.0 * elevation.heights()[i]);
            CHECK(std::isfinite(cell.air_reference_kelvin));
            flow.push_back({.surface_kelvin = 280.0 - .0065 * cell.z_metres});
        }
        const auto weather = value(start_weather(baseline, water, flow, WeatherModel{}, weather_hard_limits), "large weather");
        CHECK(weather.water().size() == count);
        CHECK(weather.flow().size() == count);
        CHECK(weather.forcing_east().size() == (width + 1) * height);
        CHECK(weather.forcing_north().size() == width * (height + 1));
        const std::vector<SoilCell> soil(offset(count), {.capacity_mm = 2});
        return value(start_regional(weather, soil, regional_hard_limits), "large regional state");
    }

    void regional(const Elevation& elevation) {
        const auto before = regional_state(elevation);
        const auto after = value(advance_regional(before, 1, regional_hard_limits), "large regional tick");
        CHECK(before.weather().tick() == 36);
        CHECK(after.state.weather().tick() == 37);
        CHECK(after.report.from_tick == 36 && after.report.to_tick == 37);
        CHECK(after.report.seconds_per_tick == 1);
        CHECK(after.state.soil().size() == count);
        CHECK(after.state.weather().water().size() == count);
        CHECK(after.state.weather().flow().size() == count);
        CHECK(after.state.weather().forcing_east().size() == (width + 1) * height);
        CHECK(after.state.weather().forcing_north().size() == width * (height + 1));
        CHECK(after.report.transfers.size() == count);
        CHECK(after.state.weather().usage().substeps_per_tick == 1);
        CHECK(after.report.water.infiltration_m3 > 0);
        CHECK(std::isfinite(after.report.water.residual_m3));
        CHECK(std::abs(after.report.water.residual_m3) <= after.report.water.tolerance_m3);
        double initial = 0, final = 0;
        for (std::size_t i = 0; i < offset(count); ++i) {
            const auto& old_water = before.weather().water()[i];
            const auto& water = after.state.weather().water()[i];
            const auto& flow = after.state.weather().flow()[i];
            const auto& soil = after.state.soil()[i];
            const auto& transfer = after.report.transfers[i];
            CHECK(before.soil()[i].water_mm == 0);
            CHECK(old_water.cloud_mm == 1);
            CHECK(std::isfinite(water.vapour_mm) && water.vapour_mm >= 0);
            CHECK(std::isfinite(water.cloud_mm) && water.cloud_mm >= 0);
            CHECK(std::isfinite(water.finite_surface_mm) && water.finite_surface_mm >= 0);
            CHECK(std::isfinite(flow.surface_kelvin) && std::isfinite(flow.potential));
            CHECK(std::isfinite(flow.east_m_s) && std::isfinite(flow.north_m_s));
            CHECK(std::hypot(flow.east_m_s, flow.north_m_s) <= after.state.weather().model().maximum_wind_m_s);
            CHECK(soil.water_mm >= 0 && soil.water_mm <= soil.capacity_mm);
            near(soil.water_mm, transfer.infiltration_mm - transfer.evaporation_mm);
            near(transfer.precipitation_mm, transfer.infiltration_mm + transfer.overflow_mm);
            initial += old_water.vapour_mm + old_water.cloud_mm + old_water.finite_surface_mm + before.soil()[i].water_mm;
            final += water.vapour_mm + water.cloud_mm + water.finite_surface_mm + soil.water_mm;
        }
        const auto& frame = before.weather().baseline().descriptor().context.frame;
        const auto volume = frame.dx_metres * frame.dy_metres / 1000.0;
        near(after.report.water.initial_m3, initial * volume);
        near(after.report.water.final_m3, final * volume);
        near(final * volume + after.report.water.overflow_export_m3,
             initial * volume + after.report.water.replenished_m3);
    }
}

int main() {
    try {
        refused_caps();
        const std::array<Index, 2> axes{width, height};
        const auto elevation = value(generate_elevation(axes, key, terrain, elevation_hard_limits), "large elevation");
        CHECK(elevation.heights().size() == count);
        CHECK(elevation.descriptor().domain.cells() == count);
        const auto [low, high] = std::minmax_element(elevation.heights().begin(), elevation.heights().end());
        CHECK(*low == elevation.measurements().minimum);
        CHECK(*high == elevation.measurements().maximum);
        geography(elevation);
        regional(elevation);
        std::cout << "PASS large world 640x480: " << assertions << " assertions\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL large world: " << error.what() << '\n';
        return 1;
    }
}
