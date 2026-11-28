#include <cheryl/generation/geography.h>
#include <cheryl/generation/biomes.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>

namespace {
    using namespace ProcGen;
    void check(bool success, const char* message) {
        if (!success) throw std::runtime_error(message);
    }
    template <class Exception, class Operation> void rejects(Operation&& operation, const char* message) {
        try { operation(); }
        catch (const Exception&) { return; }
        throw std::runtime_error(message);
    }
    void regions() {
        const std::vector<Height> heights{
            1, 1, 0, 1, 1,
            1, 1, 0, 0, 1,
            0, 1, 0, 1, 1};
        const auto map = describe_geography(17, 5, 3, heights, 0, 3);
        check(map.land_cells == 10 && map.water_cells == 5 && map.continents.size() == 2,
              "finite land component coverage");
        check(map == describe_geography(17, 5, 3, heights, 0, 3), "geography replay");
        for (std::size_t i = 0; i < heights.size(); ++i) {
            if (heights[i] <= 0) {
                check(map.continent_ids[i] == no_geographic_id && map.region_ids[i] == no_geographic_id,
                      "water received labels");
                continue;
            }
            const auto id = map.region_ids[i];
            const auto& region = map.regions.at(id);
            check(region.continent == map.continent_ids[i] && region.cells <= 3 && region.cells > 0,
                  "region crossed component or size bound");
        }
        for (const auto& region : map.regions) {
            std::vector<bool> seen(heights.size());
            const auto first = std::ranges::find(map.region_ids, region.id);
            std::vector<std::size_t> frontier{static_cast<std::size_t>(first - map.region_ids.begin())};
            seen[frontier.front()] = true;
            for (std::size_t next = 0; next < frontier.size(); ++next) {
                const auto cell = frontier[next], x = cell % 5, y = cell / 5;
                check(x >= region.bounds.min_x && x <= region.bounds.max_x &&
                      y >= region.bounds.min_y && y <= region.bounds.max_y, "region bounds");
                const auto visit = [&](std::size_t other) {
                    if (!seen[other] && map.region_ids[other] == region.id) {
                        seen[other] = true;
                        frontier.push_back(other);
                    }
                };
                if (x > 0) visit(cell - 1);
                if (x < 4) visit(cell + 1);
                if (y > 0) visit(cell - 5);
                if (y < 2) visit(cell + 5);
            }
            check(frontier.size() == region.cells, "region connectivity");
        }
        auto copy = map;
        copy.region_ids.front() = no_geographic_id;
        check(map.region_ids.front() != no_geographic_id, "geography copy aliases source");
        for (const auto shape : {std::array<std::uint32_t, 2>{1, 1}, {1, 9}, {9, 1}}) {
            for (const Height value : {0, 1}) {
                const std::vector<Height> line(static_cast<std::size_t>(shape[0]) * shape[1], value);
                const auto described = describe_geography(17, shape[0], shape[1], line, 0, 2);
                check(described.land_cells == (value ? line.size() : 0), "unit axis coverage");
                check(described.continents.size() == (value ? 1u : 0u), "unit axis components");
            }
        }
    }
    void landmasses() {
        const auto domain = Domain::checked(std::array<Index, 2>{13, 11}).value();
        std::vector<Height> noise(static_cast<std::size_t>(domain.cells()));
        for (std::size_t i = 0; i < noise.size(); ++i)
            noise[i] = static_cast<Height>((i * 47 + 11) % 201) - 100;
        TectonicConfiguration model;
        model.sea_level = -93;
        const std::vector<Height> ocean(noise.size(), model.sea_level);
        const auto plates = start_tectonics(domain, ocean, {27, 0x746563746f6e6963, 7}, model).value();
        const auto retained_noise = noise;
        LandmassConfiguration config{LandmassAlgorithm::Continents, .65, 4, 23};
        const auto initial = compose_landmasses(config, 27, plates, noise);
        check(initial == compose_landmasses(config, 27, plates, noise), "landmass replay");
        check(initial != compose_landmasses(config, 28, plates, noise), "landmass seed ignored");
        config.region_cells = 46;
        check(initial == compose_landmasses(config, 27, plates, noise), "region policy changed terrain");
        for (const auto algorithm : {LandmassAlgorithm::Continents, LandmassAlgorithm::Archipelago, LandmassAlgorithm::Noise}) {
            config.algorithm = algorithm;
            for (const double fraction : {0.0, .1, .65, .9, 1.0}) {
                config.ocean_fraction = fraction;
                const auto result = compose_landmasses(config, 27, plates, noise);
                const auto water = std::ranges::count_if(result, [&](Height h) { return h <= model.sea_level; });
                check(water == std::llround(fraction * static_cast<double>(noise.size())), "exact ocean quota");
                check(std::ranges::all_of(result, [&](Height h) {
                    return h >= model.minimum_height && h <= model.maximum_height;
                }), "landmass height bounds");
            }
        }
        check(noise == retained_noise && std::ranges::equal(plates.heights(), ocean), "landmass mutated input");
        std::stop_source stopped;
        stopped.request_stop();
        rejects<std::runtime_error>([&] {
            static_cast<void>(compose_landmasses(config, 27, plates, noise, stopped.get_token()));
        }, "landmass cancellation");
        rejects<std::runtime_error>([&] {
            static_cast<void>(describe_geography(27, 13, 11, noise, -93, 23, stopped.get_token()));
        }, "geography cancellation");
        const auto aged = advance_tectonics(plates, 1).value();
        rejects<std::invalid_argument>([&] {
            static_cast<void>(compose_landmasses(config, 27, aged, noise));
        }, "aged crust admitted");
        rejects<std::invalid_argument>([&] {
            static_cast<void>(compose_landmasses(config, 27, plates, std::span(noise).first(1)));
        }, "noise extent mismatch admitted");
    }
    void climatology() {
        const ClimatologyConfiguration config{80, -80, 23.5, 90};
        std::vector<Height> heights(11 * 9, 20);
        for (std::size_t i = 0; i < heights.size(); ++i)
            if (i % 11 < 2) heights[i] = -20;
        const auto before = heights;
        const auto annual = generate_biomes(config, 11, 9, heights, 0);
        check(annual == generate_biomes(config, 11, 9, heights, 0), "climatology replay");
        check(heights == before && std::accumulate(annual.counts.begin(), annual.counts.end(), std::uint64_t{}) == heights.size(),
              "climatology coverage or input mutation");
        for (const auto& cell : annual.cells) {
            const auto total = std::accumulate(cell.monthly_rainfall_mm.begin(), cell.monthly_rainfall_mm.end(), 0.f);
            check(total == cell.annual_rainfall_mm, "monthly rainfall does not sum to annual rainfall");
            check(std::isfinite(cell.temperature_c) && std::isfinite(cell.rainfall_mm) &&
                  cell.wetness >= 0 && cell.wetness <= 1, "invalid sampled climate");
        }
        auto winter = annual;
        sample_season(winter, config, 270);
        check(winter != annual && winter.counts == annual.counts, "season changed classification");
        for (std::size_t i = 0; i < annual.cells.size(); ++i) {
            const auto& a = annual.cells[i];
            const auto& b = winter.cells[i];
            check(a.biome == b.biome && a.annual_rainfall_mm == b.annual_rainfall_mm &&
                  a.monthly_rainfall_mm == b.monthly_rainfall_mm && a.annual_temperature_c == b.annual_temperature_c,
                  "season mutated annual climate");
        }
        check(annual.cells.front().temperature_c > winter.cells.front().temperature_c &&
              annual.cells.back().temperature_c < winter.cells.back().temperature_c, "hemisphere reversal");
        sample_season(winter, config, 90 + 360 * 13);
        check(winter == annual, "calendar does not repeat");
        const ClimatologyConfiguration no_tilt{45, 45, 0, 90};
        auto constant = generate_biomes(no_tilt, 11, 9, heights, 0);
        const auto retained = constant;
        sample_season(constant, no_tilt, 270);
        check(constant == retained, "zero tilt changed season");
        std::stop_source stopped;
        stopped.request_stop();
        rejects<std::runtime_error>([&] {
            static_cast<void>(generate_biomes(config, 11, 9, heights, 0, stopped.get_token()));
        }, "climatology cancellation");
        auto cancelled = annual;
        rejects<std::runtime_error>([&] { sample_season(cancelled, config, 270, stopped.get_token()); }, "season cancellation");
        check(cancelled == annual, "pre-cancelled seasonal update mutated input");
        for (const auto shape : {std::array<std::uint32_t, 2>{1, 1}, {1, 7}, {7, 1}}) {
            const std::vector<Height> line(static_cast<std::size_t>(shape[0]) * shape[1], 0);
            const auto tiny = generate_biomes({90, -90, 60, 359}, shape[0], shape[1], line, 0);
            check(tiny.counts[static_cast<std::size_t>(Biome::Ocean)] == line.size(), "tiny polar ocean coverage");
        }
        check(classify_biome(26, 3, 3000, 100) == Biome::TropicalRainforest &&
              classify_biome(25, 10, 60, 0) == Biome::Desert &&
              classify_biome(-15, 4, 300, 10) == Biome::Ice, "biome thresholds");
    }
    void invalid_inputs() {
        for (auto config : {LandmassConfiguration{static_cast<LandmassAlgorithm>(33), .65, 4, 23},
                            {LandmassAlgorithm::Continents, std::numeric_limits<double>::quiet_NaN(), 4, 23},
                            {LandmassAlgorithm::Continents, 1.1, 4, 23},
                            {LandmassAlgorithm::Continents, .65, 0, 23},
                            {LandmassAlgorithm::Continents, .65, 4, 0}})
            rejects<std::invalid_argument>([&] { validate_landmass_configuration(config); }, "invalid landmass config admitted");
        for (auto config : {ClimatologyConfiguration{91, -80, 23.5, 90}, {80, -91, 23.5, 90},
                            {-81, -80, 23.5, 90}, {80, -80, 61, 90}, {80, -80, 23.5, 360},
                            {80, -80, std::numeric_limits<double>::quiet_NaN(), 90}})
            rejects<std::invalid_argument>([&] { validate_climatology_configuration(config); }, "invalid climatology config admitted");
        const std::array<Height, 1> heights{0};
        rejects<std::invalid_argument>([&] { static_cast<void>(describe_geography(1, 0, 1, heights, 0, 1)); }, "zero width admitted");
        rejects<std::invalid_argument>([&] { static_cast<void>(describe_geography(1, 1, 1, heights, 0, 0)); }, "zero region size admitted");
        rejects<std::invalid_argument>([&] { static_cast<void>(generate_biomes({80, -80, 23.5, 90}, 2, 1, heights, 0)); }, "biome extent mismatch admitted");
    }
}
int main() {
    try {
        regions(); landmasses(); climatology(); invalid_inputs();
        std::cout << "world geography and climatology tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
