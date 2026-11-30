#include <cheryl/generation/partitioned-weather.h>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <iostream>
#include <string_view>
#include <stdexcept>

namespace {
    using namespace ProcGen;
    void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
    template<class F> void rejects(F&& f, const char* message) {
        bool failed = false; try { f(); } catch (const std::exception&) { failed = true; } check(failed, message);
    }
    PartitionedWeatherConfig configuration(std::uint32_t width = 12, std::uint32_t height = 6) {
        PartitionedWeatherConfig c; c.width = width; c.height = height; c.north_latitude = c.south_latitude = 0;
        c.model.wave_m_s = 0; c.model.rotation_per_second = 0; c.model.drag_per_second = 0;
        c.model.roughness_drag_per_metre_second = 0; c.model.terrain_acceleration_m_s2 = 0;
        c.model.pressure_relaxation_per_second = 0; c.model.thermal_potential_per_kelvin = 0;
        c.model.air_relaxation_per_second = 0; c.model.thermal_enabled = false;
        c.model.background_east_m_s = 2; c.model.background_north_m_s = 0;
        c.model.moisture.condensation_per_second = 0; c.model.moisture.cloud_evaporation_per_second = 0;
        c.model.moisture.rain_per_second = 0; c.model.moisture.surface_evaporation_mm_per_second = 0;
        return c;
    }
    std::vector<WeatherInitialCell> inputs(const PartitionedWeatherConfig& c) {
        std::vector<WeatherInitialCell> result(c.width * c.height);
        for (std::uint32_t y = 0; y < c.height; ++y) for (std::uint32_t x = 0; x < c.width; ++x) {
            auto& a = result[x + y * c.width];
            a.water.vapour_mm = (x + .5) * c.cell_metres < 150000 ? 20 : 0;
            a.water.reference_kelvin = 280; a.flow = {280, 0, 2, 0}; a.soil = {1, 2, 1, 0};
        }
        return result;
    }
    void ledger(const PartitionedWeatherState& state) {
        check(state.report().has_value(), "Weather report missing");
        const auto& r = state.report()->water;
        check(std::abs(r.residual_m3) <= r.tolerance_m3, "Water ledger failed");
        check(std::abs(state.water_volume_m3() - r.final_m3) <= r.tolerance_m3, "Report differs from state");
    }
    void seams() {
        auto c = configuration(); auto input = inputs(c);
        const auto initial = PartitionedWeatherState::start(c, input);
        const std::array patches{WeatherPatchId{0,0}, WeatherPatchId{1,0}};
        const auto detailed = initial.activate(patches).advance(10);
        auto fine_config = c; fine_config.width *= 5; fine_config.height *= 5; fine_config.cell_metres = 5000;
        const auto uniform = PartitionedWeatherState::start(fine_config, inputs(fine_config)).advance(10);
        for (std::uint32_t y = 0; y < fine_config.height; ++y) for (std::uint32_t x = 0; x < fine_config.width; ++x) {
            const auto a = detailed.sample_metres((x + .5) * 5000, (y + .5) * 5000);
            const auto b = uniform.sample(x + y * fine_config.width);
            check(std::abs(a.water.vapour_mm - b.water.vapour_mm) < 1e-11, "Fine patch seam differs from uniform calculation");
        }
        const auto mixed = initial.activate(std::span{patches}.first(1)).advance(10);
        check(mixed.sample_metres(151000, 75000).water.vapour_mm > 0, "Moisture did not cross fine/coarse boundary");
        check(detailed.sample_metres(151000, 75000).water.vapour_mm > 0, "Moisture did not cross fine/fine boundary");
        ledger(detailed); ledger(mixed);
        check(initial.tick() == 36 && initial.water()[6].vapour_mm == 0, "Advance mutated its input");
        const auto retired = mixed.activate({});
        check(std::abs(retired.water_volume_m3() - mixed.water_volume_m3()) < 1e-3, "Retirement lost water");
        const auto restored = retired.activate(std::span{patches}.first(1));
        check(std::abs(restored.water_volume_m3() - mixed.water_volume_m3()) < 1e-3, "Activation lost water");
        std::cout << "Patch seams, coarse/fine transfers and refinement conservation passed\n";
    }
    void lifecycle() {
        auto c = configuration(18, 12); c.model.wave_m_s = 2;
        auto input = inputs(c);
        for (auto& a : input) { a.water.cloud_mm = 1; a.soil.evaporation_mm_per_second = .000001; }
        c.model.moisture.rain_per_second = 1. / 900;
        const auto initial = PartitionedWeatherState::start(c, input);
        const std::array patches{WeatherPatchId{0,0}, WeatherPatchId{1,0}, WeatherPatchId{2,0}, WeatherPatchId{0,1}, WeatherPatchId{1,1}, WeatherPatchId{2,1}};
        const auto one = initial.activate(patches).advance(4);
        auto parallel_config = c; parallel_config.workers = 4;
        auto reverse = patches; std::ranges::reverse(reverse);
        const auto four = PartitionedWeatherState::start(parallel_config, input).activate(reverse).advance(4);
        check(std::ranges::equal(one.water(), four.water()) && std::ranges::equal(one.flow(), four.flow()) &&
            std::ranges::equal(one.soil(), four.soil()), "Worker or activation order changed weather");
        check(one.report()->water.precipitation_m3 > 0 && one.report()->water.infiltration_m3 > 0, "Rain did not reach soil");
        ledger(one); ledger(four);
        auto calendar = c.calendar; calendar.epoch_seconds += 180 * 86400;
        const auto season = one.with_calendar(calendar);
        check(season.tick() == one.tick() && std::ranges::equal(season.water(), one.water()) &&
            std::ranges::equal(season.soil(), one.soil()), "Calendar change reset weather reservoirs");
        const auto copy = one;
        check(copy.water().data() != one.water().data(), "Explicit copy borrowed evolving storage");
        const auto successor = one.advance(1); check(successor.tick() == one.tick() + 1, "Weather clock reset");
        std::stop_source stop; stop.request_stop();
        rejects([&] { static_cast<void>(one.advance(1, stop.get_token())); }, "Cancelled advance succeeded");
        check(one.tick() == 40, "Cancellation changed published tick");
        rejects([&] { static_cast<void>(one.sample_metres(c.width * c.cell_metres, 0)); }, "Exterior sample accepted");
        rejects([&] { static_cast<void>(one.advance(11)); }, "Tick budget ignored");
        const std::array bad{WeatherPatchId{999,999}};
        rejects([&] { static_cast<void>(one.activate(bad)); }, "Outside patch accepted");
        auto limited = c; limited.budgets.active_patches = 0;
        const auto coarse = PartitionedWeatherState::start(limited, input);
        rejects([&] { static_cast<void>(coarse.activate(patches)); }, "Aggregate patch budget ignored");
        const std::vector<WeatherPatchId> oversized(65,WeatherPatchId{0,0});
        rejects([&] { static_cast<void>(initial.activate(oversized)); },"Patch request allocation was not bounded");
        auto periodic=c;periodic.model.boundary=MoistureBoundary::periodic;
        periodic.model.forcing.count=1;periodic.model.forcing.scales[0]={4,20,1};
        rejects([&] { static_cast<void>(PartitionedWeatherState::start(periodic,input)); },"Nonperiodic forcing accepted on a wrapped world");
        periodic.width=16;periodic.height=12;
        auto periodic_input=inputs(periodic);
        for(std::uint32_t i=0;i<periodic_input.size();++i)periodic_input[i].water.vapour_mm=i%periodic.width==periodic.width-1?20:0;
        const auto wrapped=PartitionedWeatherState::start(periodic,periodic_input).activate(std::span{patches}.first(1)).advance(2);
        check(wrapped.sample_metres(1000,2500).water.vapour_mm>0,"Periodic coarse/fine seam blocked moisture");
        ledger(wrapped);
        auto storage_limited=c;storage_limited.budgets.storage_bytes=2*1024*1024;
        const auto admitted_coarse=PartitionedWeatherState::start(storage_limited,input);
        rejects([&]{static_cast<void>(admitted_coarse.activate(patches));},"Aggregate replacement storage budget ignored");
        auto work_limited=c;work_limited.budgets.work=0;
        const auto no_work=PartitionedWeatherState::start(work_limited,input);
        rejects([&]{static_cast<void>(no_work.advance(1));},"Aggregate numerical work budget ignored");
        check(no_work.tick()==c.initial_tick,"Rejected work modified the input clock");
        auto oversized_core=c;oversized_core.patch_coarse_cells=11;
        rejects([&]{static_cast<void>(PartitionedWeatherState::start(oversized_core,input));},"Local 256 km projection safeguard removed");
        std::cout << "Worker order, rain/soil ledger, clock, cancellation and admission passed\n";
    }
    void large_world() {
        auto c = configuration(64,48); const auto world = PartitionedWeatherState::start(c, inputs(c));
        const std::array patches{WeatherPatchId{4,3}, WeatherPatchId{5,3}, WeatherPatchId{4,4}, WeatherPatchId{5,4}};
        const auto active = world.activate(patches).advance(1);
        check(active.usage().leaf_cells < 64 * 48 * 25 && active.usage().patch_count == 4, "Fine simulation covered the entire world");
        ledger(active);
        std::cout << "1600 x 1200 km world with bounded fine coverage passed\n";
    }
    void benchmark() {
        auto c=configuration(36,36);c.budgets.active_patches=36;c.workers=2;
        c.model=WeatherModel{};c.model.background_east_m_s=2;
        c.model.forcing.count=2;c.model.forcing.scales[0]={16,8,.25};c.model.forcing.scales[1]={32,16,.1};
        const auto base=PartitionedWeatherState::start(c,inputs(c));
        std::vector<WeatherPatchId> full,nearby;
        for(std::uint32_t y=0;y<6;++y)for(std::uint32_t x=0;x<6;++x) {
            full.push_back({x,y});if(x>=2 && x<5 && y>=2 && y<5)nearby.push_back({x,y});
        }
        auto all=base.activate(full),active=base.activate(nearby);
        const auto measure=[](PartitionedWeatherState state) {
            const auto start=std::chrono::steady_clock::now();
            for(unsigned i=0;i<5;++i)state=state.advance(10);
            const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            ledger(state);return elapsed;
        };
        const auto full_ms=measure(all),active_ms=measure(active);
        std::cout<<"50 ticks, 900 x 900 km, identical fine pitch and workers: full="<<all.usage().leaf_cells<<" cells, "<<full_ms
            <<" ms; active="<<active.usage().leaf_cells<<" cells, "<<active_ms<<" ms; ratio="<<full_ms/active_ms<<"x\n";
        std::cout<<"Distant weather uses the coarse approximation; timings include shared-face exchanges and exclude activation.\n";
        std::cout<<"Solar/thermal forcing, wave coupling, curl wind, rain and soil exchange enabled.\n";
    }
}
int main(int argc,char** argv) {
    try { if(argc==2 && std::string_view(argv[1])=="--benchmark")benchmark();else {seams(); lifecycle(); large_world();} return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
