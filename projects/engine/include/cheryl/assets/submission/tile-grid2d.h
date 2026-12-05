#pragma once

#include <cheryl/export.h>

#include <assets/definitions/grid.h>
#include <assets/submission/draw2d.h>
#include <assets/types/primitives/vertex.h>
#include <cheryl/maps/tilemap.h>

#include <vec2.hpp>
#include <vec4.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace CE::Rendering::Resources {
    struct Provider;
}

namespace CE::Rendering::Submission {
    inline constexpr std::size_t tile_grid_max_cells_per_chunk =
        65536; ///< Maximum configured chunk area; bounds each upload to six times this many vertices.

    /** One display cell, independent of terrain identities, world storage and simulation. */
    struct TileGridCell {
        std::optional<CE::Assets::Grids::CellIndex>
            source; ///< Row-major atlas source; nullopt emits no geometry, while zero selects the first source cell.
        glm::vec4 tint{
            1.0f
        }; ///< Finite RGBA vertex multiplier, interpreted by the caller's colored-image shader without clamping/premultiplication.
    };

    /** Fixed finite display layout; cells are anchored at their top-left, with no sprite overhang. */
    struct TileGridLayout {
        CE::Tilemaps::Extent extent;                ///< Nonzero display dimensions, independent of the source atlas grid.
        CE::Tilemaps::CellSize cell_size{1.0, 1.0}; ///< Finite positive world units per display cell, baked into prepared geometry.
        CE::Tilemaps::Extent chunk_extent{32, 32};  ///< Nonzero chunk dimensions; area must not exceed tile_grid_max_cells_per_chunk.
    };

    /** Caller-owned placement/culling values, borrowed only during CPU resolution. */
    struct TileGridView {
        glm::dvec2 origin{}; ///< World top-left in X-right/Y-up units; must remain representable as finite floats.
        CE::Tilemaps::LocalRect
            visible; ///< Half-open grid-local X-right/Y-down rectangle; culls whole chunks and does not clip their boundary cells.
    };

    class PreparedTileGrid2D;
    class TileGrid2D;

    [[nodiscard]] CE_API PreparedTileGrid2D prepare_tile_grid(
        const TileGridLayout& layout,
        const CE::Assets::Grids::Definition& atlas,
        CE::Rendering::Geometry::PixelSize image_size,
        std::span<const TileGridCell> cells
    );
    [[nodiscard]] CE_API TileGrid2D upload_tile_grid(
        const PreparedTileGrid2D& prepared,
        std::shared_ptr<const CE::Rendering::Resources::Image> image,
        std::shared_ptr<const CE::Rendering::Resources::Material> material,
        CE::Rendering::Resources::Provider& provider
    );
    [[nodiscard]] CE_API std::vector<DrawPacket2D>
    resolve_tile_grid(const TileGrid2D& grid, const TileGridView& view, const DrawStyle2D& style, const Context2D& context);

    /** Owned CPU geometry snapshot; copying owns independent vertices and no input span is retained.
     * Preparation can run without a graphics context. Synchronize mutation/assignment externally.
     * A moved-from snapshot has no chunks and must only be destroyed or assigned.
     */
    class CE_TYPE_API PreparedTileGrid2D final {
        struct Chunk {
            CE::Tilemaps::Point coordinate;
            CE::Tilemaps::CellRange cells;
            std::vector<CE::Rendering::Geometry::Vertex2DColor> vertices;
        };

        TileGridLayout layout_;
        CE::Rendering::Geometry::PixelSize image_size_;
        std::vector<Chunk> chunks_;
        std::size_t vertex_count_{};

        PreparedTileGrid2D() = default;
        friend CE_API PreparedTileGrid2D prepare_tile_grid(
            const TileGridLayout&,
            const CE::Assets::Grids::Definition&,
            CE::Rendering::Geometry::PixelSize,
            std::span<const TileGridCell>
        );
        friend CE_API TileGrid2D upload_tile_grid(
            const PreparedTileGrid2D&,
            std::shared_ptr<const CE::Rendering::Resources::Image>,
            std::shared_ptr<const CE::Rendering::Resources::Material>,
            CE::Rendering::Resources::Provider&
        );

    public:
        PreparedTileGrid2D(const PreparedTileGrid2D&) = default;
        PreparedTileGrid2D(PreparedTileGrid2D&&) noexcept = default;
        PreparedTileGrid2D& operator=(const PreparedTileGrid2D&) = default;
        PreparedTileGrid2D& operator=(PreparedTileGrid2D&&) noexcept = default;
        [[nodiscard]] TileGridLayout layout() const noexcept { return layout_; }
        [[nodiscard]] std::size_t chunk_count() const noexcept { return chunks_.size(); }
        [[nodiscard]] std::size_t vertex_count() const noexcept { return vertex_count_; }
    };

    /** One nonempty uploaded display chunk; coordinate is an index in the chunk grid. */
    struct TileGridChunk2D {
        CE::Tilemaps::Point coordinate; ///< Zero-based chunk column/row, not a display-cell or simulation coordinate.
        CE::Tilemaps::CellRange cells;  ///< Half-open display-cell bounds, clipped at the display's right/bottom edges.
        std::shared_ptr<const CE::Rendering::Geometry::Buffer2D>
            geometry; ///< Retained immutable colored triangle upload, with at most six vertices per configured chunk cell.
    };

    /** Retained immutable display generation; copying shares resource handles and copies chunk metadata.
     * Retention does not keep the native graphics domain alive. Rebuild/upload another generation
     * to change cells; existing packets remain valid in their original live domain. This is
     * display partitioning, with no world loading, subdivision or simulation ownership.
     * Synchronize assignment/publication externally. A moved-from value is only assignable/destructible.
     */
    class CE_TYPE_API TileGrid2D final {
        TileGridLayout layout_;
        std::shared_ptr<const CE::Rendering::Resources::Image> image_;
        std::shared_ptr<const CE::Rendering::Resources::Material> material_;
        std::vector<TileGridChunk2D> chunks_;

        TileGrid2D() = default;
        friend CE_API TileGrid2D upload_tile_grid(
            const PreparedTileGrid2D&,
            std::shared_ptr<const CE::Rendering::Resources::Image>,
            std::shared_ptr<const CE::Rendering::Resources::Material>,
            CE::Rendering::Resources::Provider&
        );
        friend CE_API std::vector<DrawPacket2D> resolve_tile_grid(const TileGrid2D&, const TileGridView&, const DrawStyle2D&, const Context2D&);

    public:
        TileGrid2D(const TileGrid2D&) = default;
        TileGrid2D(TileGrid2D&&) noexcept = default;
        TileGrid2D& operator=(const TileGrid2D&) = default;
        TileGrid2D& operator=(TileGrid2D&&) noexcept = default;
        [[nodiscard]] TileGridLayout layout() const noexcept { return layout_; }
        [[nodiscard]] std::span<const TileGridChunk2D> chunks() const noexcept { return chunks_; }
    };
}

/**
 * @fn CE::Rendering::Submission::PreparedTileGrid2D CE::Rendering::Submission::prepare_tile_grid(const TileGridLayout& layout, const CE::Assets::Grids::Definition& atlas, CE::Rendering::Geometry::PixelSize image_size, std::span<const TileGridCell> cells)
 * @brief Copy row-major display cells into colored, independent-triangle chunk geometry on the CPU.
 * @param layout Fixed display geometry; finite float edges must remain distinct for every emitted cell.
 * @param atlas Nonzero source grid/frame wholly inside image_size, including origin and spacing.
 * @param image_size Nonzero dimensions used to normalize atlas UVs; top-left pixels become bottom-left UVs.
 * @param cells Exactly extent.columns*extent.rows row-major cells, borrowed for this call only.
 * @return Owned nonempty chunks in chunk row/column order; each chunk's cells are row/column ordered.
 * @throws CE::Exceptions::invalid_args For invalid sizes, atlas/source indices, nonfinite tints or unrepresentable geometry.
 * Null sources emit nothing; atlas cell zero is valid. Allocation failure propagates without changing inputs.
 * No upload, callback, clock mutation or frame publication occurs. Separate generations support ordered display layers.
 */

/**
 * @fn CE::Rendering::Submission::TileGrid2D CE::Rendering::Submission::upload_tile_grid(const PreparedTileGrid2D& prepared, std::shared_ptr<const CE::Rendering::Resources::Image> image, std::shared_ptr<const CE::Rendering::Resources::Material> material, CE::Rendering::Resources::Provider& provider)
 * @brief Upload one immutable colored triangle buffer per nonempty prepared chunk.
 * @param prepared Stable CPU snapshot, preserved for retry/reuse.
 * @param image Retained atlas matching the prepared image dimensions exactly.
 * @param material Retained Position3UV2Color4/Triangles material; Builtin2D::TexturedWorldColor provides projection/view/model/scale/alpha and UV/RGBA multiplication.
 * @param provider Live upload owner; its native thread/current-context and resource-domain rules apply.
 * @return Complete retained generation; empty displays perform no geometry uploads.
 * @throws CE::Exceptions::invalid_args For null/mismatched resources, incompatible pipeline or malformed provider geometry.
 * Backend/allocation failures return no generation. Earlier temporary uploads are released through their backend's retirement rules; no frame or cache is published.
 */

/**
 * @fn std::vector<CE::Rendering::DrawPacket2D> CE::Rendering::Submission::resolve_tile_grid(const TileGrid2D& grid, const TileGridView& view, const DrawStyle2D& style, const Context2D& context)
 * @brief Resolve one packet per visible nonempty chunk, retaining existing uploads without native calls.
 * @param grid Stable retained display generation.
 * @param view Translation and grid-local bounds; use layout() with Tilemaps::pick_cell() for picking.
 * @param style Identity model and unit scale required; explicit material overrides the generation material. Alpha, custom parameters and clip follow ordinary draw resolution.
 * @param context Stable pass values; optional image insertion follows Context2D and rejects empty/duplicate keys.
 * @return Owned chunk-row/column-ordered packets, empty when exterior/zero-area; later PassWriter assigns authored order.
 * @throws CE::Exceptions::invalid_args For invalid view/transform, incompatible resources or ordinary packet validation failures.
 * Validate finite pass matrices and full translated display footprint even when culled. Whole intersecting chunks are submitted; apply style.clip when pixel clipping is required.
 * Allocation/validation failure publishes no vector and preserves inputs. Different layers must be resolved/added in caller-selected order.
 */

/** @fn CE::Rendering::Submission::TileGridLayout CE::Rendering::Submission::PreparedTileGrid2D::layout() const noexcept
 * @brief Copy the fixed display dimensions, cell size and chunk dimensions.
 */
/** @fn std::size_t CE::Rendering::Submission::PreparedTileGrid2D::chunk_count() const noexcept
 * @brief Count nonempty prepared chunks; empty chunks have no upload or draw.
 */
/** @fn std::size_t CE::Rendering::Submission::PreparedTileGrid2D::vertex_count() const noexcept
 * @brief Count six owned vertices per emitted display cell, across all chunks.
 */
/** @fn CE::Rendering::Submission::TileGridLayout CE::Rendering::Submission::TileGrid2D::layout() const noexcept
 * @brief Copy the fixed layout for culling, picking and chunk-to-cell coordinate queries.
 */
/** @fn std::span<const CE::Rendering::Submission::TileGridChunk2D> CE::Rendering::Submission::TileGrid2D::chunks() const noexcept
 * @brief Borrow immutable nonempty chunk metadata for this generation's lifetime, until assignment/move/destruction.
 * Copy resource handles when they need to outlive the borrowed view.
 */
