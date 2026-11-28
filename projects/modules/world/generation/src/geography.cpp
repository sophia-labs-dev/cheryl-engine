#include "geography.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>
#include <utility>

namespace ProcGen {
namespace {
    constexpr std::uint64_t centres_stage = 0x63656e7472657301ULL;
    constexpr std::uint64_t warp_stage = 0x776172706669656cULL;
    constexpr std::uint64_t shape_stage = 0x7368617065666965ULL;
    constexpr std::uint64_t coast_stage = 0x636f617374746965ULL;
    constexpr std::uint64_t continent_stage = 0x636f6e74696e656eULL;
    constexpr std::uint64_t region_stage = 0x726567696f6e7301ULL;

    void check_cancelled(std::stop_token token) {
        if (token.stop_requested()) throw std::runtime_error("World generation cancelled");
    }

    // Stateless mixing keeps every stage independent of traversal/random draws.
    std::uint64_t mix(std::uint64_t value) noexcept {
        value ^= value >> 30;
        value *= 0xbf58476d1ce4e5b9ULL;
        value ^= value >> 27;
        value *= 0x94d049bb133111ebULL;
        return value ^ (value >> 31);
    }

    std::uint64_t random_at(std::uint64_t seed, std::uint64_t stage, std::uint64_t item) noexcept {
        return mix(seed ^ mix(stage) ^ mix(item + 0x9e3779b97f4a7c15ULL));
    }

    double unit_random(std::uint64_t value) noexcept {
        return static_cast<double>(value >> 11) * (1.0 / 9007199254740992.0);
    }

    std::size_t checked_cells(std::uint32_t width, std::uint32_t height, std::size_t heights) {
        const auto cells = static_cast<std::uint64_t>(width) * height;
        if (width == 0 || height == 0 || cells > ProcGen::world_max_cells)
            throw std::invalid_argument("Geography dimensions must be nonzero and contain at most 524288 cells");
        if (cells != heights)
            throw std::invalid_argument("Geography height count does not match its dimensions");
        return static_cast<std::size_t>(cells);
    }

    void check_region_cells(std::uint32_t cells) {
        if (cells == 0 || cells > ProcGen::world_max_cells)
            throw std::invalid_argument("Geographic region size must be in [1, 524288] cells");
    }

    template <class Visit>
    void neighbours(std::uint32_t index, std::uint32_t width, std::uint32_t height, Visit&& visit) {
        const auto x = index % width;
        const auto y = index / width;
        if (x > 0) visit(index - 1);
        if (x + 1 < width) visit(index + 1);
        if (y > 0) visit(index - width);
        if (y + 1 < height) visit(index + width);
    }

    GeographicBounds bounds_at(std::uint32_t index, std::uint32_t width) noexcept {
        const auto x = index % width;
        const auto y = index / width;
        return {x, y, x, y};
    }

    void extend(GeographicBounds& bounds, std::uint32_t index, std::uint32_t width) noexcept {
        const auto x = index % width;
        const auto y = index / width;
        bounds.min_x = std::min(bounds.min_x, x);
        bounds.min_y = std::min(bounds.min_y, y);
        bounds.max_x = std::max(bounds.max_x, x);
        bounds.max_y = std::max(bounds.max_y, y);
    }

    double lattice_value(std::uint64_t seed, std::int64_t x, std::int64_t y) noexcept {
        const auto cell = mix(static_cast<std::uint64_t>(x)) ^
            mix(static_cast<std::uint64_t>(y) + 0x9e3779b97f4a7c15ULL);
        return 2.0 * unit_random(random_at(seed, shape_stage, cell)) - 1.0;
    }

    double value_noise(std::uint64_t seed, double x, double y, double pitch) noexcept {
        x /= pitch;
        y /= pitch;
        const auto ix = static_cast<std::int64_t>(std::floor(x));
        const auto iy = static_cast<std::int64_t>(std::floor(y));
        const auto fx = x - static_cast<double>(ix);
        const auto fy = y - static_cast<double>(iy);
        const auto sx = fx * fx * (3.0 - 2.0 * fx);
        const auto sy = fy * fy * (3.0 - 2.0 * fy);
        const auto a = std::lerp(lattice_value(seed, ix, iy), lattice_value(seed, ix + 1, iy), sx);
        const auto b = std::lerp(lattice_value(seed, ix, iy + 1), lattice_value(seed, ix + 1, iy + 1), sx);
        return std::lerp(a, b, sy);
    }

    struct Centre {
        double x, y, radius, aspect, lobe_x, lobe_y;
    };

    std::vector<Centre> make_centres(const LandmassConfiguration& config, std::uint64_t seed,
        const ProcGen::TectonicState& plates,
        std::stop_token cancellation) {
        const auto width = plates.domain().extents()[0];
        const auto cells = plates.heights().size();
        const auto requested = config.algorithm == LandmassAlgorithm::Archipelago
            ? config.continent_count * 4u : config.continent_count;
        const auto count = std::min<std::size_t>(requested, plates.plates().size());
        const auto scale = std::sqrt(static_cast<double>(cells) / static_cast<double>(count));
        std::vector<std::uint32_t> selected;
        for (const auto& plate : plates.plates()) selected.push_back(plate.id);
        std::sort(selected.begin(), selected.end(), [seed](auto a, auto b) {
            const auto first = random_at(seed, centres_stage, a), second = random_at(seed, centres_stage, b);
            return first != second ? first < second : a < b;
        });
        std::vector<Centre> result;
        result.reserve(count);
        for (std::size_t centre = 0; centre < count; ++centre) {
            check_cancelled(cancellation);
            const auto& plate = plates.plates()[selected[centre]];
            const auto site = plate.seed_cell;
            const auto variation = random_at(seed, centres_stage ^ 1, centre);
            const auto radius = std::max(1.0, scale * (.65 + .45 * unit_random(variation)));
            const auto aspect = .65 + .9 * unit_random(mix(variation));
            const auto lobe_x = radius * (.25 + .4 * unit_random(mix(variation ^ 1)));
            const auto lobe_y = radius * (.2 + .35 * unit_random(mix(variation ^ 2)));
            result.push_back({static_cast<double>(site % width), static_cast<double>(site / width),
                radius, aspect, (variation & 1) ? lobe_x : -lobe_x,
                (variation & 2) ? lobe_y : -lobe_y});
        }
        return result;
    }

    // Boundary compression is positive; opening is negative. Spread it into the
    // adjacent crust on the same periodic plate raster used by tectonic motion.
    std::vector<double> plate_stress(const ProcGen::TectonicState& plates, std::stop_token cancellation) {
        const auto width = static_cast<std::uint32_t>(plates.domain().extents()[0]);
        const auto height = static_cast<std::uint32_t>(plates.domain().extents()[1]);
        const auto cells = plates.cells();
        std::vector<double> stress(cells.size());
        std::vector<std::uint32_t> distance(cells.size(), UINT32_MAX), queue;
        const auto band = std::max(1u, static_cast<std::uint32_t>(
            .12 * std::sqrt(static_cast<double>(cells.size()) / static_cast<double>(plates.plates().size()))));
        const auto visit_neighbours = [width, height](std::uint32_t index, auto&& visit) {
            const auto x = index % width, y = index / width;
            visit(y * width + (x + 1 == width ? 0 : x + 1), 1, 0);
            visit(y * width + (x == 0 ? width - 1 : x - 1), -1, 0);
            visit((y + 1 == height ? 0 : y + 1) * width + x, 0, 1);
            visit((y == 0 ? height - 1 : y - 1) * width + x, 0, -1);
        };
        const auto speed = std::max(1.0, plates.configuration().speed_cm_per_year);
        for (std::uint32_t index = 0; index < cells.size(); ++index) {
            if ((index & 4095u) == 0) check_cancelled(cancellation);
            const auto& plate = plates.plates()[cells[index].plate];
            unsigned edges = 0;
            visit_neighbours(index, [&](std::uint32_t other, int dx, int dy) {
                if (cells[other].plate == plate.id) return;
                const auto& neighbour = plates.plates()[cells[other].plate];
                stress[index] += ((plate.east_cm_per_year - neighbour.east_cm_per_year) * dx +
                    (plate.north_cm_per_year - neighbour.north_cm_per_year) * dy) / speed;
                ++edges;
            });
            if (edges == 0) continue;
            stress[index] /= edges;
            distance[index] = 0;
            queue.push_back(index);
        }
        for (std::size_t next = 0; next < queue.size(); ++next) {
            if ((next & 4095u) == 0) check_cancelled(cancellation);
            const auto index = queue[next];
            if (distance[index] == band) continue;
            visit_neighbours(index, [&](std::uint32_t other, int, int) {
                if (cells[other].plate != cells[index].plate || distance[other] != UINT32_MAX) return;
                distance[other] = distance[index] + 1;
                stress[other] = stress[index];
                queue.push_back(other);
            });
        }
        for (const auto index : queue)
            stress[index] *= static_cast<double>(band + 1 - distance[index]) / (band + 1);
        return stress;
    }

    double periodic_delta(double delta, double extent) noexcept {
        return delta - std::round(delta / extent) * extent;
    }

    double continental_score(double x, double y, double detail, const std::vector<Centre>& centres,
        const LandmassConfiguration& config, std::uint64_t seed, double scale,
        std::uint32_t width, std::uint32_t height) noexcept {
        const auto warp_seed = random_at(seed, warp_stage, 0);
        const auto warp_x = value_noise(warp_seed, x, y, scale);
        const auto warp_y = value_noise(warp_seed ^ 1, x + scale, y - scale, scale);
        x += scale * .25 * warp_x;
        y += scale * .25 * warp_y;
        double strongest = 0;
        for (const auto& centre : centres) {
            const auto dx = periodic_delta(x - centre.x, width) / centre.aspect;
            const auto dy = periodic_delta(y - centre.y, height) * centre.aspect;
            const auto lx = periodic_delta(x - centre.x - centre.lobe_x, width) / centre.aspect;
            const auto ly = periodic_delta(y - centre.y - centre.lobe_y, height) * centre.aspect;
            const auto radius2 = centre.radius * centre.radius;
            const auto main = 1.0 / (1.0 + (dx * dx + dy * dy) / radius2);
            const auto lobe = .88 / (1.0 + (lx * lx + ly * ly) / (radius2 * .5));
            strongest = std::max(strongest, std::max(main, lobe));
        }
        const bool islands = config.algorithm == LandmassAlgorithm::Archipelago;
        const auto texture = value_noise(random_at(seed, shape_stage, 1), x, y,
            std::max(1.0, scale * (islands ? .22 : .55)));
        return strongest + (islands ? .3 : .14) * texture + .1 * detail;
    }

    struct RankedCell {
        double score;
        std::uint64_t tie;
        std::uint32_t index;
    };

    struct FrontierCell {
        std::uint64_t distance, tie;
        std::uint32_t index;
    };

    struct LaterCell {
        bool operator()(const FrontierCell& a, const FrontierCell& b) const noexcept {
            if (a.distance != b.distance) return a.distance > b.distance;
            if (a.tie != b.tie) return a.tie > b.tie;
            return a.index > b.index;
        }
    };
}

double Geography::ocean_fraction() const noexcept {
    const auto cells = water_cells + land_cells;
    return cells == 0 ? 0.0 : static_cast<double>(water_cells) / static_cast<double>(cells);
}

void validate_landmass_configuration(const LandmassConfiguration& config) {
    switch (config.algorithm) {
        case LandmassAlgorithm::Continents:
        case LandmassAlgorithm::Archipelago:
        case LandmassAlgorithm::Noise: break;
        default: throw std::invalid_argument("Unknown landmass algorithm");
    }
    if (!std::isfinite(config.ocean_fraction) || config.ocean_fraction < 0 || config.ocean_fraction > 1)
        throw std::invalid_argument("Ocean fraction must be a finite value in [0, 1]");
    if (config.continent_count == 0 || config.continent_count > 32)
        throw std::invalid_argument("Continent influence count must be in [1, 32]");
    check_region_cells(config.region_cells);
}

std::vector<ProcGen::Height> compose_landmasses(const LandmassConfiguration& config, std::uint64_t seed,
    const ProcGen::TectonicState& plates, std::span<const ProcGen::Height> noise,
    std::stop_token cancellation) {
    validate_landmass_configuration(config);
    if (plates.tick() != 0)
        throw std::invalid_argument("Primordial crust requires an age-zero plate layout");
    const auto width = static_cast<std::uint32_t>(plates.domain().extents()[0]);
    const auto height = static_cast<std::uint32_t>(plates.domain().extents()[1]);
    const auto count = checked_cells(width, height, noise.size());
    const auto& model = plates.configuration();
    const auto sea_level = model.sea_level;
    if (model.maximum_height <= sea_level)
        throw std::invalid_argument("Primordial crust requires height bounds above sea level");
    check_cancelled(cancellation);
    auto minimum = noise.front(), maximum = noise.front();
    for (std::size_t index = 0; index < count; ++index) {
        if ((index & 4095u) == 0) check_cancelled(cancellation);
        minimum = std::min(minimum, noise[index]);
        maximum = std::max(maximum, noise[index]);
    }
    const auto range = static_cast<double>(maximum) - static_cast<double>(minimum);
    const auto centres = make_centres(config, seed, plates, cancellation);
    const auto stress = plate_stress(plates, cancellation);
    const auto scale = centres.empty() ? 1.0
        : std::max(1.0, std::sqrt(static_cast<double>(count) / static_cast<double>(centres.size())));
    std::vector<RankedCell> ranked;
    ranked.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        if ((index & 4095u) == 0) check_cancelled(cancellation);
        const auto detail = range > 0 ? 2.0 * (static_cast<double>(noise[index]) - minimum) / range - 1.0 : 0.0;
        const auto crust = continental_score(static_cast<double>(index % width), static_cast<double>(index / width),
            detail, centres, config, seed, scale, width, height);
        const auto score = (config.algorithm == LandmassAlgorithm::Noise ? detail + .2 * crust : crust)
            + .04 * stress[index];
        ranked.push_back({score, random_at(seed, coast_stage, index), static_cast<std::uint32_t>(index)});
    }
    std::size_t comparisons = 0;
    std::sort(ranked.begin(), ranked.end(), [&](const RankedCell& a, const RankedCell& b) {
        if ((++comparisons & 16383u) == 0) check_cancelled(cancellation);
        if (a.score != b.score) return a.score < b.score;
        if (a.tie != b.tie) return a.tie < b.tie;
        return a.index < b.index;
    });
    const auto water = static_cast<std::size_t>(std::llround(config.ocean_fraction * static_cast<double>(count)));
    const auto depth_ticks = static_cast<double>(std::min<std::int64_t>(180,
        static_cast<std::int64_t>(sea_level) - model.minimum_height));
    const auto relief_ticks = static_cast<double>(std::min<std::int64_t>(240,
        static_cast<std::int64_t>(model.maximum_height) - sea_level));
    std::vector<ProcGen::Height> result(count);
    for (std::size_t rank = 0; rank < count; ++rank) {
        if ((rank & 4095u) == 0) check_cancelled(cancellation);
        ProcGen::Height offset;
        if (rank < water) {
            const auto span = ranked[water - 1].score - ranked.front().score;
            const auto depth = span > 0 ? (ranked[water - 1].score - ranked[rank].score) / span : 1.0 / 180;
            offset = -static_cast<ProcGen::Height>(std::llround(depth_ticks * std::clamp(depth, 0.0, 1.0)));
        } else {
            const auto span = ranked.back().score - ranked[water].score;
            const auto relief = span > 0 ? (ranked[rank].score - ranked[water].score) / span : 0.0;
            offset = 1 + static_cast<ProcGen::Height>(std::llround((relief_ticks - 1) * std::clamp(relief, 0.0, 1.0)));
        }
        result[ranked[rank].index] = sea_level + offset;
    }
    check_cancelled(cancellation);
    return result;
}

Geography describe_geography(std::uint64_t seed, std::uint32_t width, std::uint32_t height,
    std::span<const ProcGen::Height> heights, ProcGen::Height sea_level,
    std::uint32_t region_cells, std::stop_token cancellation) {
    const auto count = checked_cells(width, height, heights.size());
    check_region_cells(region_cells);
    check_cancelled(cancellation);
    Geography result;
    result.continent_ids.assign(count, no_geographic_id);
    result.region_ids.assign(count, no_geographic_id);
    std::vector<std::uint32_t> queue;
    for (std::size_t index = 0; index < count; ++index) {
        if ((index & 4095u) == 0) check_cancelled(cancellation);
        if (heights[index] <= sea_level) { ++result.water_cells; continue; }
        ++result.land_cells;
        if (result.continent_ids[index] != no_geographic_id) continue;
        const auto anchor = static_cast<std::uint32_t>(index);
        const auto id = static_cast<std::uint32_t>(result.continents.size());
        Continent continent{id, random_at(seed, continent_stage, anchor), 0, bounds_at(anchor, width), {}};
        queue.clear();
        queue.push_back(anchor);
        result.continent_ids[anchor] = id;
        for (std::size_t next = 0; next < queue.size(); ++next) {
            if ((next & 4095u) == 0) check_cancelled(cancellation);
            const auto cell = queue[next];
            ++continent.cells;
            extend(continent.bounds, cell, width);
            neighbours(cell, width, height, [&](std::uint32_t other) {
                if (heights[other] > sea_level && result.continent_ids[other] == no_geographic_id) {
                    result.continent_ids[other] = id;
                    queue.push_back(other);
                }
            });
        }
        result.continents.push_back(std::move(continent));
    }

    // Regions grow through a connected frontier, preferring cells close to their
    // anchor. Each assigned cell examines four edges once; leftover frontiers are
    // discarded at the cap rather than reserving cells for an unfinished region.
    std::vector<std::uint32_t> queued_for(count, no_geographic_id);
    for (std::size_t index = 0; index < count; ++index) {
        if ((index & 4095u) == 0) check_cancelled(cancellation);
        const auto continent = result.continent_ids[index];
        if (continent == no_geographic_id || result.region_ids[index] != no_geographic_id) continue;
        const auto anchor = static_cast<std::uint32_t>(index);
        const auto id = static_cast<std::uint32_t>(result.regions.size());
        GeographicRegion region{id, continent, random_at(seed, region_stage, anchor), 0, bounds_at(anchor, width)};
        std::priority_queue<FrontierCell, std::vector<FrontierCell>, LaterCell> frontier;
        const auto enqueue = [&](std::uint32_t cell) {
            if (result.continent_ids[cell] != continent || result.region_ids[cell] != no_geographic_id ||
                queued_for[cell] == id) return;
            queued_for[cell] = id;
            const auto dx = static_cast<std::int64_t>(cell % width) - static_cast<std::int64_t>(anchor % width);
            const auto dy = static_cast<std::int64_t>(cell / width) - static_cast<std::int64_t>(anchor / width);
            frontier.push({static_cast<std::uint64_t>(dx * dx + dy * dy),
                random_at(region.seed, region_stage, cell), cell});
        };
        enqueue(anchor);
        while (!frontier.empty() && region.cells < region_cells) {
            if ((region.cells & 4095u) == 0) check_cancelled(cancellation);
            const auto cell = frontier.top().index;
            frontier.pop();
            result.region_ids[cell] = id;
            ++region.cells;
            extend(region.bounds, cell, width);
            neighbours(cell, width, height, enqueue);
        }
        result.continents[continent].regions.push_back(id);
        result.regions.push_back(std::move(region));
    }
    check_cancelled(cancellation);
    return result;
}

}
