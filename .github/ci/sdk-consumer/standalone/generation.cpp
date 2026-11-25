#include <cheryl/generation.h>
#include <cheryl/maps/tilemap.h>
#include <cheryl/assets/submission/tilemap2d.h>
#include <cheryl/core/resources/map-storage/file-storage.h>

#include "consumer-input.h"

#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <sstream>

namespace {
    namespace Render = CE::Rendering;
    namespace Submit = Render::Submission;
    namespace Tiles = CE::Assets::Tilesets;
    namespace Maps = CE::Tilemaps;
    namespace Storage = CE::Maps;

    struct Geometry final : Render::Geometry::Buffer2D {
        mutable unsigned native_calls = 0;
        Render::Geometry::Layout2D vertex_layout() const noexcept override { return Render::Geometry::Layout2D::Position3UV2; }
        Render::Geometry::Topology topology() const noexcept override { return Render::Geometry::Topology::TriangleStrip; }
        std::size_t vertex_count() const noexcept override { return 8; }
        void bind() const override { ++native_calls; }
        void draw(std::size_t, std::size_t) const override { ++native_calls; }
    };
    struct Image final : Render::Resources::Image {
        mutable unsigned native_calls = 0;
        Render::Geometry::PixelSize pixel_size() const override { return {2, 1}; }
        void bind(std::uint32_t) const override { ++native_calls; }
    };
    struct Pipeline final : Render::Resources::Pipeline {
        static Render::Pipelines::Definition recipe() {
            Render::Pipelines::Definition definition;
            definition.program_sources = {"consumer.vert", "consumer.frag"};
            definition.topology = Render::Geometry::Topology::TriangleStrip;
            definition.parameters = {
                {"model", Render::Parameters::Type::Mat4, true, Render::Parameters::Semantic::Model},
                {"view", Render::Parameters::Type::Mat4, true, Render::Parameters::Semantic::View},
                {"projection", Render::Parameters::Type::Mat4, true, Render::Parameters::Semantic::Projection},
                {"alpha", Render::Parameters::Type::Float, true, Render::Parameters::Semantic::Alpha},
                {"scale", Render::Parameters::Type::Float, true, Render::Parameters::Semantic::Scale},
                {"image", Render::Parameters::Type::Sampler2D, true}
            };
            return definition;
        }
        Pipeline() : Render::Resources::Pipeline(recipe()) {}
    };
    void weather_boundary() {
        const auto domain = ProcGen::Domain::checked(std::array<ProcGen::Index, 2>{3, 3}).value();
        const std::array<ProcGen::Height, 9> heights{};
        const std::array<ProcGen::ClimateSurface, 9> surface{};
        ProcGen::ClimateContext context;
        context.expected_revision = {1, 1};
        context.frame = {100, 100, 10, 0, 40, 0, ProcGen::RowNorth::decreasing};
        context.calendar = {86'400, 360, 1, 0, 23.5};
        const auto baseline = ProcGen::derive_climate({domain, heights, surface, {1, 1}}, context, 0,
                                                     ProcGen::climate_hard_limits).value();
        const std::array<ProcGen::MoistureCell, 9> water{};
        const std::array<ProcGen::FlowCell, 9> flow{};
        ProcGen::CopyMetrics::baseline_bytes = ProcGen::CopyMetrics::weather_bytes = 0;
        const auto state = ProcGen::start_weather(baseline, water, flow, {}, ProcGen::weather_hard_limits).value();
        Consumer::require(ProcGen::CopyMetrics::baseline_bytes >= 9 * sizeof(ProcGen::ClimateCell),
                          "Producer baseline copies did not reach the consumer metrics");
        ProcGen::CopyMetrics::baseline_bytes = ProcGen::CopyMetrics::weather_bytes = 0;
        const auto copied = state;
        const auto copied_payload = state.water().size_bytes() + state.flow().size_bytes() +
                                    state.forcing_east().size_bytes() + state.forcing_north().size_bytes();
        Consumer::require(ProcGen::CopyMetrics::baseline_bytes >= 9 * sizeof(ProcGen::ClimateCell) &&
                              ProcGen::CopyMetrics::weather_bytes == copied_payload &&
                              copied.water().data() != state.water().data() && copied.flow().data() != state.flow().data() &&
                              copied.baseline().cells().data() != state.baseline().cells().data(),
                          "Consumer weather copies did not retain independent allocator-backed storage");
        ProcGen::CopyMetrics::baseline_bytes = ProcGen::CopyMetrics::weather_bytes = 0;
        ProcGen::WeatherWorkspace workspace;
        const auto advanced = ProcGen::advance_weather(copied, baseline, 1, ProcGen::weather_hard_limits, workspace).value();
        Consumer::require(advanced.state.tick() == 1 && state.tick() == 0 && copied.tick() == 0 &&
                              advanced.state.water().data() != state.water().data() && workspace.retained_bytes() != 0 &&
                              workspace.copied_state_bytes == state.water().size_bytes() + state.flow().size_bytes() &&
                              ProcGen::CopyMetrics::weather_bytes == workspace.copied_state_bytes &&
                              ProcGen::CopyMetrics::baseline_bytes >= 9 * sizeof(ProcGen::ClimateCell),
                          "Producer weather advance did not share metrics or preserve input owners");
    }
    Maps::Map adopt(const Storage::Snapshot& snapshot) {
        Maps::Map map({snapshot.width, snapshot.height}, 1);
        for (std::uint32_t row = 0; row < snapshot.height; ++row)
            for (std::uint32_t column = 0; column < snapshot.width; ++column) {
                const auto& key = snapshot.layers.at(0).cells.at(row * snapshot.width + column);
                Consumer::require(key == "consumer:floor" || key == "consumer:solid", "Reload changed a tile key");
                map.set({0}, {column, row}, {key == "consumer:floor" ? 1u : 2u});
            }
        return map;
    }
}

int main(int argc, char** argv) {
    try {
        Consumer::require(argc == 2, "Expected a caller-owned map output path");
        const std::array<ProcGen::Index, 2> extents{9, 7};
        ProcGen::CaveConfiguration configuration;
        configuration.solid_fill = 0;
        configuration.steps = 0;
        const auto cave = ProcGen::generate_cave(extents, {0x5eed, 11, 3}, configuration, ProcGen::cave_hard_limits).value();
        const auto replay = ProcGen::replay_cave(cave.descriptor()).value();
        Consumer::require(cave.measurements() == replay.measurements() && cave.measurements().floor == 35 &&
                              cave.measurements().solid == 28,
                          "Generation or deterministic replay changed the requested cave");
        Maps::Map map({9, 7}, 1);
        Storage::Snapshot snapshot{"consumer:generated", 9, 7, {{"ground", {}}}, {{"entry", "ground", 1, 1}}};
        for (std::int64_t row = 0; row < 7; ++row)
            for (std::int64_t column = 0; column < 9; ++column) {
                const auto index = static_cast<std::size_t>(row * 9 + column);
                const Maps::TileId tile{cave.occupancy()[index] == 0 ? 1u : 2u};
                map.set({0}, {column, row}, tile);
                snapshot.layers[0].cells.emplace_back(map.get({0}, {column, row}).value == 1 ? "consumer:floor" : "consumer:solid");
                Consumer::require(cave.occupancy()[index] == replay.occupancy()[index], "Replay changed generated occupancy");
            }
        const auto geometry = std::make_shared<Geometry>();
        const auto image = std::make_shared<Image>();
        const auto pipeline = std::make_shared<Pipeline>();
        const auto material = std::make_shared<Render::Resources::Material>(Render::Materials::Definition{pipeline, {}});
        Tiles::Definition definition;
        definition.grid.frame = {1, 1};
        definition.pivot = {0, 0};
        definition.grid.columns = 2;
        definition.grid.rows = 1;
        const auto asset = std::make_shared<Tiles::Asset>(Tiles::Data{geometry, image, definition, material});
        Submit::TilemapBindings bindings;
        bindings.add({1}, asset, 0);
        bindings.add({2}, asset, 1);
        const Submit::TilemapView view{{0, 0}, {1, 1}, {0, 0, 9, 7}, std::chrono::milliseconds{0}};
        const auto before = Submit::resolve_tilemap_layer(map, {0}, bindings, view, {}, {});
        Consumer::require(before.size() == 63, "Generated map did not resolve all CPU draw packets");
        Storage::Snapshot loaded;
#if defined(__linux__)
        const std::filesystem::path output = argv[1];
        Storage::save(output, snapshot);
        loaded = Storage::load(output);
#else
        bool unsupported = false;
        try { Storage::save(argv[1], snapshot); }
        catch (const Storage::Error& error) { unsupported = error.code == Storage::Code::UnsupportedPlatform; }
        Consumer::require(unsupported, "File storage did not preserve its supported platform contract");
        std::istringstream encoded(Storage::encode(snapshot));
        loaded = Storage::parse(encoded, "consumer:generated");
#endif
        Consumer::require(loaded == snapshot, "Map save/reload lost generated cells or spawn metadata");
        const auto restored = adopt(loaded);
        const auto after = Submit::resolve_tilemap_layer(restored, {0}, bindings, view, {}, {});
        Consumer::require(after.size() == before.size(), "Reload changed the number of CPU packets");
        for (std::size_t index = 0; index < before.size(); ++index) {
            const auto expected = cave.occupancy()[index] == 0 ? 0u : 4u;
            Consumer::require(before[index].first_vertex == expected && after[index].first_vertex == expected &&
                                  before[index].vertex_count == 4 && after[index].vertex_count == 4 &&
                                  before[index].geometry == after[index].geometry &&
                                  before[index].material == after[index].material &&
                                  std::get<glm::mat4>(before[index].parameters.at("model")) ==
                                      std::get<glm::mat4>(after[index].parameters.at("model")),
                              "Reload changed resolved tile identity, geometry or placement");
        }
        Consumer::require(geometry->native_calls == 0 && image->native_calls == 0, "CPU tile resolution touched a native device");
        weather_boundary();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
