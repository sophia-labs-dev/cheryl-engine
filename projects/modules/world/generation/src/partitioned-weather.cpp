#include <cheryl/generation/partitioned-weather.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <limits>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace ProcGen {
    namespace {
        constexpr std::uint32_t outside = UINT32_MAX;
        constexpr double radians = std::numbers::pi / 180;
        struct Leaf {
            std::uint32_t state, parent, x, y, span;
        };
        struct Face {
            std::uint32_t a, b;
            double length;
            unsigned axis;
            int sign;
        };
        struct Fields {
            std::vector<MoistureCell> water;
            std::vector<FlowCell> flow;
            std::vector<SoilCell> soil;
        };
        struct Mesh {
            std::shared_ptr<const std::vector<ClimateCell>> coarse;
            std::vector<ClimateCell> fine;
            std::vector<WeatherPatchId> patches;
            std::vector<std::uint32_t> first;
            std::vector<Leaf> leaves;
            std::vector<Face> faces;
            std::uint32_t ratio = 1, fine_width = 0, fine_height = 0;
            Index bytes = 0;
            const ClimateCell& climate(std::uint32_t state) const {
                return state < coarse->size() ? (*coarse)[state] : fine[state - coarse->size()];
            }
            std::uint32_t at(std::uint32_t x, std::uint32_t y, std::uint32_t width) const {
                const auto parent = x / ratio + y / ratio * width;
                return first[parent] == outside ? parent : first[parent] + x % ratio + y % ratio * ratio;
            }
        };
        void require(bool condition, const char* message) {
            if (!condition) throw std::invalid_argument(message);
        }
        void admitted(bool condition, const char* message) {
            if (!condition) throw std::runtime_error(message);
        }
        void cancelled(std::stop_token stop) {
            admitted(!stop.stop_requested(), "Partitioned weather cancelled");
        }
        bool range(double value, double low, double high) {
            return std::isfinite(value) && value >= low && value <= high;
        }
        std::uint32_t refinement(const PartitionedWeatherConfig& c) {
            return static_cast<std::uint32_t>(std::ceil(c.cell_metres / c.detail_metres));
        }
        void validate(const PartitionedWeatherConfig& c, std::size_t count) {
            require(c.width && c.height && c.width <= regional_max_axis && c.height <= regional_max_axis &&
                static_cast<Index>(c.width) * c.height <= world_max_cells &&
                static_cast<Index>(c.width) * c.height == count, "Invalid partitioned weather dimensions");
            require(range(c.cell_metres, 1, 25000) && range(c.detail_metres, 1, 5000) &&
                range(c.height_metres, .001, 1000) && c.cell_metres / c.detail_metres <= 8,
                "Invalid partitioned weather physical scale");
            require(range(c.north_latitude, -90, 90) && range(c.south_latitude, -90, c.north_latitude),
                "Invalid world weather latitude band");
            require(c.patch_coarse_cells && c.patch_coarse_cells <= 32 && c.halo_cells >= 1 && c.halo_cells <= 8 &&
                c.workers >= 1 && c.workers <= 4, "Invalid weather patch or worker count");
            const auto r = refinement(c);
            const auto pitch = c.cell_metres / r;
            require((c.patch_coarse_cells * r + 2 * c.halo_cells) * pitch <= regional_max_extent_metres &&
                pitch <= 10000, "Weather working patch exceeds regional projection limits");
            require(c.revision.terrain && c.revision.surface, "Weather revisions must be nonzero");
            require(sample_sun(c.calendar, c.initial_tick, 0, 0).has_value(), "Invalid weather solar calendar");
            const auto& m = c.model;
            require(m.version == 1 && m.numerics_version == 1 && moisture_capacity(280, m.moisture).has_value() &&
                (m.boundary == MoistureBoundary::closed || m.boundary == MoistureBoundary::periodic) &&
                range(m.maximum_wind_m_s, .1, 50) && range(m.wave_m_s, 0, 50) &&
                (m.wave_m_s == 0 || m.wave_m_s >= .1) && range(m.rotation_per_second, -.01, .01) &&
                range(m.drag_per_second, 0, 1) && range(m.roughness_drag_per_metre_second, 0, 1) &&
                range(m.terrain_acceleration_m_s2, 0, .01) && range(m.pressure_relaxation_per_second, 0, 1) &&
                range(m.thermal_potential_per_kelvin, 0, 10) && range(m.air_relaxation_per_second, 0, 1) &&
                range(m.uniform_response_seconds, 1, 1e8) && std::isfinite(m.background_east_m_s) &&
                std::isfinite(m.background_north_m_s) &&
                std::hypot(m.background_east_m_s, m.background_north_m_s) <= m.maximum_wind_m_s,
                "Invalid partitioned weather model");
            require(m.forcing.count <= 4 && range(m.forcing.origin_east_metres, -1e7, 1e7) &&
                range(m.forcing.origin_north_metres, -1e7, 1e7), "Invalid weather forcing");
            for (Index k = 0; k < m.forcing.count; ++k) {
                const auto& s = m.forcing.scales[k];
                require(s.wavelength_cells >= 4 && s.wavelength_cells <= 128 && s.period_ticks >= 4 &&
                    s.period_ticks <= 1000000 && range(s.potential_m2_s2, 0, 100), "Invalid weather forcing scale");
                require(m.boundary!=MoistureBoundary::periodic || s.potential_m2_s2==0 ||
                    (c.width*r%s.wavelength_cells==0 && c.height*r%s.wavelength_cells==0),
                    "Periodic weather forcing must repeat across both world axes");
            }
            const auto& a = c.climate;
            require(range(a.solar_w_m2, 0, 2000) && range(a.transmission, 0, 1) &&
                range(a.cooling_floor_kelvin, 250, 350) && range(a.cooling_w_m2_kelvin, 10, 100) &&
                range(a.lapse_kelvin_per_metre, 0, .01) && range(a.reference_metres, -12000, 12000),
                "Invalid weather climate model");
        }
        void validate_cell(const WeatherInitialCell& a, const PartitionedWeatherConfig& c) {
            const auto& s = a.surface;
            const auto& q = a.water;
            const auto& f = a.flow;
            const auto& soil = a.soil;
            require(range(a.height * c.height_metres, -12000, 12000) &&
                range(s.finite_water_fraction, 0, 1) && range(s.replenished_water_fraction, 0, 1) &&
                s.finite_water_fraction + s.replenished_water_fraction <= 1 && range(s.albedo, 0, 1) &&
                range(s.roughness_metres, 0, 100) && range(s.land_response_seconds, 1, 1e8) &&
                range(s.water_response_seconds, 1, 1e8) && range(q.vapour_mm, 0, 1e12) &&
                range(q.cloud_mm, 0, 1e12) && range(q.finite_surface_mm, 0, 1e12) &&
                (q.finite_surface_mm == 0 || s.finite_water_fraction > 0) && range(q.reference_kelvin, 180, 600) &&
                range(f.surface_kelvin, 1, 1000) && range(f.potential, -10000, 10000) &&
                std::isfinite(f.east_m_s) && std::isfinite(f.north_m_s) &&
                std::hypot(f.east_m_s, f.north_m_s) <= c.model.maximum_wind_m_s &&
                range(soil.capacity_mm, 0, 1000) && range(soil.water_mm, 0, soil.capacity_mm) &&
                range(soil.infiltration_fraction, 0, 1) && range(soil.evaporation_mm_per_second, 0, .1),
                "Invalid initial partitioned weather cell");
        }
        double latitude(const PartitionedWeatherConfig& c, double row) {
            return std::lerp(c.north_latitude, c.south_latitude,
                c.height == 1 ? .5 : std::clamp(row / (c.height - 1), 0., 1.));
        }
        double longitude(const PartitionedWeatherConfig& c, double column) {
            return std::remainder((column - (c.width - 1) * .5) * c.cell_metres / 6371000 / radians, 360.);
        }
        void illuminate(ClimateCell& a, const PartitionedWeatherConfig& c, Index tick) {
            const auto sun = sample_sun(c.calendar, tick, a.latitude_degrees, a.longitude_degrees);
            admitted(sun.has_value(), "Weather solar sample refused");
            a.sun = *sun;
            const auto& m = c.climate;
            const auto norm = std::sqrt(1 + a.east_slope * a.east_slope + a.north_slope * a.north_slope);
            a.surface_cosine = sun->up <= 0 ? 0 : std::clamp((sun->up - a.east_slope * sun->east -
                a.north_slope * sun->north) / norm, 0., 1.);
            const auto gain = m.solar_w_m2 * m.transmission * (1 - a.surface.albedo);
            const auto correction = m.lapse_kelvin_per_metre * (a.z_metres - m.reference_metres);
            a.absorbed_w_m2 = gain * a.surface_cosine;
            a.seasonal_reference_kelvin = m.cooling_floor_kelvin + gain * sun->daily_mean_cosine / m.cooling_w_m2_kelvin;
            a.air_reference_kelvin = a.seasonal_reference_kelvin - correction;
            a.instant_target_kelvin = m.cooling_floor_kelvin + a.absorbed_w_m2 / m.cooling_w_m2_kelvin - correction;
            const auto water = a.surface.finite_water_fraction + a.surface.replenished_water_fraction;
            a.response_seconds = (1 - water) * a.surface.land_response_seconds + water * a.surface.water_response_seconds;
        }
        std::shared_ptr<const std::vector<ClimateCell>> coarse_climate(
            const PartitionedWeatherConfig& c, std::span<const WeatherInitialCell> input, std::stop_token stop) {
            auto result = std::make_shared<std::vector<ClimateCell>>(input.size());
            for (std::uint32_t i = 0; i < input.size(); ++i) {
                if ((i & 1023u) == 0) cancelled(stop);
                validate_cell(input[i], c);
                const auto x = i % c.width, y = i / c.width;
                const auto periodic=c.model.boundary==MoistureBoundary::periodic;
                const auto left = x ? i - 1 : periodic ? i+c.width-1 : i;
                const auto right = x + 1 < c.width ? i + 1 : periodic ? i-c.width+1 : i;
                const auto top = y ? i - c.width : periodic ? i+(c.height-1)*c.width : i;
                const auto bottom = y + 1 < c.height ? i + c.width : periodic ? i-(c.height-1)*c.width : i;
                auto& a = (*result)[i];
                a.height_tick = input[i].height; a.surface = input[i].surface;
                a.z_metres = c.height_metres * input[i].height;
                a.east_slope = c.width == 1 ? 0 : c.height_metres * (double(input[right].height) - input[left].height) /
                    (c.cell_metres * (!periodic && (x == 0 || x + 1 == c.width) ? 1 : 2));
                a.north_slope = c.height == 1 ? 0 : -c.height_metres * (double(input[bottom].height) - input[top].height) /
                    (c.cell_metres * (!periodic && (y == 0 || y + 1 == c.height) ? 1 : 2));
                require(range(a.east_slope, -10, 10) && range(a.north_slope, -10, 10), "Weather terrain slope unsupported");
                a.latitude_degrees = latitude(c, y); a.longitude_degrees = longitude(c, x);
                illuminate(a, c, c.initial_tick);
            }
            return result;
        }
        Index payload(Index coarse, Index fine, Index leaves) {
            // Admission includes old/new reservoirs, stencil scratch, geometry,
            // worst-case face storage and temporary halo climate derivation.
            return 1024 * 1024 + (coarse + fine) * (sizeof(ClimateCell) + 448) +
                leaves * (sizeof(Leaf) + 4 * sizeof(Face));
        }
        std::shared_ptr<const Mesh> make_mesh(const PartitionedWeatherConfig& c,
            std::shared_ptr<const std::vector<ClimateCell>> coarse, std::vector<WeatherPatchId> ids, std::stop_token stop,
            const Mesh* retained=nullptr) {
            std::ranges::sort(ids); ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
            admitted(ids.size() <= std::min<Index>(c.budgets.active_patches, 64), "Weather active-patch budget exceeded");
            const auto r = refinement(c), size = c.patch_coarse_cells;
            Index covered = 0;
            for (auto id : ids) {
                require(id.x < (c.width + size - 1) / size && id.y < (c.height + size - 1) / size,
                    "Weather patch is outside the world");
                covered += std::min(size, c.width - id.x * size) * std::min(size, c.height - id.y * size);
            }
            if (r == 1) { ids.clear(); covered = 0; }
            const Index count = coarse->size(), fine = covered * r * r, leaves = count - covered + fine;
            admitted(leaves <= std::min<Index>(c.budgets.cells, 600000), "Weather leaf-cell budget exceeded");
            const auto bytes = retained ? payload(count,std::max<Index>(fine,retained->fine.size()),
                std::max<Index>(leaves,retained->leaves.size())) + retained->fine.size()*sizeof(ClimateCell) +
                retained->leaves.size()*sizeof(Leaf) + retained->faces.size()*sizeof(Face) : payload(count,fine,leaves);
            admitted(bytes <= std::min<Index>(c.budgets.storage_bytes, 512 * 1024 * 1024), "Weather aggregate storage budget exceeded");
            cancelled(stop);
            auto m = std::make_shared<Mesh>();
            m->coarse = std::move(coarse); m->patches = std::move(ids); m->ratio = r;
            m->fine_width = c.width * r; m->fine_height = c.height * r; m->bytes = bytes;
            m->first.assign(count, outside); m->fine.reserve(fine); m->leaves.reserve(leaves);
            m->faces.reserve(2 * leaves + 2 * (m->fine_width + m->fine_height));
            for (auto id : m->patches) {
                cancelled(stop);
                const auto x0 = id.x * size * r, y0 = id.y * size * r;
                const auto cw = std::min(size, c.width - id.x * size) * r;
                const auto ch = std::min(size, c.height - id.y * size) * r;
                const auto halo = c.halo_cells, w = cw + 2 * halo, h = ch + 2 * halo;
                const auto domain = Domain::checked(std::array<Index, 2>{w, h});
                admitted(domain.has_value(), "Invalid weather halo domain");
                std::vector<Height> heights(w * h);
                std::vector<ClimateSurface> surfaces(w * h);
                for (std::uint32_t y = 0; y < h; ++y) for (std::uint32_t x = 0; x < w; ++x) {
                    const auto coordinate=[&](std::int64_t value,std::uint32_t extent) {
                        return c.model.boundary==MoistureBoundary::periodic ? (value%extent+extent)%extent :
                            std::clamp<std::int64_t>(value,0,extent-1);
                    };
                    const auto gx = coordinate(std::int64_t(x0) + x - halo,m->fine_width);
                    const auto gy = coordinate(std::int64_t(y0) + y - halo,m->fine_height);
                    const auto parent = gx / r + gy / r * c.width;
                    heights[x + y * w] = (*m->coarse)[parent].height_tick;
                    surfaces[x + y * w] = (*m->coarse)[parent].surface;
                }
                ClimateContext context{.expected_revision = c.revision,
                    .frame = {c.cell_metres / r, c.cell_metres / r, c.height_metres, 0, 0, 0, RowNorth::decreasing},
                    .calendar = c.calendar, .model = c.climate, .latitude_band = std::array{0., 0.}};
                const auto baseline = derive_climate({*domain, heights, surfaces, c.revision}, context, c.initial_tick, climate_hard_limits);
                admitted(baseline.has_value(), "Weather halo climate derivation refused");
                for (std::uint32_t py = 0; py < ch / r; ++py) for (std::uint32_t px = 0; px < cw / r; ++px) {
                    const auto parent = x0 / r + px + (y0 / r + py) * c.width;
                    m->first[parent] = static_cast<std::uint32_t>(count + m->fine.size());
                    for (std::uint32_t dy = 0; dy < r; ++dy) for (std::uint32_t dx = 0; dx < r; ++dx) {
                        auto a = baseline->cells()[px * r + dx + halo + (py * r + dy + halo) * w];
                        a.latitude_degrees = latitude(c, (y0 + py * r + dy + .5) / r - .5);
                        a.longitude_degrees = longitude(c, (x0 + px * r + dx + .5) / r - .5);
                        illuminate(a, c, c.initial_tick); m->fine.push_back(a);
                    }
                }
            }
            for (std::uint32_t p = 0; p < count; ++p) {
                if ((p & 1023u) == 0) cancelled(stop);
                const auto x = p % c.width * r, y = p / c.width * r;
                if (m->first[p] == outside) m->leaves.push_back({p, p, x, y, r});
                else for (std::uint32_t dy = 0; dy < r; ++dy) for (std::uint32_t dx = 0; dx < r; ++dx)
                    m->leaves.push_back({m->first[p] + dx + dy * r, p, x + dx, y + dy, 1});
            }
            const auto fine_pitch = c.cell_metres / r;
            const auto face = [&](const Leaf& a, unsigned axis) {
                const auto edge = axis == 0 ? a.x + a.span : a.y + a.span;
                const auto extent = axis == 0 ? m->fine_width : m->fine_height;
                if (edge == extent && c.model.boundary == MoistureBoundary::closed) {
                    m->faces.push_back({a.state, outside, a.span * fine_pitch, axis, 1}); return;
                }
                for (std::uint32_t offset = 0; offset < a.span;) {
                    const auto x = axis == 0 ? edge % m->fine_width : a.x + offset;
                    const auto y = axis == 1 ? edge % m->fine_height : a.y + offset;
                    const auto b = m->at(x, y, c.width);
                    const auto span = b < count ? r : 1u;
                    const auto length = std::min(a.span - offset, span);
                    if (a.state != b) m->faces.push_back({a.state, b, length * fine_pitch, axis, 1});
                    offset += length;
                }
            };
            for (const auto& a : m->leaves) {
                face(a, 0); face(a, 1);
                if (c.model.boundary == MoistureBoundary::closed) {
                    if (a.x == 0) m->faces.push_back({a.state, outside, a.span * fine_pitch, 0, -1});
                    if (a.y == 0) m->faces.push_back({a.state, outside, a.span * fine_pitch, 1, -1});
                }
            }
            return m;
        }
        template<class F> void each_leaf(const Mesh& m, unsigned workers, std::stop_token stop, F&& f) {
            const auto count = m.leaves.size();
            if (workers == 1 || count < 4096) {
                for (std::size_t i = 0; i < count; ++i) { if ((i & 1023u) == 0) cancelled(stop); f(m.leaves[i]); }
                return;
            }
            std::atomic<std::size_t> next{0};
            std::exception_ptr error;
            std::mutex mutex;
            std::vector<std::jthread> threads;
            for (unsigned worker = 0; worker < workers; ++worker) threads.emplace_back([&] {
                try {
                    for (;;) {
                        const auto start = next.fetch_add(512);
                        if (start >= count) break;
                        cancelled(stop);
                        for (auto i = start; i < std::min(start + 512, count); ++i) f(m.leaves[i]);
                    }
                } catch (...) { std::lock_guard lock(mutex); if (!error) error = std::current_exception(); }
            });
            threads.clear();
            if (error) std::rethrow_exception(error);
        }
        void restrict_fields(const Mesh& m, Fields& fields) {
            const auto r = m.ratio, children = r * r;
            for (std::uint32_t p = 0; p < m.first.size(); ++p) if (m.first[p] != outside) {
                MoistureCell q{0, 0, 0, 0}; FlowCell f{0, 0, 0, 0}; SoilCell s{0, 0, 0, 0};
                for (std::uint32_t k = 0; k < children; ++k) {
                    const auto i = m.first[p] + k;
                    const auto& a = fields.water[i]; const auto& b = fields.flow[i]; const auto& d = fields.soil[i];
                    q.vapour_mm += a.vapour_mm; q.cloud_mm += a.cloud_mm; q.finite_surface_mm += a.finite_surface_mm; q.reference_kelvin += a.reference_kelvin;
                    f.surface_kelvin += b.surface_kelvin; f.potential += b.potential; f.east_m_s += b.east_m_s; f.north_m_s += b.north_m_s;
                    s.water_mm += d.water_mm; s.capacity_mm += d.capacity_mm; s.infiltration_fraction += d.infiltration_fraction;
                    s.evaporation_mm_per_second += d.evaporation_mm_per_second;
                }
                q.vapour_mm /= children; q.cloud_mm /= children; q.finite_surface_mm /= children; q.reference_kelvin /= children;
                f.surface_kelvin /= children; f.potential /= children; f.east_m_s /= children; f.north_m_s /= children;
                s.water_mm /= children; s.capacity_mm /= children; s.infiltration_fraction /= children; s.evaporation_mm_per_second /= children;
                fields.water[p] = q; fields.flow[p] = f; fields.soil[p] = s;
            }
        }
        double volume(const Mesh& m, const Fields& fields, double coarse_pitch) {
            double sum = 0;
            const auto pitch = coarse_pitch / m.ratio;
            for (const auto& leaf : m.leaves) {
                const auto& q = fields.water[leaf.state];
                sum += (q.vapour_mm + q.cloud_mm + q.finite_surface_mm + fields.soil[leaf.state].water_mm) *
                    std::pow(leaf.span * pitch, 2) / 1000;
            }
            return sum;
        }
        double forcing_potential(const PartitionedWeatherConfig& c, double east, double south, Index tick) {
            const auto& f = c.model.forcing;
            const double north = -south, pitch = c.cell_metres / refinement(c);
            double result = 0;
            for (Index k = 0; k < f.count; ++k) {
                const auto& s = f.scales[k];
                auto rng = IntegerStream::for_stage({derive_stream_state(f.semantic), 0x6375726c77696e64, k});
                const double phase_x = (rng.next() >> 11) * (2 * std::numbers::pi / 9007199254740992.);
                const double phase_y = (rng.next() >> 11) * (2 * std::numbers::pi / 9007199254740992.);
                const double time = 2 * std::numbers::pi * (tick % s.period_ticks) / s.period_ticks;
                result += s.potential_m2_s2 *
                    std::sin(2 * std::numbers::pi * (east + f.origin_east_metres) / (s.wavelength_cells * pitch) + phase_x + time) *
                    std::sin(2 * std::numbers::pi * (north + f.origin_north_metres) / (s.wavelength_cells * pitch) + phase_y - time);
            }
            if (c.model.boundary == MoistureBoundary::closed) {
                const auto x = std::sin(std::numbers::pi * east / (c.width * c.cell_metres));
                const auto y = std::sin(std::numbers::pi * south / (c.height * c.cell_metres));
                result *= x * x * y * y;
            }
            return result;
        }
        PartitionedWeatherUsage usage(const Mesh& m) {
            return {m.leaves.size(), m.fine.size(), m.faces.size(), m.bytes, 0, 0, m.patches.size()};
        }
    }
    struct PartitionedWeatherState::Data {
        PartitionedWeatherConfig config;
        std::shared_ptr<const Mesh> mesh;
        Fields fields;
        Index tick;
        PartitionedWeatherUsage usage;
        std::optional<PartitionedWeatherReport> report;
    };
    PartitionedWeatherState::PartitionedWeatherState(std::shared_ptr<const Data> data) : data_(std::move(data)) {}
    PartitionedWeatherState::PartitionedWeatherState(const PartitionedWeatherState& other) : data_(std::make_shared<Data>(*other.data_)) {}
    PartitionedWeatherState& PartitionedWeatherState::operator=(const PartitionedWeatherState& other) {
        if (this != &other) data_ = std::make_shared<Data>(*other.data_);
        return *this;
    }
    PartitionedWeatherState PartitionedWeatherState::start(PartitionedWeatherConfig c,
        std::span<const WeatherInitialCell> input, std::stop_token stop) {
        cancelled(stop); validate(c, input.size());
        admitted(payload(input.size(), 0, input.size()) <= std::min<Index>(c.budgets.storage_bytes, 512 * 1024 * 1024) &&
            input.size() <= std::min<Index>(c.budgets.cells, 600000), "Weather initial allocation exceeds aggregate budget");
        auto data = std::make_shared<Data>(); data->config = c; data->tick = c.initial_tick;
        data->mesh = make_mesh(c, coarse_climate(c, input, stop), {}, stop);
        data->fields.water.reserve(input.size()); data->fields.flow.reserve(input.size()); data->fields.soil.reserve(input.size());
        for (const auto& a : input) { data->fields.water.push_back(a.water); data->fields.flow.push_back(a.flow); data->fields.soil.push_back(a.soil); }
        data->usage = ::ProcGen::usage(*data->mesh);
        cancelled(stop); return PartitionedWeatherState(std::move(data));
    }
    PartitionedWeatherState PartitionedWeatherState::activate(std::span<const WeatherPatchId> ids, std::stop_token stop) const {
        cancelled(stop);
        admitted(ids.size()<=64,"Weather patch-request storage budget exceeded");
        std::vector<WeatherPatchId> sorted(ids.begin(), ids.end());
        std::ranges::sort(sorted); sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
        if (sorted == data_->mesh->patches) return PartitionedWeatherState(data_);
        auto mesh = make_mesh(data_->config, data_->mesh->coarse, std::move(sorted), stop,data_->mesh.get());
        auto next = std::make_shared<Data>(*data_); next->mesh = std::move(mesh);
        const auto n = next->mesh->coarse->size(), count = n + next->mesh->fine.size();
        next->fields.water.resize(count); next->fields.flow.resize(count); next->fields.soil.resize(count);
        for (std::uint32_t p = 0; p < n; ++p) if (next->mesh->first[p] != outside) {
            if ((p & 1023u) == 0) cancelled(stop);
            for (std::uint32_t k = 0; k < next->mesh->ratio * next->mesh->ratio; ++k) {
                const auto to = next->mesh->first[p] + k;
                const auto from = data_->mesh->first[p] == outside ? p : data_->mesh->first[p] + k;
                next->fields.water[to] = data_->fields.water[from]; next->fields.flow[to] = data_->fields.flow[from];
                next->fields.soil[to] = data_->fields.soil[from];
            }
        }
        restrict_fields(*next->mesh, next->fields); next->usage = ::ProcGen::usage(*next->mesh); next->report.reset();
        admitted(std::abs(volume(*next->mesh, next->fields, next->config.cell_metres) - water_volume_m3()) <=
            1e-10 * std::max(1., water_volume_m3()), "Weather refinement lost water");
        cancelled(stop); return PartitionedWeatherState(std::move(next));
    }
    PartitionedWeatherState PartitionedWeatherState::advance(Index ticks, std::stop_token stop) const {
        cancelled(stop);
        const auto& c = data_->config; const auto& m = *data_->mesh; const auto& model = c.model;
        require(ticks && ticks <= std::min<Index>(c.budgets.ticks, 10), "Weather advance exceeds tick budget");
        require(data_->tick <= std::numeric_limits<Index>::max() - ticks, "Weather clock overflow");
        double rate = std::max(model.pressure_relaxation_per_second, model.air_relaxation_per_second), acceleration = 0;
        for (const auto& leaf : m.leaves) {
            const auto& a = m.climate(leaf.state);
            rate = std::max({rate, std::abs(2 * model.rotation_per_second * std::sin(a.latitude_degrees * radians)),
                model.drag_per_second + model.roughness_drag_per_metre_second * a.surface.roughness_metres,
                model.thermal_enabled ? 1 / (model.use_surface_response ? a.response_seconds : model.uniform_response_seconds) : 0});
            acceleration = std::max(acceleration, model.terrain_acceleration_m_s2 * std::hypot(a.east_slope, a.north_slope));
        }
        const auto pitch = c.cell_metres / m.ratio;
        for (Index k = 0; k < model.forcing.count; ++k) acceleration += 2 * std::sqrt(2.) * model.forcing.scales[k].potential_m2_s2 / pitch;
        Index steps = 0; double dt = 0;
        for (Index trial = 1; trial <= std::min<Index>(c.budgets.substeps_per_tick, 64); ++trial) {
            dt = double(c.calendar.seconds_per_tick) / trial;
            if (model.wave_m_s * dt * 2 / pitch <= .5 && 2 * model.maximum_wind_m_s * dt * 2 / pitch <= .5 &&
                rate * dt <= 1 && acceleration * dt <= .5 * model.maximum_wind_m_s) { steps = trial; break; }
        }
        admitted(steps != 0, "Weather stable substep allowance exceeded");
        const Index work = ticks * steps * (m.leaves.size() * (64 + 16 * model.forcing.count) + m.faces.size() * 24);
        admitted(work <= std::min<Index>(c.budgets.work, 4000000000ULL), "Weather aggregate work budget exceeded");
        auto next = std::make_shared<Data>(*data_);
        auto& fields = next->fields;
        std::vector<FlowCell> flow_next(fields.flow.size());
        std::vector<MoistureCell> water_next(fields.water.size());
        std::vector<double> inverse_area(fields.water.size(), 0), target(fields.water.size(), 0);
        std::vector<SoilTransfer> transfers(fields.water.size());
        std::vector<double> replenished(fields.water.size(), 0), finite_evaporation(fields.water.size(), 0);
        for (const auto& leaf : m.leaves) inverse_area[leaf.state] = 1 / std::pow(leaf.span * pitch, 2);
        PartitionedWeatherReport report{data_->tick, data_->tick + ticks, c.calendar.seconds_per_tick, {}, ::ProcGen::usage(m)};
        report.water.initial_m3 = volume(m, fields, c.cell_metres);
        for (Index outer = 0; outer < ticks; ++outer) {
            cancelled(stop);
            const auto absolute = data_->tick + outer;
            each_leaf(m, c.workers, stop, [&](const Leaf& leaf) {
                auto a = m.climate(leaf.state); illuminate(a, c, absolute); target[leaf.state] = a.instant_target_kelvin;
            });
            for (Index sub = 0; sub < steps; ++sub) {
                cancelled(stop);
                each_leaf(m, c.workers, stop, [&](const Leaf& leaf) {
                    const auto i = leaf.state; const auto& a = m.climate(i); auto& f = fields.flow[i]; auto& q = fields.water[i];
                    const auto correction = c.climate.lapse_kelvin_per_metre * (a.z_metres - c.climate.reference_metres);
                    if (model.thermal_enabled) f.surface_kelvin = *weather_relax(f.surface_kelvin, target[i], dt,
                        1 / (model.use_surface_response ? a.response_seconds : model.uniform_response_seconds));
                    q.reference_kelvin = *weather_relax(q.reference_kelvin, f.surface_kelvin + correction, dt, model.air_relaxation_per_second);
                    f.potential = *weather_relax(f.potential, -model.thermal_potential_per_kelvin *
                        (f.surface_kelvin - (q.reference_kelvin - correction)), dt, model.pressure_relaxation_per_second);
                    const auto rotated = *weather_rotate(f.east_m_s, f.north_m_s,
                        2 * model.rotation_per_second * std::sin(a.latitude_degrees * radians), dt);
                    double east_force = 0, north_force = 0;
                    if (model.forcing.count) {
                        const auto x = leaf.x * pitch, y = leaf.y * pitch, side = leaf.span * pitch;
                        const auto nw = forcing_potential(c, x, y, absolute), ne = forcing_potential(c, x + side, y, absolute);
                        const auto sw = forcing_potential(c, x, y + side, absolute), se = forcing_potential(c, x + side, y + side, absolute);
                        east_force = -.5 * (sw - nw + se - ne) / side; north_force = -.5 * (ne - nw + se - sw) / side;
                    }
                    const auto drag = model.drag_per_second + model.roughness_drag_per_metre_second * a.surface.roughness_metres;
                    f.east_m_s = *weather_relax(rotated[0], model.background_east_m_s, dt, drag) - model.terrain_acceleration_m_s2 * a.east_slope * dt + east_force * dt;
                    f.north_m_s = *weather_relax(rotated[1], model.background_north_m_s, dt, drag) - model.terrain_acceleration_m_s2 * a.north_slope * dt + north_force * dt;
                    flow_next[i] = f;
                });
                if (model.wave_m_s != 0) for (const auto& face : m.faces) {
                    const auto a = fields.flow[face.a]; auto b = face.b == outside ? a : fields.flow[face.b];
                    if (face.b == outside) { if (face.axis == 0) b.east_m_s = -b.east_m_s; else b.north_m_s = -b.north_m_s; }
                    const auto speed = model.wave_m_s;
                    const double nx = face.axis == 0 ? face.sign : 0, ny = face.axis == 1 ? face.sign : 0;
                    const double qa = a.potential / speed, qb = b.potential / speed;
                    const double ua = a.east_m_s, ub = b.east_m_s, va = -a.north_m_s, vb = -b.north_m_s;
                    const double fq = .5 * speed * ((ua + ub) * nx + (va + vb) * ny - (qb - qa));
                    const double fu = .5 * speed * ((qa + qb) * nx - (ub - ua));
                    const double fv = .5 * speed * ((qa + qb) * ny - (vb - va));
                    const auto apply = [&](std::uint32_t i, double sign) {
                        auto& f = flow_next[i]; const auto scale = sign * dt * face.length * inverse_area[i];
                        f.potential += scale * fq * speed; f.east_m_s += scale * fu; f.north_m_s -= scale * fv;
                    };
                    apply(face.a, -1); if (face.b != outside) apply(face.b, 1);
                }
                fields.flow.swap(flow_next);
                each_leaf(m, c.workers, stop, [&](const Leaf& leaf) {
                    const auto& f = fields.flow[leaf.state];
                    admitted(range(f.surface_kelvin, 1, 1000) && range(f.potential, -10000, 10000) &&
                        std::isfinite(f.east_m_s) && std::isfinite(f.north_m_s) &&
                        std::hypot(f.east_m_s, f.north_m_s) <= model.maximum_wind_m_s * (1 + 1e-12), "Weather wind or thermal range exceeded");
                    water_next[leaf.state] = fields.water[leaf.state];
                });
                for (const auto& face : m.faces) {
                    if (face.b == outside) continue;
                    const auto& a = fields.flow[face.a]; const auto& b = fields.flow[face.b];
                    const auto velocity = face.axis == 0 ? .5 * (a.east_m_s + b.east_m_s) : -.5 * (a.north_m_s + b.north_m_s);
                    if (velocity == 0) continue;
                    const auto from = velocity > 0 ? face.a : face.b, to = velocity > 0 ? face.b : face.a;
                    const auto& donor = fields.water[from]; const auto& receiver = fields.water[to];
                    const auto amount = std::abs(velocity) * dt * face.length;
                    water_next[from].vapour_mm -= donor.vapour_mm * amount * inverse_area[from];
                    water_next[from].cloud_mm -= donor.cloud_mm * amount * inverse_area[from];
                    water_next[to].vapour_mm += donor.vapour_mm * amount * inverse_area[to];
                    water_next[to].cloud_mm += donor.cloud_mm * amount * inverse_area[to];
                    water_next[to].reference_kelvin += (donor.reference_kelvin - receiver.reference_kelvin) * amount * inverse_area[to];
                }
                fields.water.swap(water_next);
                each_leaf(m, c.workers, stop, [&](const Leaf& leaf) {
                    const auto i = leaf.state; auto& q = fields.water[i]; auto& soil = fields.soil[i];
                    const auto& a = m.climate(i); const auto& moisture = model.moisture;
                    const auto finite = std::min(q.finite_surface_mm, moisture.surface_evaporation_mm_per_second * a.surface.finite_water_fraction * dt);
                    const auto added = moisture.surface_evaporation_mm_per_second * a.surface.replenished_water_fraction * dt;
                    q.finite_surface_mm -= finite; q.vapour_mm += finite + added;
                    finite_evaporation[i] += finite; replenished[i] += added;
                    const auto local = q.reference_kelvin - c.climate.lapse_kelvin_per_metre * (a.z_metres - c.climate.reference_metres);
                    const auto capacity_result = moisture_capacity(local, moisture);
                    admitted(capacity_result.has_value(),"Weather local air temperature unsupported");
                    const auto capacity = *capacity_result;
                    if (q.vapour_mm > capacity) {
                        const auto amount = (q.vapour_mm - capacity) * std::min(1., moisture.condensation_per_second * dt);
                        q.vapour_mm -= amount; q.cloud_mm += amount;
                    } else {
                        const auto amount = std::min(capacity - q.vapour_mm, q.cloud_mm) * std::min(1., moisture.cloud_evaporation_per_second * dt);
                        q.cloud_mm -= amount; q.vapour_mm += amount;
                    }
                    const auto rain = q.cloud_mm * std::min(1., moisture.rain_per_second * dt); q.cloud_mm -= rain;
                    const auto infiltrated = std::min(soil.capacity_mm - soil.water_mm, rain * soil.infiltration_fraction);
                    soil.water_mm += infiltrated;
                    const auto evaporated = std::min(soil.water_mm, soil.evaporation_mm_per_second * dt);
                    soil.water_mm -= evaporated; q.vapour_mm += evaporated;
                    auto& t = transfers[i]; t.precipitation_mm += rain; t.infiltration_mm += infiltrated;
                    t.overflow_mm += rain - infiltrated; t.evaporation_mm += evaporated;
                    admitted(range(q.vapour_mm, 0, 1e12) && range(q.cloud_mm, 0, 1e12) &&
                        range(q.finite_surface_mm, 0, 1e12) && range(q.reference_kelvin, 179, 601) &&
                        range(local, 1, 2000) && range(soil.water_mm, 0, soil.capacity_mm), "Weather reservoir range exceeded");
                });
            }
            restrict_fields(m, fields);
        }
        auto& ledger = report.water;
        ledger.final_m3 = volume(m, fields, c.cell_metres);
        for (const auto& leaf : m.leaves) {
            const auto i = leaf.state; const auto unit = 1 / inverse_area[i] / 1000;
            ledger.replenished_m3 += replenished[i] * unit; ledger.finite_evaporation_m3 += finite_evaporation[i] * unit;
            ledger.precipitation_m3 += transfers[i].precipitation_mm * unit; ledger.infiltration_m3 += transfers[i].infiltration_mm * unit;
            ledger.overflow_export_m3 += transfers[i].overflow_mm * unit; ledger.soil_evaporation_m3 += transfers[i].evaporation_mm * unit;
        }
        ledger.residual_m3 = ledger.final_m3 + ledger.overflow_export_m3 - ledger.initial_m3 - ledger.replenished_m3;
        ledger.tolerance_m3 = 1e-10 * std::max(1., ledger.initial_m3 + ledger.replenished_m3 + ledger.overflow_export_m3);
        admitted(std::isfinite(ledger.residual_m3) && std::abs(ledger.residual_m3) <= ledger.tolerance_m3, "Partitioned weather water ledger failed");
        next->tick += ticks; next->usage = ::ProcGen::usage(m); next->usage.work = work; next->usage.substeps_per_tick = steps;
        report.usage = next->usage; next->report = report;
        cancelled(stop); return PartitionedWeatherState(std::move(next));
    }
    PartitionedWeatherState PartitionedWeatherState::with_calendar(SolarCalendar calendar) const {
        require(sample_sun(calendar, data_->tick, 0, 0).has_value(), "Invalid weather calendar update");
        auto next = std::make_shared<Data>(*data_); next->config.calendar = calendar; next->report.reset();
        return PartitionedWeatherState(std::move(next));
    }
    WeatherSample PartitionedWeatherState::sample(std::uint32_t cell) const {
        if (cell >= data_->mesh->coarse->size()) throw std::out_of_range("Weather sample outside world");
        auto climate = (*data_->mesh->coarse)[cell]; illuminate(climate, data_->config, data_->tick);
        return {climate, data_->fields.water[cell], data_->fields.flow[cell], data_->fields.soil[cell]};
    }
    WeatherSample PartitionedWeatherState::sample_metres(double east, double south) const {
        const auto& c = data_->config;
        if (!range(east, 0, c.width * c.cell_metres) || !range(south, 0, c.height * c.cell_metres) ||
            east == c.width * c.cell_metres || south == c.height * c.cell_metres) throw std::out_of_range("Weather position outside world");
        const auto pitch = c.cell_metres / data_->mesh->ratio;
        const auto state = data_->mesh->at(static_cast<std::uint32_t>(east / pitch), static_cast<std::uint32_t>(south / pitch), c.width);
        auto climate = data_->mesh->climate(state); illuminate(climate, c, data_->tick);
        return {climate, data_->fields.water[state], data_->fields.flow[state], data_->fields.soil[state]};
    }
    std::span<const MoistureCell> PartitionedWeatherState::water() const { return {data_->fields.water.data(), data_->mesh->coarse->size()}; }
    std::span<const FlowCell> PartitionedWeatherState::flow() const { return {data_->fields.flow.data(), data_->mesh->coarse->size()}; }
    std::span<const SoilCell> PartitionedWeatherState::soil() const { return {data_->fields.soil.data(), data_->mesh->coarse->size()}; }
    std::span<const WeatherPatchId> PartitionedWeatherState::patches() const { return data_->mesh->patches; }
    const PartitionedWeatherConfig& PartitionedWeatherState::config() const { return data_->config; }
    Index PartitionedWeatherState::tick() const { return data_->tick; }
    PartitionedWeatherUsage PartitionedWeatherState::usage() const { return data_->usage; }
    const std::optional<PartitionedWeatherReport>& PartitionedWeatherState::report() const { return data_->report; }
    double PartitionedWeatherState::water_volume_m3() const { return volume(*data_->mesh, data_->fields, data_->config.cell_metres); }
}
