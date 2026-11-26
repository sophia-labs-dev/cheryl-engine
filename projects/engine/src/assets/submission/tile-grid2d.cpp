#include <assets/submission/tile-grid2d.h>

#include <assets/resources/resource-provider.h>
#include <internals/exceptions.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace CE::Rendering::Submission {
    namespace {
        float finite_float(const double value) {
            const auto limit = static_cast<double>(std::numeric_limits<float>::max());
            if (!std::isfinite(value) || value < -limit || value > limit)
                throw Exceptions::invalid_args(CE_HERE, "Tile grid coordinates must remain finite floats");
            return static_cast<float>(value);
        }

        void validate_axis(
            const std::uint32_t origin,
            const std::uint32_t frame,
            const std::uint32_t spacing,
            const std::size_t count,
            const std::uint32_t limit
        ) {
            if (origin > limit || frame > limit - origin ||
                count - 1 > (limit - origin - frame) / (static_cast<std::uint64_t>(frame) + spacing))
                throw Exceptions::invalid_args(CE_HERE, "Tile grid source atlas exceeds its image");
        }

        void validate_matrix(const glm::mat4& matrix) {
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    if (!std::isfinite(matrix[column][row]))
                        throw Exceptions::invalid_args(CE_HERE, "Tile grid pass matrices must be finite");
        }

        bool intersects(const CE::Tilemaps::CellRange a, const CE::Tilemaps::CellRange b) {
            return a.first_column < b.end_column && a.end_column > b.first_column && a.first_row < b.end_row && a.end_row > b.first_row;
        }

        void append_cell(
            std::vector<Geometry::Vertex2DColor>& vertices,
            const TileGridLayout& layout,
            const CE::Assets::Grids::Definition& atlas,
            const Geometry::PixelSize image_size,
            const std::uint32_t column,
            const std::uint32_t row,
            const TileGridCell& cell
        ) {
            const auto rect = atlas.cell_rect(*cell.source);
            const auto left = finite_float(static_cast<double>(column) * layout.cell_size.width);
            const auto right = finite_float((static_cast<double>(column) + 1) * layout.cell_size.width);
            const auto top = finite_float(-static_cast<double>(row) * layout.cell_size.height);
            const auto bottom = finite_float(-(static_cast<double>(row) + 1) * layout.cell_size.height);
            if (left >= right || bottom >= top)
                throw Exceptions::invalid_args(CE_HERE, "Tile grid cell edges collapse at float precision");
            const auto u0 = static_cast<float>(static_cast<double>(rect.x) / image_size.width);
            const auto u1 = static_cast<float>((static_cast<double>(rect.x) + rect.width) / image_size.width);
            const auto v0 = static_cast<float>(1.0 - static_cast<double>(rect.y) / image_size.height);
            const auto v1 = static_cast<float>(1.0 - (static_cast<double>(rect.y) + rect.height) / image_size.height);
            if (u0 >= u1 || v1 >= v0)
                throw Exceptions::invalid_args(CE_HERE, "Tile grid source UV edges collapse at float precision");
            const auto vertex = [&](const float x, const float y, const float u, const float v) {
                return Geometry::Vertex2DColor{x, y, 0, u, v, cell.tint.r, cell.tint.g, cell.tint.b, cell.tint.a};
            };
            const auto tl = vertex(left, top, u0, v0);
            const auto bl = vertex(left, bottom, u0, v1);
            const auto br = vertex(right, bottom, u1, v1);
            const auto tr = vertex(right, top, u1, v0);
            vertices.insert(vertices.end(), {tl, bl, br, tl, br, tr});
        }
    }

    PreparedTileGrid2D prepare_tile_grid(
        const TileGridLayout& layout,
        const CE::Assets::Grids::Definition& atlas,
        const Geometry::PixelSize image_size,
        const std::span<const TileGridCell> cells
    ) {
        static_cast<void>(CE::Tilemaps::visible_cells(layout.extent, layout.cell_size, {}));
        if (layout.chunk_extent.columns == 0 || layout.chunk_extent.rows == 0 ||
            static_cast<std::uint64_t>(layout.chunk_extent.columns) * layout.chunk_extent.rows > tile_grid_max_cells_per_chunk)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid chunk dimensions are empty or exceed the bounded chunk area");
        if (layout.extent.columns > std::numeric_limits<std::size_t>::max() / layout.extent.rows ||
            cells.size() != static_cast<std::size_t>(layout.extent.columns) * layout.extent.rows ||
            cells.size() > std::numeric_limits<std::size_t>::max() / Geometry::vertices_per_quad)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid cell count does not match its extent or exceeds storage limits");
        static_cast<void>(finite_float(static_cast<double>(layout.extent.columns) * layout.cell_size.width));
        static_cast<void>(finite_float(static_cast<double>(layout.extent.rows) * layout.cell_size.height));
        if (atlas.rows == 0 || atlas.columns == 0 || atlas.frame.width == 0 || atlas.frame.height == 0 || image_size.width == 0 ||
            image_size.height == 0 || atlas.columns > std::numeric_limits<std::size_t>::max() / atlas.rows)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid source atlas dimensions are invalid");
        validate_axis(atlas.origin.x, atlas.frame.width, atlas.spacing.x, atlas.columns, image_size.width);
        validate_axis(atlas.origin.y, atlas.frame.height, atlas.spacing.y, atlas.rows, image_size.height);
        const auto source_count = atlas.cell_count();
        for (const auto& cell : cells) {
            if (cell.source && *cell.source >= source_count)
                throw Exceptions::invalid_args(CE_HERE, "Tile grid cell selects a source outside the atlas");
            for (int component = 0; component < 4; ++component)
                if (!std::isfinite(cell.tint[component]))
                    throw Exceptions::invalid_args(CE_HERE, "Tile grid cell tint must be finite");
        }

        PreparedTileGrid2D result;
        result.layout_ = layout;
        result.image_size_ = image_size;
        for (std::uint32_t first_row = 0; first_row < layout.extent.rows;) {
            const auto end_row = first_row + std::min(layout.chunk_extent.rows, layout.extent.rows - first_row);
            for (std::uint32_t first_column = 0; first_column < layout.extent.columns;) {
                const auto end_column = first_column + std::min(layout.chunk_extent.columns, layout.extent.columns - first_column);
                PreparedTileGrid2D::Chunk chunk{
                    {first_column / layout.chunk_extent.columns, first_row / layout.chunk_extent.rows},
                    {first_column, end_column, first_row, end_row},
                    {}
                };
                for (auto row = first_row; row < end_row; ++row)
                    for (auto column = first_column; column < end_column; ++column) {
                        const auto& cell = cells[static_cast<std::size_t>(row) * layout.extent.columns + column];
                        if (cell.source)
                            append_cell(chunk.vertices, layout, atlas, image_size, column, row, cell);
                    }
                if (!chunk.vertices.empty()) {
                    result.vertex_count_ += chunk.vertices.size();
                    result.chunks_.push_back(std::move(chunk));
                }
                first_column = end_column;
            }
            first_row = end_row;
        }
        return result;
    }

    TileGrid2D upload_tile_grid(
        const PreparedTileGrid2D& prepared,
        std::shared_ptr<const Resources::Image> image,
        std::shared_ptr<const Resources::Material> material,
        Resources::Provider& provider
    ) {
        if (!image || !material)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid upload requires an atlas image and material");
        const auto size = image->pixel_size();
        if (size.width != prepared.image_size_.width || size.height != prepared.image_size_.height)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid image dimensions differ from the prepared atlas");
        const auto& pipeline = material->definition().pipeline->definition();
        if (pipeline.vertex_layout != Geometry::Layout2D::Position3UV2Color4 || pipeline.topology != Geometry::Topology::Triangles)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid material requires colored triangle geometry");

        TileGrid2D result;
        result.layout_ = prepared.layout_;
        result.image_ = std::move(image);
        result.material_ = std::move(material);
        result.chunks_.reserve(prepared.chunks_.size());
        for (const auto& chunk : prepared.chunks_) {
            auto geometry =
                provider.upload_geometry(std::span<const Geometry::Vertex2DColor>{chunk.vertices}, Geometry::Topology::Triangles);
            if (!geometry || geometry->vertex_layout() != Geometry::Layout2D::Position3UV2Color4 ||
                geometry->topology() != Geometry::Topology::Triangles || geometry->vertex_count() != chunk.vertices.size())
                throw Exceptions::invalid_args(CE_HERE, "Tile grid provider returned incompatible chunk geometry");
            result.chunks_.push_back({chunk.coordinate, chunk.cells, std::move(geometry)});
        }
        return result;
    }

    std::vector<DrawPacket2D>
    resolve_tile_grid(const TileGrid2D& grid, const TileGridView& view, const DrawStyle2D& style, const Context2D& context) {
        if (!grid.image_ || !grid.material_ || style.model_matrix != glm::mat4{1.0f} || style.scale != 1.0f)
            throw Exceptions::invalid_args(CE_HERE, "Tile grid resolution requires a live generation, identity model and unit scale");
        validate_matrix(context.pass.projection);
        validate_matrix(context.pass.view);
        if (style.clip)
            validate_clip_region(*style.clip);
        const auto range = CE::Tilemaps::visible_cells(grid.layout_.extent, grid.layout_.cell_size, view.visible);
        auto placed = style;
        placed.model_matrix[3][0] = finite_float(view.origin.x);
        placed.model_matrix[3][1] = finite_float(view.origin.y);
        const auto right = finite_float(static_cast<double>(grid.layout_.extent.columns) * grid.layout_.cell_size.width);
        const auto bottom = finite_float(-static_cast<double>(grid.layout_.extent.rows) * grid.layout_.cell_size.height);
        if (!std::isfinite(right + placed.model_matrix[3][0]) || !std::isfinite(bottom + placed.model_matrix[3][1]))
            throw Exceptions::invalid_args(CE_HERE, "Tile grid translated footprint exceeds finite float coordinates");
        if (!placed.material)
            placed.material = grid.material_;
        if (context.image) {
            if (context.image->key.empty() || placed.parameters.contains(context.image->key))
                throw Exceptions::invalid_args(CE_HERE, "Tile grid automatic image key must be nonempty and absent from draw parameters");
            placed.parameters.emplace(context.image->key, Parameters::ImageBinding{grid.image_, context.image->unit});
        }

        std::vector<DrawPacket2D> packets;
        if (range.empty())
            return packets;
        for (const auto& chunk : grid.chunks_)
            if (intersects(chunk.cells, range))
                packets.push_back(resolve_draw_packet(
                    chunk.geometry, 0, chunk.geometry->vertex_count(), placed, context.pass, context.parameters, context.constraints
                ));
        return packets;
    }
}
