#include <cheryl/generation/terrain-recipe.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace ProcGen {
namespace {
    void cancelled(std::stop_token token) {
        if (token.stop_requested()) throw std::runtime_error("Generation recipe cancelled");
    }
    void stage(TerrainRecipeStage value,const TerrainRecipeObserver& observer,std::stop_token token) {
        cancelled(token);
        if (observer) observer(value);
        cancelled(token);
    }
    std::string reason(const ElevationFailure& failure) { return std::string(elevation_reason_text(failure.reason)); }
    std::string reason(const TectonicFailure& failure) { return std::string(tectonic_reason_text(failure.reason)); }
    std::string reason(const DrainageFailure& failure) { return std::string(drainage_reason_text(failure.reason)); }
    std::string reason(const SpillFailure& failure) { return std::string(spill_reason_text(failure.reason)); }
    std::string reason(const ChannelFailure& failure) { return std::string(channel_reason_text(failure.reason)); }
    std::string reason(const SettlementFailure& failure) { return "reason "+std::to_string(static_cast<int>(failure.reason)); }
    std::string reason(const WeatherFailure& failure) { return std::string(weather_reason_text(failure.reason)); }
    std::string reason(const RegionalFailure& failure) {
        auto text="reason "+std::to_string(static_cast<int>(failure.reason));
        if (failure.weather) text+="; weather: "+reason(*failure.weather);
        return text;
    }
    template<class Result> typename Result::value_type take(Result result,std::string_view operation) {
        if (!result) throw std::runtime_error("Generation "+std::string(operation)+" failed: "+reason(result.error()));
        return std::move(*result);
    }
}

TectonicState advance_tectonic_history(const TectonicState& source,Index ticks,TectonicBudgets budget,std::stop_token token) {
    cancelled(token);
    if (ticks>tectonic_hard_limits.ticks)
        throw std::invalid_argument("Tectonic recipe history exceeds the supported interval");
    const auto batch_size=[&](const TectonicState& state,Index remaining) {
        auto batch=std::min(remaining,std::min(budget.ticks,tectonic_hard_limits.ticks));
        if (remaining && !batch) throw std::runtime_error("Generation tectonic history tick budget refused");
        while (batch>1 && take(tectonic_advance_requirements(state,batch),"tectonic admission").work>
            std::min(budget.work,tectonic_hard_limits.work)) batch/=2;
        return batch;
    };
    auto batch=batch_size(source,ticks);
    auto state=take(advance_tectonics(source,batch,budget,token),"tectonic advance");
    auto remaining=ticks-batch;
    while (remaining) {
        cancelled(token);
        batch=batch_size(state,remaining);
        state=take(advance_tectonics(state,batch,budget,token),"tectonic advance");
        remaining-=batch;
    }
    cancelled(token);
    return state;
}

TerrainSeed generate_terrain_seed(const TerrainSeedRecipe& recipe,std::stop_token token,const TerrainRecipeObserver& observer) {
    cancelled(token);
    if (recipe.domain.dimensions()!=2 || recipe.domain.cells()>world_max_cells ||
        recipe.history_ticks>tectonic_hard_limits.ticks)
        throw std::invalid_argument("Terrain recipe requires a bounded two-axis domain and history interval");
    validate_landmass_configuration(recipe.landmasses);
    // Check primitive scalar/storage/work admission before allocating the initial field.
    const auto needed=take(tectonic_start_requirements(recipe.domain,recipe.tectonics),"tectonic admission");
    if (needed.cells>std::min(recipe.tectonic_budget.cells,tectonic_hard_limits.cells) ||
        needed.storage_bytes>std::min(recipe.tectonic_budget.storage_bytes,tectonic_hard_limits.storage_bytes) ||
        needed.work>std::min(recipe.tectonic_budget.work,tectonic_hard_limits.work))
        throw std::runtime_error("Generation plate seeding budget refused");
    stage(TerrainRecipeStage::plates,observer,token);
    const std::vector<Height> ocean(static_cast<std::size_t>(recipe.domain.cells()),recipe.tectonics.sea_level);
    auto tectonics=take(start_tectonics(recipe.domain,ocean,recipe.plate_random,recipe.tectonics,recipe.tectonic_budget,token),"plate seeding");
    stage(TerrainRecipeStage::elevation,observer,token);
    auto elevation=take(generate_elevation(recipe.domain.extents(),recipe.elevation_random,recipe.elevation,
        recipe.elevation_budget,recipe.elevation_algorithm),"elevation generation");
    stage(TerrainRecipeStage::landmasses,observer,token);
    const auto primordial=compose_landmasses(recipe.landmasses,recipe.landmass_seed,tectonics,elevation.heights(),token);
    stage(TerrainRecipeStage::crust,observer,token);
    tectonics=take(start_tectonics(recipe.domain,primordial,recipe.plate_random,recipe.tectonics,recipe.tectonic_budget,token),"tectonic initialization");
    stage(TerrainRecipeStage::history,observer,token);
    tectonics=advance_tectonic_history(tectonics,recipe.history_ticks,recipe.tectonic_budget,token);
    cancelled(token);
    return {std::move(elevation),std::move(tectonics)};
}

TerrainFields derive_terrain_fields(const TerrainFieldsInput& input,std::stop_token token,const TerrainRecipeObserver& observer) {
    cancelled(token);
    if (input.domain.dimensions()!=2 || input.domain.cells()>world_max_cells || input.heights.size()!=input.domain.cells())
        throw std::invalid_argument("Terrain fields require a bounded matching two-axis heightfield");
    stage(TerrainRecipeStage::geography,observer,token);
    auto geography=describe_geography(input.geography_seed,static_cast<std::uint32_t>(input.domain.extents()[0]),
        static_cast<std::uint32_t>(input.domain.extents()[1]),input.heights,input.sea_level,input.region_cells,token);
    const DrainageInput drainage_input{input.domain,input.heights,input.outlets};
    stage(TerrainRecipeStage::drainage,observer,token);
    auto drainage=take(analyze_drainage(drainage_input,input.drainage_budget),"drainage analysis");
    stage(TerrainRecipeStage::spill,observer,token);
    auto spill=take(analyze_spill(drainage_input,input.spill_budget),"spill analysis");
    stage(TerrainRecipeStage::channels,observer,token);
    auto channels=take(extract_channels({input.domain,input.heights,spill.cells(),input.outlets},
        input.channel_threshold,input.channel_budget),"channel extraction");
    stage(TerrainRecipeStage::sites,observer,token);
    auto sites=take(select_settlement_sites(input.domain,input.heights,input.sites,input.site_budget),"settlement selection");
    cancelled(token);
    return {std::move(geography),std::move(drainage),std::move(spill),std::move(channels),std::move(sites)};
}

RegionalRecipeResult start_regional_recipe(const RegionalRecipe& recipe,WeatherWorkspace& workspace,
    std::stop_token token,const TerrainRecipeObserver& observer) {
    stage(TerrainRecipeStage::weather,observer,token);
    auto weather=take(start_weather(recipe.climate,recipe.moisture,recipe.flow,recipe.model,recipe.weather_budget),"weather initialization");
    stage(TerrainRecipeStage::regional,observer,token);
    auto state=take(start_regional(weather,recipe.soil,recipe.regional_budget),"regional initialization");
    cancelled(token);
    if (!recipe.warmup_ticks) return {std::move(state),std::nullopt};
    stage(TerrainRecipeStage::warmup,observer,token);
    auto advanced=take(advance_regional(state,recipe.warmup_ticks,recipe.regional_budget,workspace,token),"regional weather advance");
    cancelled(token);
    return {std::move(advanced.state),std::move(advanced.report)};
}
RegionalRecipeResult start_regional_recipe(const RegionalRecipe& recipe,std::stop_token token,const TerrainRecipeObserver& observer) {
    WeatherWorkspace workspace;
    return start_regional_recipe(recipe,workspace,token,observer);
}
}
