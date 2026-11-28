#include <cheryl/generation/terrain-recipe.h>
#include <cheryl/generation/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
    using namespace ProcGen;
    void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
    template<class Exception,class Operation> void rejects(Operation&& operation,const char* message) {
        try { operation(); } catch (const Exception&) { return; }
        throw std::runtime_error(message);
    }
    void same_tectonics(const TectonicState& first,const TectonicState& second) {
        check(first.tick()==second.tick() && first.random()==second.random() && first.configuration()==second.configuration() &&
            std::ranges::equal(first.heights(),second.heights()) && std::ranges::equal(first.cells(),second.cells()) &&
            std::ranges::equal(first.plates(),second.plates()),"recipe changed tectonic output");
    }
    void terrain() {
        const auto domain=Domain::checked(std::array<Index,2>{13,11}).value();
        TectonicConfiguration model;
        model.plate_count=4; model.minimum_height=-180; model.maximum_height=240;
        model.target_ocean_fraction=.65; model.surface_relaxation=70;
        const TerrainSeedRecipe recipe{domain,{27,0x67656f6772617068,7},{27,0x746563746f6e6963,7},
            {4,-180,240,3,50,37},ElevationAlgorithm::layered_value,
            {LandmassAlgorithm::Continents,.65,2,23},27,model,4};
        std::vector<TerrainRecipeStage> progress;
        const auto generated=generate_terrain_seed(recipe,{},[&](auto stage) { progress.push_back(stage); });
        const std::vector<TerrainRecipeStage> expected{TerrainRecipeStage::plates,TerrainRecipeStage::elevation,
            TerrainRecipeStage::landmasses,TerrainRecipeStage::crust,TerrainRecipeStage::history};
        check(progress==expected,"seed stage order");
        const std::vector<Height> ocean(static_cast<std::size_t>(domain.cells()),model.sea_level);
        const auto plates=start_tectonics(domain,ocean,recipe.plate_random,model).value();
        const auto elevation=generate_elevation(domain.extents(),recipe.elevation_random,recipe.elevation,
            recipe.elevation_budget,recipe.elevation_algorithm).value();
        const auto crust=compose_landmasses(recipe.landmasses,recipe.landmass_seed,plates,elevation.heights());
        const auto initial=start_tectonics(domain,crust,recipe.plate_random,model).value();
        const auto reference=advance_tectonics(initial,4).value();
        check(elevation.descriptor()==generated.elevation.descriptor() &&
            std::ranges::equal(elevation.heights(),generated.elevation.heights()),"recipe changed elevation replay");
        same_tectonics(reference,generated.tectonics);
        std::stop_source between;
        bool entered_history=false;
        rejects<std::runtime_error>([&] {
            static_cast<void>(generate_terrain_seed(recipe,between.get_token(),[&](auto stage) {
                if (stage==TerrainRecipeStage::landmasses) between.request_stop();
                if (stage==TerrainRecipeStage::history) entered_history=true;
            }));
        },"stage-boundary seed cancellation published");
        check(!entered_history,"cancelled recipe entered a later stage");
        auto bounded=tectonic_hard_limits; bounded.ticks=1;
        same_tectonics(reference,advance_tectonic_history(initial,4,bounded));
        same_tectonics(initial,advance_tectonic_history(initial,0));
        std::vector<Index> outlets;
        const auto heights=generated.tectonics.heights();
        for (Index i=0;i<domain.cells();++i)
            if (i%13==0 || i%13==12 || i<13 || i>=130 || heights[static_cast<std::size_t>(i)]<=model.sea_level)
                outlets.push_back(i);
        const TerrainFieldsInput input{domain,heights,27,0,23,outlets,4,{4,0,UINT32_MAX,3}};
        const auto fields=derive_terrain_fields(input);
        check(fields.geography==describe_geography(27,13,11,heights,0,23),"recipe geography parity");
        const auto drainage=analyze_drainage({domain,heights,outlets},drainage_hard_limits).value();
        const auto spill=analyze_spill({domain,heights,outlets},spill_hard_limits).value();
        const auto channels=extract_channels({domain,heights,spill.cells(),outlets},4,channel_hard_limits).value();
        const auto sites=select_settlement_sites(domain,heights,input.sites,settlement_hard_limits).value();
        check(std::ranges::equal(fields.drainage.cells(),drainage.cells()) &&
            std::ranges::equal(fields.spill.cells(),spill.cells()) &&
            std::ranges::equal(fields.channels.mask(),channels.mask()) &&
            std::ranges::equal(fields.sites.sites(),sites.sites()),"recipe derived fields parity");
        std::stop_source stopped; stopped.request_stop();
        rejects<std::runtime_error>([&] { static_cast<void>(generate_terrain_seed(recipe,stopped.get_token())); },"cancelled seed published");
        rejects<std::runtime_error>([&] { static_cast<void>(derive_terrain_fields(input,stopped.get_token())); },"cancelled derivation published");
        rejects<std::runtime_error>([&] { static_cast<void>(advance_tectonic_history(initial,4,bounded,stopped.get_token())); },"cancelled history published");
        bounded.work=0;
        rejects<std::runtime_error>([&] { static_cast<void>(advance_tectonic_history(initial,1,bounded)); },"history budget ignored");
        same_tectonics(initial,start_tectonics(domain,crust,recipe.plate_random,model).value());
        auto invalid=recipe;
        invalid.domain=Domain::checked(std::array<Index,1>{13}).value();
        rejects<std::invalid_argument>([&] { static_cast<void>(generate_terrain_seed(invalid)); },"one-axis seed domain admitted");
        invalid=recipe; invalid.history_ticks=tectonic_hard_limits.ticks+1;
        rejects<std::invalid_argument>([&] { static_cast<void>(generate_terrain_seed(invalid)); },"history interval cap ignored");
    }
    void regional() {
        const auto domain=Domain::checked(std::array<Index,2>{3,3}).value();
        const std::vector<Height> heights(9,1);
        const std::vector<ClimateSurface> surface(9);
        ClimateContext context{.expected_revision={1,1},
            .frame={1000,1000,10,0,0,0,RowNorth::decreasing},
            .calendar={86400,360,60,43200,23.5},.model={}};
        const auto climate=derive_climate({domain,heights,surface,{1,1}},context,36,climate_hard_limits).value();
        std::vector<MoistureCell> moisture(9);
        std::vector<FlowCell> flow(9);
        const std::vector<SoilCell> soil(9,{1,2,1,1e-6});
        for (std::size_t i=0;i<9;++i) {
            moisture[i]={1,.1,0,280};
            flow[i]={280,0,1,0};
        }
        RegionalRecipe recipe{climate,moisture,flow,soil,{},1};
        WeatherWorkspace workspace;
        const auto generated=start_regional_recipe(recipe,workspace);
        const auto weather=start_weather(climate,moisture,flow,recipe.model,weather_hard_limits).value();
        const auto initial=start_regional(weather,soil,regional_hard_limits).value();
        const auto reference=advance_regional(initial,1,regional_hard_limits).value();
        check(generated.report && generated.state.weather().tick()==reference.state.weather().tick() &&
            std::ranges::equal(generated.state.weather().water(),reference.state.weather().water()) &&
            std::ranges::equal(generated.state.weather().flow(),reference.state.weather().flow()) &&
            std::ranges::equal(generated.state.soil(),reference.state.soil()),"regional recipe parity");
        std::stop_source between;
        rejects<std::runtime_error>([&] {
            static_cast<void>(start_regional_recipe(recipe,workspace,between.get_token(),[&](auto stage) {
                if (stage==TerrainRecipeStage::regional) between.request_stop();
            }));
        },"stage-boundary regional cancellation published");
        check(start_regional_recipe(recipe,workspace).state.weather().tick()==generated.state.weather().tick(),
            "workspace reuse after cancelled composition changed its clock");
        recipe.warmup_ticks=0;
        check(!start_regional_recipe(recipe).report,"zero warmup fabricated a report");
        std::stop_source stopped; stopped.request_stop();
        rejects<std::runtime_error>([&] { static_cast<void>(start_regional_recipe(recipe,workspace,stopped.get_token())); },"cancelled regional recipe published");
    }
    void draws() {
        check(indexed_random(0,0)==0 && indexed_random(0,1)==UINT64_C(0xe220a8397b1dcdaf) &&
            indexed_random(0,2)==UINT64_C(0x6e789e6aa1b965f4),"indexed draw golden vectors");
        const auto first=indexed_random(UINT64_MAX,UINT64_MAX);
        for (std::uint64_t i=0;i<100;++i) static_cast<void>(indexed_random(7,i));
        check(first==indexed_random(UINT64_MAX,UINT64_MAX),"indexed draws depend on traversal");
    }
}
int main() {
    try { terrain(); regional(); draws(); std::cout<<"Terrain, regional recipe and indexed draw tests passed\n"; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
