#include "biomes.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace ProcGen {
namespace {
    constexpr double pi = std::numbers::pi, rad = pi / 180;
    void check_cancelled(std::stop_token token) {
        if (token.stop_requested()) throw std::runtime_error("World climate generation cancelled");
    }
    struct Wind { double east, north, rain; };
    Wind circulation(double latitude, double phase, double tilt) {
        const auto convergence = .6 * tilt * phase;
        const auto latitude_from_convergence = latitude - convergence;
        const auto absolute = std::abs(latitude_from_convergence);
        const auto middle = .5 + .5 * std::tanh((absolute - 30) / 4);
        const auto polar = .5 + .5 * std::tanh((absolute - 60) / 4);
        const auto east = -3.2 + 7.4 * middle - 6.7 * polar;
        const auto north = (latitude_from_convergence >= 0 ? 1.0 : -1.0) * (-1.1 + 1.8 * middle - 1.4 * polar);
        const auto tropical = std::exp(-std::pow(latitude_from_convergence / 14, 2));
        const auto storms = std::exp(-std::pow((absolute - 50) / 15, 2));
        const auto subsidence = 1 - .85 * std::exp(-std::pow((absolute - 28) / 9, 2));
        return {east, north, .035 * (.12 + 1.8 * tropical + 1.1 * storms) * subsidence};
    }
    double phase_at(double day) { return std::sin(2 * pi * day / ClimatologyConfiguration::year_days); }
    double evaporation(double temperature) { return std::max(150.0, 450 + 35 * temperature); }
}

void validate_climatology_configuration(const ClimatologyConfiguration& config) {
    if (!std::isfinite(config.north_latitude) || !std::isfinite(config.south_latitude) ||
        config.north_latitude > 90 || config.south_latitude < -90 || config.north_latitude < config.south_latitude)
        throw std::invalid_argument("Climate latitude bounds must satisfy -90 <= south <= north <= 90");
    if (!std::isfinite(config.axial_tilt) || config.axial_tilt < 0 || config.axial_tilt > 60)
        throw std::invalid_argument("Axial tilt must be in [0, 60] degrees");
    if (config.day_of_year >= ClimatologyConfiguration::year_days)
        throw std::invalid_argument("Day of year must be in [0, 359]");
}

Biome classify_biome(double temperature, double amplitude, double rain, double driest) noexcept {
    const auto warmest = temperature + std::abs(amplitude);
    if (warmest < 0) return Biome::Ice;
    if (warmest < 10) return Biome::Tundra;
    const auto aridity = rain / evaporation(temperature);
    if (aridity < .2) return Biome::Desert;
    if (temperature < 5 || warmest < 16) return rain >= 350 ? Biome::BorealForest : Biome::Grassland;
    if (aridity < .55) return temperature >= 18 ? Biome::Savanna : Biome::Shrubland;
    if (temperature >= 18) {
        if (rain >= 2000 && driest >= 60) return Biome::TropicalRainforest;
        return rain >= 1100 ? Biome::TropicalSeasonalForest : Biome::Savanna;
    }
    if (rain >= 1600) return Biome::TemperateRainforest;
    return rain >= 650 ? Biome::TemperateForest : Biome::Grassland;
}

BiomeMap generate_biomes(const ClimatologyConfiguration& config, std::uint32_t width, std::uint32_t height,
    std::span<const ProcGen::Height> heights, ProcGen::Height sea_level, std::stop_token cancellation) {
    validate_climatology_configuration(config);
    const auto count = static_cast<std::uint64_t>(width) * height;
    if (!width || !height || count != heights.size() || count > ProcGen::world_max_cells)
        throw std::invalid_argument("Biome dimensions must match a supported world height field");
    check_cancelled(cancellation);
    BiomeMap result;
    result.cells.resize(heights.size());
    std::vector<std::uint32_t> coast_distance(heights.size(), UINT32_MAX), frontier;
    frontier.reserve(heights.size());
    for (std::uint32_t i = 0; i < count; ++i) {
        if ((i & 4095u) == 0) check_cancelled(cancellation);
        if (heights[i] <= sea_level) { coast_distance[i] = 0; frontier.push_back(i); }
    }
    for (std::size_t next = 0; next < frontier.size(); ++next) {
        if ((next & 4095u) == 0) check_cancelled(cancellation);
        const auto i = frontier[next], x = i % width, y = i / width;
        const auto visit = [&](std::uint32_t other) {
            if (coast_distance[other] != UINT32_MAX) return;
            coast_distance[other] = coast_distance[i] + 1;
            frontier.push_back(other);
        };
        if (x > 0) visit(i - 1);
        if (x + 1 < width) visit(i + 1);
        if (y > 0) visit(i - width);
        if (y + 1 < height) visit(i + width);
    }
    const auto interior_scale = std::max(2.0, .1 * std::max(width, height));
    const auto tilt_factor = std::sin(config.axial_tilt * rad) / std::sin(23.5 * rad);
    for (std::uint32_t y = 0; y < height; ++y) {
        check_cancelled(cancellation);
        const auto latitude = std::lerp(config.north_latitude, config.south_latitude,
            height == 1 ? .5 : static_cast<double>(y) / (height - 1));
        const auto latitude_sine = std::sin(latitude * rad);
        for (std::uint32_t x = 0; x < width; ++x) {
            const auto i = static_cast<std::size_t>(y) * width + x;
            auto& cell = result.cells[i];
            const auto elevation = 10.0 * static_cast<double>(std::max<std::int64_t>(0, static_cast<std::int64_t>(heights[i]) - sea_level));
            const auto inland = heights[i] <= sea_level ? 0.0 : std::min(1.0, coast_distance[i] / interior_scale);
            cell.latitude = static_cast<float>(latitude);
            cell.annual_temperature_c = static_cast<float>(30 - 42 * latitude_sine * latitude_sine - .0065 * elevation);
            cell.temperature_amplitude_c = static_cast<float>(24 * latitude_sine * tilt_factor * (.25 + .75 * inland));
        }
    }

    std::vector<Wind> winds(height);
    std::vector<double> capacity(heights.size()), monthly_rain(heights.size()), shadow(heights.size());
    for (std::size_t month = 0; month < 12; ++month) {
        check_cancelled(cancellation);
        const auto phase = phase_at((static_cast<double>(month) + .5) * ClimatologyConfiguration::year_days / 12);
        for (std::uint32_t y = 0; y < height; ++y)
            winds[y] = circulation(result.cells[static_cast<std::size_t>(y) * width].latitude, phase, config.axial_tilt);
        std::fill(monthly_rain.begin(), monthly_rain.end(), 0);
        std::fill(shadow.begin(), shadow.end(), 0);
        for (std::size_t i = 0; i < heights.size(); ++i)
            capacity[i] = std::clamp(std::exp((result.cells[i].annual_temperature_c + result.cells[i].temperature_amplitude_c * phase) / 35), .08, 2.5);

        // Independent upwind sweeps provide zonal and meridional moisture fetch.
        // Rain-out removes transported moisture before it reaches the lee slope.
        for (unsigned direction = 0; direction < 3; ++direction) {
            const bool horizontal = direction == 0;
            const auto lines = horizontal ? height : width, length = horizontal ? width : height;
            const auto step = std::clamp(128.0 / length, .125, 16.0);
            for (std::uint32_t line = 0; line < lines; ++line) {
                if ((line & 31u) == 0) check_cancelled(cancellation);
                const bool forward = horizontal ? winds[line].east >= 0 : direction == 2;
                const auto index_at = [&](std::uint32_t along) {
                    const auto coordinate = forward ? along : length - 1 - along;
                    return horizontal ? static_cast<std::size_t>(line) * width + coordinate
                                      : static_cast<std::size_t>(coordinate) * width + line;
                };
                auto humidity = .65 * capacity[index_at(0)];
                auto previous_height = 10.0 * static_cast<double>(std::max<std::int64_t>(0, static_cast<std::int64_t>(heights[index_at(0)]) - sea_level));
                const unsigned passes = horizontal ? 2 : 1;
                for (unsigned pass = 0; pass < passes; ++pass) {
                    for (std::uint32_t along = 0; along < length; ++along) {
                        const auto i = index_at(along), y = i / width;
                        const auto& wind = winds[y];
                        const auto total_wind = std::abs(wind.east) + std::abs(wind.north);
                        const auto weight = horizontal ? std::abs(wind.east) / total_wind
                            : std::max(0.0, (direction == 1 ? 1 : -1) * wind.north) / total_wind;
                        const auto elevation = 10.0 * static_cast<double>(std::max<std::int64_t>(0, static_cast<std::int64_t>(heights[i]) - sea_level));
                        const auto cooling_rain = std::max(0.0, humidity - capacity[i]);
                        humidity = std::min(humidity, capacity[i]);
                        if (heights[i] <= sea_level)
                            humidity += (capacity[i] - humidity) * (1 - std::exp(-.3 * step));
                        const auto uplift = std::max(0.0, elevation - previous_height);
                        const auto fraction = std::min(.95, 1 - std::exp(-wind.rain * step - uplift / 1800));
                        const auto rain = humidity * fraction;
                        humidity -= rain;
                        if (heights[i] > sea_level)
                            humidity += .002 * step * (capacity[i] - humidity);
                        if (pass + 1 == passes) {
                            monthly_rain[i] += weight * std::min(1500.0, (rain + cooling_rain) * 3000 / step);
                            shadow[i] += weight * std::clamp(1 - humidity / capacity[i], 0.0, 1.0);
                        }
                        previous_height = elevation;
                    }
                }
            }
        }
        for (std::size_t i = 0; i < heights.size(); ++i) {
            auto& cell = result.cells[i];
            cell.monthly_rainfall_mm[month] = static_cast<float>(monthly_rain[i]);
            cell.annual_rainfall_mm += static_cast<float>(monthly_rain[i]);
            cell.rain_shadow += static_cast<float>(shadow[i] / 12);
        }
    }
    for (std::size_t i = 0; i < heights.size(); ++i) {
        if ((i & 4095u) == 0) check_cancelled(cancellation);
        auto& cell = result.cells[i];
        cell.driest_month_mm = *std::ranges::min_element(cell.monthly_rainfall_mm);
        cell.biome = heights[i] <= sea_level ? Biome::Ocean : classify_biome(cell.annual_temperature_c,
            cell.temperature_amplitude_c, cell.annual_rainfall_mm, cell.driest_month_mm);
        ++result.counts[static_cast<std::size_t>(cell.biome)];
    }
    sample_season(result, config, config.day_of_year, cancellation);
    return result;
}

void sample_season(BiomeMap& biomes, const ClimatologyConfiguration& config, std::uint64_t day, std::stop_token cancellation) {
    validate_climatology_configuration(config);
    const auto year_day = static_cast<double>(day % ClimatologyConfiguration::year_days);
    const auto phase = phase_at(year_day);
    const auto month = year_day / (ClimatologyConfiguration::year_days / 12.0) - .5;
    const auto first = static_cast<int>(std::floor(month));
    const auto fraction = month - std::floor(month);
    double last_latitude = std::numeric_limits<double>::quiet_NaN();
    Wind wind{};
    for (std::size_t i = 0; i < biomes.cells.size(); ++i) {
        if ((i & 4095u) == 0) check_cancelled(cancellation);
        auto& cell = biomes.cells[i];
        cell.temperature_c = static_cast<float>(cell.annual_temperature_c + cell.temperature_amplitude_c * phase);
        cell.rainfall_mm = std::lerp(cell.monthly_rainfall_mm[static_cast<std::size_t>((first + 12) % 12)],
            cell.monthly_rainfall_mm[static_cast<std::size_t>((first + 13) % 12)], static_cast<float>(fraction));
        cell.wetness = static_cast<float>(std::clamp(cell.rainfall_mm / (evaporation(cell.temperature_c) / 12 * 1.5), 0.0, 1.0));
        cell.snow = cell.biome == Biome::Ice ? 1.f
            : static_cast<float>(std::clamp(-cell.temperature_c / 8.0, 0.0, 1.0) * std::clamp(cell.annual_rainfall_mm / 200.0, .1, 1.0));
        cell.dormancy = static_cast<float>(std::max(std::clamp((5 - cell.temperature_c) / 15.0, 0.0, 1.0),
            (cell.biome == Biome::Savanna || cell.biome == Biome::TropicalSeasonalForest) ? .7 * (1 - cell.wetness) : 0.0));
        if (cell.latitude != last_latitude) {
            last_latitude = cell.latitude;
            wind = circulation(cell.latitude, phase, config.axial_tilt);
        }
        cell.east_wind_m_s = static_cast<float>(wind.east);
        cell.north_wind_m_s = static_cast<float>(wind.north);
    }
}

}
