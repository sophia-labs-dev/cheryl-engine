#include <assets/submission/tile-grid2d.h>

#include <assets/resources/resource-provider.h>
#include <core/rendering/render-frame.h>
#include <gtest/gtest.h>
#include <internals/exceptions.h>

#include <array>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#ifdef GL_VERSION_3_3
#error Tile grid preparation and packet resolution must not include OpenGL.
#endif

namespace {
    namespace Maps = CE::Tilemaps;
    namespace Submit = CE::Rendering::Submission;
    namespace Render = CE::Rendering;
    using CE::Exceptions::invalid_args;

    struct GridGeometry final : Render::Geometry::Buffer2D {
        std::vector<Render::Geometry::Vertex2DColor> vertices;
        Render::Geometry::Layout2D layout = Render::Geometry::Layout2D::Position3UV2Color4;
        Render::Geometry::Topology primitives = Render::Geometry::Topology::Triangles;

        explicit GridGeometry(std::span<const Render::Geometry::Vertex2DColor> input)
        : vertices(input.begin(), input.end()) {}
        Render::Geometry::Layout2D vertex_layout() const noexcept override { return layout; }
        Render::Geometry::Topology topology() const noexcept override { return primitives; }
        std::size_t vertex_count() const noexcept override { return vertices.size(); }
        void bind() const override { throw std::logic_error("CPU grid resolution must not bind"); }
        void draw(std::size_t, std::size_t) const override { throw std::logic_error("CPU grid resolution must not draw"); }
    };

    struct GridImage final : Render::Resources::Image {
        Render::Geometry::PixelSize size{32, 16};
        Render::Geometry::PixelSize pixel_size() const override { return size; }
        void bind(std::uint32_t) const override { throw std::logic_error("CPU grid resolution must not bind an image"); }
    };

    struct GridPipeline final : Render::Resources::Pipeline {
        static Render::Pipelines::Definition recipe() {
            Render::Pipelines::Definition result;
            result.program_sources = {"grid.vert", "grid.frag"};
            result.vertex_layout = Render::Geometry::Layout2D::Position3UV2Color4;
            result.parameters = {
                {"projection", Render::Parameters::Type::Mat4, true, Render::Parameters::Semantic::Projection},
                {"view", Render::Parameters::Type::Mat4, true, Render::Parameters::Semantic::View},
                {"model", Render::Parameters::Type::Mat4, true, Render::Parameters::Semantic::Model},
                {"alpha", Render::Parameters::Type::Float, true, Render::Parameters::Semantic::Alpha},
                {"scale", Render::Parameters::Type::Float, true, Render::Parameters::Semantic::Scale},
                {"image", Render::Parameters::Type::Sampler2D, true}
            };
            return result;
        }
        explicit GridPipeline(Render::Pipelines::Definition definition = recipe())
        : Render::Resources::Pipeline(std::move(definition)) {}
    };

    struct GridProvider final : Render::Resources::Provider {
        enum class Fault { None, Null, Layout, Topology, Count };
        Fault fault = Fault::None;
        int calls = 0;
        int fail_at = 0;
        std::vector<std::weak_ptr<GridGeometry>> uploads;

        using Render::Resources::Provider::upload_geometry;
        std::shared_ptr<Render::Resources::Image> create_image(const CE::Assets::Images::Decoded&) override { return {}; }
        std::shared_ptr<Render::Resources::Image> create_font_atlas(std::span<const unsigned char>, Render::Geometry::PixelSize) override {
            return {};
        }
        std::shared_ptr<Render::Geometry::Buffer2D>
        upload_geometry(std::span<const Render::Geometry::Vertex2D>, Render::Geometry::Topology) override {
            throw std::logic_error("Grid upload requires colored vertices");
        }
        std::shared_ptr<Render::Geometry::Buffer2D>
        upload_geometry(std::span<const Render::Geometry::Vertex2DColor> vertices, Render::Geometry::Topology topology) override {
            EXPECT_EQ(topology, Render::Geometry::Topology::Triangles);
            if (++calls == fail_at)
                throw std::runtime_error("upload failed");
            if (fault == Fault::Null)
                return {};
            auto result = std::make_shared<GridGeometry>(vertices);
            if (fault == Fault::Layout)
                result->layout = Render::Geometry::Layout2D::Position3UV2;
            if (fault == Fault::Topology)
                result->primitives = Render::Geometry::Topology::TriangleStrip;
            if (fault == Fault::Count)
                result->vertices.pop_back();
            uploads.push_back(result);
            return result;
        }
        std::shared_ptr<Render::Resources::Program> link_program(const std::vector<std::filesystem::path>&) override { return {}; }
    };

    struct GridFixture {
        GridProvider provider;
        std::shared_ptr<GridImage> image = std::make_shared<GridImage>();
        std::shared_ptr<const Render::Resources::Material> material =
            std::make_shared<Render::Resources::Material>(Render::Materials::Definition{std::make_shared<GridPipeline>(), {}});
        Submit::TileGridLayout layout{{5, 3}, {10, 8}, {2, 2}};
        CE::Assets::Grids::Definition atlas{{0, 0}, {8, 8}, {0, 0}, 2, 4};
        std::vector<Submit::TileGridCell> cells = std::vector<Submit::TileGridCell>(15, {0, glm::vec4{1}});

        Submit::PreparedTileGrid2D prepare() const { return Submit::prepare_tile_grid(layout, atlas, image->size, cells); }
        Submit::TileGrid2D upload() { return Submit::upload_tile_grid(prepare(), image, material, provider); }
        Submit::TileGridView full_view() const { return {{100, 200}, {0, 0, 50, 24}}; }
    };
}

TEST(tile_grid, chunks) {
    GridFixture fixture;
    const auto prepared = fixture.prepare();
    EXPECT_EQ(prepared.chunk_count(), 6u);
    EXPECT_EQ(prepared.vertex_count(), 90u);
    const auto grid = Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider);
    ASSERT_EQ(grid.chunks().size(), 6u);
    EXPECT_EQ(grid.chunks()[0].coordinate, (Maps::Point{0, 0}));
    EXPECT_EQ(grid.chunks()[1].coordinate, (Maps::Point{1, 0}));
    EXPECT_EQ(grid.chunks()[3].coordinate, (Maps::Point{0, 1}));
    EXPECT_EQ(grid.chunks().back().cells, (Maps::CellRange{4, 5, 2, 3}));
    EXPECT_EQ(grid.chunks()[0].geometry->vertex_count(), 24u);
    EXPECT_EQ(grid.chunks().back().geometry->vertex_count(), 6u);
    const auto layout = grid.layout();
    EXPECT_EQ(Maps::pick_cell(layout.extent, layout.cell_size, {49, 23}), (Maps::Point{4, 2}));
}

TEST(tile_grid, atlas) {
    GridFixture fixture;
    fixture.layout = {{1, 1}, {10, 8}, {2, 2}};
    fixture.atlas = {{2, 1}, {8, 4}, {2, 1}, 2, 2};
    fixture.cells = {{3, {0.2f, 0.4f, 0.6f, 0.8f}}};
    const auto prepared = fixture.prepare();
    fixture.cells[0] = {0, glm::vec4{1}}; // The prepared generation must own the source/tint snapshot.
    const auto grid = Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider);
    const auto geometry = fixture.provider.uploads[0].lock();
    ASSERT_TRUE(geometry);
    const auto& tl = geometry->vertices[0];
    const auto& br = geometry->vertices[2];
    EXPECT_FLOAT_EQ(tl.x, 0);
    EXPECT_FLOAT_EQ(tl.y, 0);
    EXPECT_FLOAT_EQ(br.x, 10);
    EXPECT_FLOAT_EQ(br.y, -8);
    EXPECT_FLOAT_EQ(tl.u, 12.0f / 32);
    EXPECT_FLOAT_EQ(tl.v, 1.0f - 6.0f / 16);
    EXPECT_FLOAT_EQ(br.u, 20.0f / 32);
    EXPECT_FLOAT_EQ(br.v, 1.0f - 10.0f / 16);
    EXPECT_FLOAT_EQ(tl.r, 0.2f);
    EXPECT_FLOAT_EQ(tl.g, 0.4f);
    EXPECT_FLOAT_EQ(tl.b, 0.6f);
    EXPECT_FLOAT_EQ(tl.a, 0.8f);
    EXPECT_EQ(grid.chunks().size(), 1u);
}

TEST(tile_grid, culling) {
    GridFixture fixture;
    const auto grid = fixture.upload();
    auto view = fixture.full_view();
    view.visible = {20, 0, 40, 16}; // Exactly touches the neighboring chunks.
    const auto packets = Submit::resolve_tile_grid(grid, view, {}, {});
    ASSERT_EQ(packets.size(), 1u);
    EXPECT_EQ(packets[0].geometry, grid.chunks()[1].geometry);
    EXPECT_EQ(std::get<glm::mat4>(packets[0].parameters.at("model"))[3], (glm::vec4{100, 200, 0, 1}));
    EXPECT_EQ(std::get<Render::Parameters::ImageBinding>(packets[0].parameters.at("image")).image, fixture.image);
    view.visible = {19, 0, 21, 1};
    EXPECT_EQ(Submit::resolve_tile_grid(grid, view, {}, {}).size(), 2u);
    view.visible = {50, 0, 51, 24};
    EXPECT_TRUE(Submit::resolve_tile_grid(grid, view, {}, {}).empty());
    view.visible = {0, 0, 0, 24};
    EXPECT_TRUE(Submit::resolve_tile_grid(grid, view, {}, {}).empty());
    EXPECT_EQ(fixture.provider.calls, 6); // Preparation/resolution never repeats an upload.
}

TEST(tile_grid, layers) {
    GridFixture fixture;
    fixture.cells[0].source.reset();
    const auto base = fixture.upload();
    for (auto& cell : fixture.cells)
        cell.source.reset();
    fixture.cells.back().source = 1;
    const auto detail = fixture.upload();
    ASSERT_EQ(detail.chunks().size(), 1u);
    Render::Frame frame;
    Render::FrameWriter writer(frame);
    auto pass = writer.begin_pass(glm::mat4{1}, glm::mat4{1});
    const Submit::Context2D context{pass.semantics(), pass.parameters(), pass.constraints()};
    pass.add(Submit::resolve_tile_grid(base, fixture.full_view(), {}, context));
    pass.add(Submit::resolve_tile_grid(detail, fixture.full_view(), {}, context));
    const auto& draws = frame.passes()[0].draws;
    ASSERT_EQ(draws.size(), 7u);
    EXPECT_EQ(draws.back().geometry, detail.chunks()[0].geometry);
    for (std::size_t i = 0; i < draws.size(); ++i)
        EXPECT_EQ(draws[i].authored_order, i);
    const auto retained = draws[0].geometry;
    const auto count = retained->vertex_count();
    fixture.cells[1].tint = {1, 0, 0, 1};
    const auto replacement = fixture.upload();
    EXPECT_NE(replacement.chunks()[0].geometry, retained);
    EXPECT_EQ(retained->vertex_count(), count);
}

TEST(tile_grid, empty) {
    GridFixture fixture;
    for (auto& cell : fixture.cells)
        cell.source.reset();
    const auto prepared = fixture.prepare();
    EXPECT_EQ(prepared.chunk_count(), 0u);
    EXPECT_EQ(prepared.vertex_count(), 0u);
    const auto grid = Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider);
    EXPECT_EQ(fixture.provider.calls, 0);
    EXPECT_TRUE(Submit::resolve_tile_grid(grid, fixture.full_view(), {}, {}).empty());
}

TEST(tile_grid, retained_packets) {
    std::vector<Render::DrawPacket2D> packets;
    std::weak_ptr<const Render::Resources::Image> image;
    std::weak_ptr<const Render::Resources::Material> material;
    std::weak_ptr<const Render::Geometry::Buffer2D> geometry;
    {
        GridFixture fixture;
        const auto grid = fixture.upload();
        Render::DrawStyle2D style;
        style.alpha = 0.5f;
        style.clip = Render::ClipRegion2D{{0, 0, 50, 24}, 100, 100};
        const auto override =
            std::make_shared<Render::Resources::Material>(Render::Materials::Definition{std::make_shared<GridPipeline>(), {}});
        style.material = override;
        packets = Submit::resolve_tile_grid(grid, fixture.full_view(), style, {});
        ASSERT_EQ(packets.size(), 6u);
        EXPECT_EQ(packets[0].material, override);
        EXPECT_EQ(packets[0].clip, style.clip);
        EXPECT_FLOAT_EQ(std::get<float>(packets[0].parameters.at("alpha")), 0.5f);
        image = fixture.image;
        material = override;
        geometry = grid.chunks()[0].geometry;
    }
    EXPECT_FALSE(image.expired());
    EXPECT_FALSE(material.expired());
    EXPECT_FALSE(geometry.expired());
    packets.clear();
    EXPECT_TRUE(image.expired());
    EXPECT_TRUE(material.expired());
    EXPECT_TRUE(geometry.expired());
}

TEST(tile_grid, invalid_input) {
    GridFixture fixture;
    const auto valid_layout = fixture.layout;
    const auto valid_atlas = fixture.atlas;
    fixture.layout.chunk_extent = {0, 2};
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.layout.chunk_extent = {257, 256};
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.layout = valid_layout;
    fixture.layout.cell_size.width = std::numeric_limits<double>::infinity();
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.layout = valid_layout;
    fixture.atlas.spacing.x = std::numeric_limits<std::uint32_t>::max();
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.atlas = valid_atlas;
    fixture.atlas.columns = std::numeric_limits<std::size_t>::max();
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.atlas = valid_atlas;
    fixture.cells[0].source = 8;
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.cells[0].source = 0;
    fixture.cells[0].tint.a = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    fixture.cells[0].tint = glm::vec4{1};
    fixture.cells.pop_back();
    EXPECT_THROW(static_cast<void>(fixture.prepare()), invalid_args);
    EXPECT_EQ(fixture.provider.calls, 0);
}

TEST(tile_grid, upload_failure) {
    GridFixture fixture;
    const auto prepared = fixture.prepare();
    fixture.provider.fail_at = 2;
    EXPECT_THROW(
        static_cast<void>(Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider)), std::runtime_error
    );
    ASSERT_EQ(fixture.provider.uploads.size(), 1u);
    EXPECT_TRUE(fixture.provider.uploads[0].expired());
    EXPECT_EQ(prepared.chunk_count(), 6u);
    fixture.provider.fail_at = 0;
    const auto retry = Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider);
    EXPECT_EQ(retry.chunks().size(), 6u);
    for (const auto fault :
         {GridProvider::Fault::Null, GridProvider::Fault::Layout, GridProvider::Fault::Topology, GridProvider::Fault::Count}) {
        fixture.provider.fault = fault;
        EXPECT_THROW(
            static_cast<void>(Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider)), invalid_args
        );
    }
    fixture.image->size.width = 1;
    const auto calls = fixture.provider.calls;
    EXPECT_THROW(static_cast<void>(Submit::upload_tile_grid(prepared, fixture.image, fixture.material, fixture.provider)), invalid_args);
    EXPECT_EQ(fixture.provider.calls, calls);
}

TEST(tile_grid, invalid_view) {
    GridFixture fixture;
    const auto grid = fixture.upload();
    auto view = fixture.full_view();
    Render::DrawStyle2D style;
    style.model_matrix[3][0] = 1;
    EXPECT_THROW(static_cast<void>(Submit::resolve_tile_grid(grid, view, style, {})), invalid_args);
    style = {};
    style.scale = 2;
    EXPECT_THROW(static_cast<void>(Submit::resolve_tile_grid(grid, view, style, {})), invalid_args);
    style = {};
    style.parameters.emplace("image", Render::Parameters::ImageBinding{fixture.image, 0});
    EXPECT_THROW(static_cast<void>(Submit::resolve_tile_grid(grid, view, style, {})), invalid_args);
    Submit::Context2D manual;
    manual.image.reset();
    EXPECT_EQ(Submit::resolve_tile_grid(grid, view, style, manual).size(), 6u);
    view.visible = {50, 0, 51, 24};
    view.origin.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(static_cast<void>(Submit::resolve_tile_grid(grid, view, {}, {})), invalid_args);
    view = fixture.full_view();
    Submit::Context2D bad_matrix;
    bad_matrix.pass.view[0][0] = std::numeric_limits<float>::infinity();
    EXPECT_THROW(static_cast<void>(Submit::resolve_tile_grid(grid, view, {}, bad_matrix)), invalid_args);
}
