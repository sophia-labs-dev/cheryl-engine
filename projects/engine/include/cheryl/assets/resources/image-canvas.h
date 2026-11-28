#pragma once

#include <cheryl/assets/resources/decoded-image.h>
#include <cheryl/math/spatial.h>
#include <cheryl/text/font-rasterizer.h>
#include <memory>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace CE::Assets::Images {

    using CanvasColor = std::array<unsigned char, 4>;

    // Shared CPU glyph cache over supplied rasterizer handles. Copies share immutable
    // glyphs; cache access is synchronized, so independent canvases may share it.
    class CanvasFonts {
        struct Glyph;
        struct State;
        std::shared_ptr<State> state_;
        friend class ImageCanvas;
        [[nodiscard]] std::shared_ptr<const Glyph> glyph(unsigned char character, unsigned height, bool italic) const;
    public:
        CanvasFonts() = default;
        CE_API CanvasFonts(CE::Text::FontRasterizer regular, CE::Text::FontRasterizer italic);
        [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(state_); }
    };

    // CPU straight-alpha image composition in caller units, X-right/Y-down. No
    // provider, file I/O or font discovery occurs. Mutating one canvas requires a
    // serialized owner. Text deliberately maps each byte directly to a character;
    // shaping and UTF-8 decoding are separate APIs. Width/height must be 1..4096,
    // supersampling 1..3 and bounds finite with positive extent. Nonempty painted
    // text requires fonts; geometry/image composition works without them.
    // Bounds must produce positive finite scales and finite pixel origins. Used
    // geometry, widths and transforms must be finite; unsupported intermediate
    // ranges throw invalid_argument. Offscreen pixel bounds are clipped before
    // narrowing. A drawing failure may leave preceding primitives/pixels painted.
    class ImageCanvas {
        CE::Assets::Images::Decoded pixels_;
        CE::Math::Bounds2D bounds_;
        std::uint32_t width_, height_, samples_;
        double scale_x_, scale_y_;
    protected:
        // Adapters may lazily supply their application-selected cache on first text use.
        mutable CanvasFonts fonts_;
    private:
        void blend(int x, int y, CanvasColor color);
        void stroke(std::span<const CE::Math::Point2D> points, CanvasColor color, double first_width, double last_width, bool closed);
    public:
        CE_API ImageCanvas(
            std::uint32_t width,
            std::uint32_t height,
            CE::Math::Bounds2D bounds,
            CanvasColor background,
            unsigned supersample = 2,
            CanvasFonts fonts = {}
        );
        [[nodiscard]] CE::Math::Bounds2D world_bounds() const noexcept { return bounds_; }
        [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
        [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
        CE_API void raster(const CE::Assets::Images::Decoded& image);
        // Nearest-sampled pixel sprites with straight-alpha compositing. Source
        // bounds are pixel edges; destination bounds are canvas coordinates.
        CE_API void image(
            const CE::Assets::Images::Decoded& image,
            CE::Math::Bounds2D destination,
            CE::Math::Bounds2D source,
            CanvasColor tint = {255, 255, 255, 255}
        );
        // Oriented source art fitted to a parallelogram in TL, TR, BR, BL order.
        CE_API void image(
            const CE::Assets::Images::Decoded& image,
            std::span<const CE::Math::Point2D> destination,
            CE::Math::Bounds2D source,
            CanvasColor tint = {255, 255, 255, 255}
        );
        // Repeat a source patch in canvas coordinates, clipped to a real footprint.
        CE_API void pattern(
            std::span<const CE::Math::Point2D> polygon,
            const CE::Assets::Images::Decoded& image,
            CE::Math::Bounds2D source,
            double tile_width,
            double tile_height,
            CanvasColor tint = {255, 255, 255, 255}
        );
        CE_API void
        polygon(std::span<const CE::Math::Point2D> points, CanvasColor fill, CanvasColor stroke = {0, 0, 0, 0}, double stroke_width = 0);
        // Fill persisted polygon fragments as one coverage union. Translucent
        // paint blends once at overlaps/shared cuts; no internal edges are drawn.
        CE_API void polygon_union(std::span<const std::vector<CE::Math::Point2D>> parts, CanvasColor fill);
        CE_API void path(std::span<const CE::Math::Point2D> points, CanvasColor color, double width, bool closed = false);
        CE_API void tapered_path(std::span<const CE::Math::Point2D> points, CanvasColor color, double first_width, double last_width);
        CE_API void line(CE::Math::Point2D first, CE::Math::Point2D last, CanvasColor color, double width);
        CE_API void
        circle(CE::Math::Point2D centre, double radius, CanvasColor fill, CanvasColor stroke = {0, 0, 0, 0}, double stroke_width = 0);
        CE_API void rectangle(CE::Math::Bounds2D bounds, CanvasColor fill);
        CE_API void text(
            CE::Math::Point2D position,
            std::string_view value,
            double height,
            CanvasColor color,
            bool centered = true,
            bool italic = false
        );
        // Centered lettering with caller-selected fonts. Angle is clockwise in radians;
        // tracking is the extra canvas-unit spacing between characters.
        CE_API void label(
            CE::Math::Point2D position,
            std::string_view value,
            double height,
            CanvasColor color,
            double angle = 0,
            double tracking = 0,
            CanvasColor halo = {0, 0, 0, 0},
            bool italic = false
        );
        [[nodiscard]] CE_API double text_width(std::string_view value, double height, bool italic = false) const;
        [[nodiscard]] CE_API CE::Assets::Images::Decoded finish() const&;
        // A finished temporary can hand its full-resolution pixels to the caller.
        [[nodiscard]] CE_API CE::Assets::Images::Decoded finish() &&;
    };

}
