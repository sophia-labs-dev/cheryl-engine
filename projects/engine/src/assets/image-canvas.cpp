#include <assets/resources/image-canvas.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

namespace CE::Assets::Images {

    struct CanvasFonts::Glyph {
        int left = 0, top = 0, width = 0, height = 0, advance = 0;
        std::vector<unsigned char> coverage;
    };
    struct CanvasFonts::State {
        CE::Text::FontRasterizer regular, italic;
        std::mutex mutex;
        std::map<std::tuple<bool, unsigned, unsigned char>, std::shared_ptr<const Glyph>> glyphs;
    };

    CanvasFonts::CanvasFonts(CE::Text::FontRasterizer regular, CE::Text::FontRasterizer italic)
    : state_(std::make_shared<State>()) {
        if (!regular || !italic)
            throw std::invalid_argument("Canvas fonts require regular and italic rasterizers");
        state_->regular = std::move(regular);
        state_->italic = std::move(italic);
    }

    std::shared_ptr<const CanvasFonts::Glyph> CanvasFonts::glyph(unsigned char character, unsigned height, bool italic) const {
        if (!state_)
            throw std::runtime_error("Image canvas text requires supplied fonts");
        const std::lock_guard lock(state_->mutex);
        const auto key = std::tuple{italic, height, character};
        if (const auto found = state_->glyphs.find(key); found != state_->glyphs.end())
            return found->second;
        const auto& rasterizer = italic ? state_->italic : state_->regular;
        auto bitmap = rasterizer.rasterize(character, {height, CE::Text::FontSizing::Pixels});
        if (!bitmap || bitmap->format != CE::Text::FontBitmapFormat::Alpha)
            throw std::runtime_error("Cannot rasterize canvas label");
        if (bitmap->width > static_cast<unsigned>(std::numeric_limits<int>::max()) ||
            bitmap->height > static_cast<unsigned>(std::numeric_limits<int>::max()) || !std::isfinite(bitmap->advance) ||
            bitmap->advance < std::numeric_limits<int>::min() || static_cast<double>(bitmap->advance) > std::numeric_limits<int>::max() ||
            (bitmap->width && bitmap->height > std::numeric_limits<std::size_t>::max() / bitmap->width) ||
            bitmap->pixels.size() != static_cast<std::size_t>(bitmap->width) * bitmap->height)
            throw std::invalid_argument("Canvas glyph metrics exceed supported numeric range");
        auto result = std::make_shared<const Glyph>(Glyph{
            bitmap->left, bitmap->top, static_cast<int>(bitmap->width), static_cast<int>(bitmap->height), static_cast<int>(bitmap->advance),
            std::move(bitmap->pixels)
        });
        state_->glyphs.emplace(key, result);
        return result;
    }

    namespace {
        double checked(double value) {
            if (!std::isfinite(value))
                throw std::invalid_argument("Canvas geometry exceeds supported numeric range");
            return value;
        }
        int clip_pixel(double value, std::uint32_t extent) {
            if (std::isnan(value))
                throw std::invalid_argument("Canvas geometry has an undefined pixel bound");
            // Infinite offscreen bounds are safe to clip; never narrow first.
            return static_cast<int>(std::clamp(value, 0., static_cast<double>(extent)));
        }
        void valid_points(std::span<const CE::Math::Point2D> points) {
            for (const auto point : points) {
                checked(point.x);
                checked(point.y);
            }
        }
        unsigned font_pixels(double height, double scale) {
            if (!std::isfinite(height) || height <= 0)
                throw std::invalid_argument("Canvas label height must be positive and finite");
            return static_cast<unsigned>(std::clamp(std::round(height * scale), 1., 512.));
        }
    }

    ImageCanvas::ImageCanvas(
        std::uint32_t width,
        std::uint32_t height,
        CE::Math::Bounds2D bounds,
        CanvasColor background,
        unsigned supersample,
        CanvasFonts fonts
    )
    : bounds_(bounds), width_(width), height_(height), samples_(supersample), fonts_(std::move(fonts)) {
        if (!width || !height || width > 4096 || height > 4096 || !supersample || supersample > 3 || !std::isfinite(bounds.min_x) ||
            !std::isfinite(bounds.min_y) || !std::isfinite(bounds.max_x) || !std::isfinite(bounds.max_y) || bounds.max_x <= bounds.min_x ||
            bounds.max_y <= bounds.min_y)
            throw std::invalid_argument("Invalid canvas dimensions or bounds");
        const auto extent_x = checked(bounds.max_x - bounds.min_x), extent_y = checked(bounds.max_y - bounds.min_y);
        scale_x_ = checked(static_cast<double>(width * samples_) / extent_x);
        scale_y_ = checked(static_cast<double>(height * samples_) / extent_y);
        if (scale_x_ <= 0 || scale_y_ <= 0)
            throw std::invalid_argument("Canvas scales must remain positive and representable");
        checked(scale_x_ + scale_y_);
        checked(bounds.min_x * scale_x_);
        checked(bounds.min_y * scale_y_);
        pixels_ = {
            {width * samples_, height * samples_},
            std::vector<unsigned char>(static_cast<std::size_t>(width) * height * samples_ * samples_ * 4)
        };
        for (std::size_t i = 0; i < pixels_.rgba.size(); i += 4)
            std::copy(background.begin(), background.end(), pixels_.rgba.begin() + i);
    }

    void ImageCanvas::blend(int x, int y, CanvasColor color) {
        if (!color[3] || x < 0 || y < 0 || x >= static_cast<int>(pixels_.size.width) || y >= static_cast<int>(pixels_.size.height))
            return;
        const auto offset = (static_cast<std::size_t>(y) * pixels_.size.width + x) * 4;
        if (color[3] == 255) {
            std::copy(color.begin(), color.end(), pixels_.rgba.begin() + offset);
            return;
        }
        const auto alpha = static_cast<unsigned>(color[3]);
        const auto destination_alpha = static_cast<unsigned>(pixels_.rgba[offset + 3]);
        if (destination_alpha == 255) {
            for (unsigned i = 0; i < 3; ++i)
                pixels_.rgba[offset + i] =
                    static_cast<unsigned char>((pixels_.rgba[offset + i] * (255 - alpha) + color[i] * alpha + 127) / 255);
            return;
        }
        const auto combined = alpha * 255 + destination_alpha * (255 - alpha);
        for (unsigned i = 0; i < 3; ++i) {
            const auto value = static_cast<unsigned>(color[i]) * alpha * 255 +
                               static_cast<unsigned>(pixels_.rgba[offset + i]) * destination_alpha * (255 - alpha);
            pixels_.rgba[offset + i] = static_cast<unsigned char>((value + combined / 2) / combined);
        }
        pixels_.rgba[offset + 3] = static_cast<unsigned char>((combined + 127) / 255);
    }

    void ImageCanvas::raster(const CE::Assets::Images::Decoded& image) {
        if (image.size.width != width_ || image.size.height != height_ ||
            image.rgba.size() != static_cast<std::size_t>(width_) * height_ * 4)
            throw std::invalid_argument("Canvas raster does not match the canvas");
        for (std::uint32_t y = 0; y < pixels_.size.height; ++y)
            for (std::uint32_t x = 0; x < pixels_.size.width; ++x) {
                const auto source = (static_cast<std::size_t>(y / samples_) * width_ + x / samples_) * 4;
                const auto target = (static_cast<std::size_t>(y) * pixels_.size.width + x) * 4;
                std::copy_n(image.rgba.begin() + source, 4, pixels_.rgba.begin() + target);
            }
    }

    namespace {
        void validate_patch(const CE::Assets::Images::Decoded& image, const CE::Math::Bounds2D& source) {
            if (!image.size.width || !image.size.height ||
                image.size.height > std::numeric_limits<std::size_t>::max() / 4 / image.size.width ||
                image.rgba.size() != static_cast<std::size_t>(image.size.width) * image.size.height * 4 || !std::isfinite(source.min_x) ||
                !std::isfinite(source.min_y) || !std::isfinite(source.max_x) || !std::isfinite(source.max_y) || source.min_x < 0 ||
                source.min_y < 0 || source.max_x > image.size.width || source.max_y > image.size.height || source.max_x <= source.min_x ||
                source.max_y <= source.min_y)
                throw std::invalid_argument("Invalid canvas sprite source patch");
        }
        CanvasColor sample_patch(
            const CE::Assets::Images::Decoded& image,
            const CE::Math::Bounds2D source,
            const double u,
            const double v,
            const CanvasColor tint
        ) {
            checked(u);
            checked(v);
            const auto x = static_cast<unsigned>(std::clamp(
                std::floor(source.min_x + u * (source.max_x - source.min_x)), std::floor(source.min_x), std::ceil(source.max_x) - 1
            ));
            const auto y = static_cast<unsigned>(std::clamp(
                std::floor(source.min_y + v * (source.max_y - source.min_y)), std::floor(source.min_y), std::ceil(source.max_y) - 1
            ));
            const auto offset = (static_cast<std::size_t>(y) * image.size.width + x) * 4;
            CanvasColor result;
            for (unsigned c = 0; c < 4; ++c)
                result[c] = static_cast<unsigned char>((image.rgba[offset + c] * tint[c] + 127) / 255);
            return result;
        }
    }

    void ImageCanvas::image(
        const CE::Assets::Images::Decoded& image,
        const CE::Math::Bounds2D destination,
        const CE::Math::Bounds2D source,
        const CanvasColor tint
    ) {
        validate_patch(image, source);
        if (!std::isfinite(destination.min_x) || !std::isfinite(destination.min_y) || !std::isfinite(destination.max_x) ||
            !std::isfinite(destination.max_y) || destination.max_x <= destination.min_x || destination.max_y <= destination.min_y)
            throw std::invalid_argument("Invalid canvas sprite destination");
        checked(destination.max_x - destination.min_x);
        checked(destination.max_y - destination.min_y);
        const auto left = clip_pixel(std::ceil((destination.min_x - bounds_.min_x) * scale_x_ - .5), pixels_.size.width);
        const auto right = clip_pixel(std::ceil((destination.max_x - bounds_.min_x) * scale_x_ - .5), pixels_.size.width);
        const auto top = clip_pixel(std::ceil((destination.min_y - bounds_.min_y) * scale_y_ - .5), pixels_.size.height);
        const auto bottom = clip_pixel(std::ceil((destination.max_y - bounds_.min_y) * scale_y_ - .5), pixels_.size.height);
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x) {
                const auto u = (bounds_.min_x + (x + .5) / scale_x_ - destination.min_x) / (destination.max_x - destination.min_x);
                const auto v = (bounds_.min_y + (y + .5) / scale_y_ - destination.min_y) / (destination.max_y - destination.min_y);
                blend(x, y, sample_patch(image, source, u, v, tint));
            }
    }

    void ImageCanvas::pattern(
        std::span<const CE::Math::Point2D> polygon,
        const CE::Assets::Images::Decoded& image,
        const CE::Math::Bounds2D source,
        const double tile_width,
        const double tile_height,
        const CanvasColor tint
    ) {
        validate_patch(image, source);
        if (!std::isfinite(tile_width) || !std::isfinite(tile_height) || tile_width <= 0 || tile_height <= 0)
            throw std::invalid_argument("Canvas texture repeat must be positive and finite");
        if (polygon.size() < 3 || !tint[3])
            return;
        valid_points(polygon);
        auto first = polygon.front().y, last = first;
        for (const auto p : polygon) {
            first = std::min(first, p.y);
            last = std::max(last, p.y);
        }
        const auto top = clip_pixel(std::ceil((first - bounds_.min_y) * scale_y_ - .5), pixels_.size.height);
        const auto bottom = clip_pixel(std::ceil((last - bounds_.min_y) * scale_y_ - .5), pixels_.size.height);
        std::vector<double> cuts;
        for (int y = top; y < bottom; ++y) {
            const auto scan = checked(bounds_.min_y + (y + .5) / scale_y_);
            cuts.clear();
            for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
                const auto a = polygon[j], b = polygon[i];
                if ((a.y > scan) != (b.y > scan))
                    cuts.push_back(checked((a.x + (scan - a.y) * (b.x - a.x) / (b.y - a.y) - bounds_.min_x) * scale_x_));
            }
            std::ranges::sort(cuts);
            const auto v = scan / tile_height - std::floor(scan / tile_height);
            for (std::size_t i = 1; i < cuts.size(); i += 2) {
                const auto left = clip_pixel(std::ceil(cuts[i - 1] - .5), pixels_.size.width);
                const auto right = clip_pixel(std::ceil(cuts[i] - .5), pixels_.size.width);
                for (int x = left; x < right; ++x) {
                    const auto world_x = bounds_.min_x + (x + .5) / scale_x_;
                    const auto u = world_x / tile_width - std::floor(world_x / tile_width);
                    blend(x, y, sample_patch(image, source, u, v, tint));
                }
            }
        }
    }

    void ImageCanvas::image(
        const CE::Assets::Images::Decoded& image,
        const std::span<const CE::Math::Point2D> destination,
        const CE::Math::Bounds2D source,
        const CanvasColor tint
    ) {
        validate_patch(image, source);
        if (destination.size() != 4 || std::ranges::any_of(destination, [](auto p) { return !std::isfinite(p.x) || !std::isfinite(p.y); }))
            throw std::invalid_argument("Canvas sprite requires four finite corners");
        const auto a = destination[0], b = destination[1], c = destination[2], d = destination[3];
        const auto ux = b.x - a.x, uy = b.y - a.y, vx = d.x - a.x, vy = d.y - a.y;
        const auto determinant = ux * vy - uy * vx;
        if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12 ||
            checked(std::hypot(c.x - (b.x + d.x - a.x), c.y - (b.y + d.y - a.y))) > 1e-7)
            throw std::invalid_argument("Canvas sprite destination must be a nonempty parallelogram");
        auto min_x = a.x, max_x = a.x, min_y = a.y, max_y = a.y;
        for (const auto p : destination) {
            min_x = std::min(min_x, p.x);
            max_x = std::max(max_x, p.x);
            min_y = std::min(min_y, p.y);
            max_y = std::max(max_y, p.y);
        }
        const auto low = [](double p, std::uint32_t extent) { return clip_pixel(std::floor(p), extent); };
        const auto high = [](double p, std::uint32_t extent) { return clip_pixel(std::ceil(p), extent); };
        const auto left = low((min_x - bounds_.min_x) * scale_x_, pixels_.size.width),
                   right = high((max_x - bounds_.min_x) * scale_x_, pixels_.size.width),
                   top = low((min_y - bounds_.min_y) * scale_y_, pixels_.size.height),
                   bottom = high((max_y - bounds_.min_y) * scale_y_, pixels_.size.height);
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x) {
                const auto dx = bounds_.min_x + (x + .5) / scale_x_ - a.x, dy = bounds_.min_y + (y + .5) / scale_y_ - a.y;
                const auto u = (dx * vy - dy * vx) / determinant, v = (ux * dy - uy * dx) / determinant;
                checked(u);
                checked(v);
                if (u >= 0 && u < 1 && v >= 0 && v < 1)
                    blend(x, y, sample_patch(image, source, u, v, tint));
            }
    }

    void ImageCanvas::rectangle(CE::Math::Bounds2D bounds, CanvasColor fill) {
        const std::array points{
            CE::Math::Point2D{bounds.min_x, bounds.min_y}, CE::Math::Point2D{bounds.max_x, bounds.min_y},
            CE::Math::Point2D{bounds.max_x, bounds.max_y}, CE::Math::Point2D{bounds.min_x, bounds.max_y}
        };
        polygon(points, fill);
    }

    void ImageCanvas::polygon(std::span<const CE::Math::Point2D> points, CanvasColor fill, CanvasColor stroke, double stroke_width) {
        if (points.size() < 3)
            return;
        valid_points(points);
        checked(stroke_width);
        if (fill[3]) {
            auto first = points.front().y, last = first;
            for (auto p : points) {
                first = std::min(first, p.y);
                last = std::max(last, p.y);
            }
            const auto top = clip_pixel(std::floor((first - bounds_.min_y) * scale_y_), pixels_.size.height);
            const auto bottom = clip_pixel(std::ceil((last - bounds_.min_y) * scale_y_), pixels_.size.height);
            std::vector<double> cuts;
            cuts.reserve(points.size());
            for (int y = top; y < bottom; ++y) {
                const auto scan = checked(bounds_.min_y + (y + .5) / scale_y_);
                cuts.clear();
                for (std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
                    const auto a = points[i], b = points[j];
                    if ((a.y > scan) != (b.y > scan))
                        cuts.push_back(checked((a.x + (scan - a.y) * (b.x - a.x) / (b.y - a.y) - bounds_.min_x) * scale_x_));
                }
                std::sort(cuts.begin(), cuts.end());
                for (std::size_t i = 1; i < cuts.size(); i += 2)
                    for (int x = clip_pixel(std::ceil(cuts[i - 1] - .5), pixels_.size.width);
                         x < clip_pixel(std::ceil(cuts[i] - .5), pixels_.size.width); ++x)
                        blend(x, y, fill);
            }
        }
        if (stroke[3] && stroke_width > 0)
            path(points, stroke, stroke_width, true);
    }

    void ImageCanvas::polygon_union(std::span<const std::vector<CE::Math::Point2D>> parts, CanvasColor fill) {
        if (!fill[3] || parts.empty())
            return;
        struct Part {
            const std::vector<CE::Math::Point2D>* points;
            double first, last;
        };
        std::vector<Part> shapes;
        auto first = std::numeric_limits<double>::infinity(), last = -first;
        std::size_t maximum_vertices = 0;
        for (const auto& points : parts) {
            if (points.size() < 3)
                continue;
            auto low = points.front().y, high = low;
            for (const auto p : points) {
                if (!std::isfinite(p.x) || !std::isfinite(p.y))
                    throw std::invalid_argument("Polygon union contains a nonfinite point");
                low = std::min(low, p.y);
                high = std::max(high, p.y);
            }
            if (high <= bounds_.min_y || low >= bounds_.max_y)
                continue;
            shapes.push_back({&points, low, high});
            first = std::min(first, low);
            last = std::max(last, high);
            maximum_vertices = std::max(maximum_vertices, points.size());
        }
        if (shapes.empty())
            return;
        const auto origin_x = bounds_.min_x * scale_x_, origin_y = bounds_.min_y * scale_y_;
        const auto clip = clip_pixel;
        const auto top = clip(std::floor(first * scale_y_ - origin_y), pixels_.size.height);
        const auto bottom = clip(std::ceil(last * scale_y_ - origin_y), pixels_.size.height);
        std::vector<double> cuts;
        cuts.reserve(maximum_vertices);
        std::vector<std::pair<int, int>> intervals;
        intervals.reserve(shapes.size() * 2);
        for (int y = top; y < bottom; ++y) {
            const auto scan = checked((origin_y + y + .5) / scale_y_);
            intervals.clear();
            for (const auto& shape : shapes) {
                if (scan < shape.first || scan >= shape.last)
                    continue;
                cuts.clear();
                const auto& points = *shape.points;
                for (std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
                    auto a = points[i], b = points[j];
                    if ((a.y > scan) == (b.y > scan))
                        continue;
                    // A shared edge uses the same arithmetic in either winding.
                    // This avoids a half-pixel gap between decomposed diagonals.
                    if (a.y > b.y)
                        std::swap(a, b);
                    cuts.push_back(checked((a.x + (scan - a.y) * (b.x - a.x) / (b.y - a.y)) * scale_x_));
                }
                std::sort(cuts.begin(), cuts.end());
                for (std::size_t i = 1; i < cuts.size(); i += 2) {
                    const auto left = clip(std::ceil(cuts[i - 1] - origin_x - .5), pixels_.size.width);
                    const auto right = clip(std::ceil(cuts[i] - origin_x - .5), pixels_.size.width);
                    if (right > left)
                        intervals.emplace_back(left, right);
                }
            }
            std::sort(intervals.begin(), intervals.end());
            int left = 0, right = 0;
            for (const auto [start, end] : intervals) {
                if (start > right) {
                    for (int x = left; x < right; ++x)
                        blend(x, y, fill);
                    left = start;
                    right = end;
                } else
                    right = std::max(right, end);
            }
            for (int x = left; x < right; ++x)
                blend(x, y, fill);
        }
    }

    void ImageCanvas::line(CE::Math::Point2D first, CE::Math::Point2D last, CanvasColor color, double width) {
        if (!color[3])
            return;
        valid_points(std::array{first, last});
        checked(width);
        if (width <= 0)
            return;
        // Evaluate coverage in one world-aligned pixel frame. Subtracting the
        // viewport before measuring a half-pixel brush can change boundary hits
        // through cancellation, producing seams in otherwise identical crops.
        const auto origin_x = bounds_.min_x * scale_x_, origin_y = bounds_.min_y * scale_y_;
        const auto ax = checked(first.x * scale_x_), ay = checked(first.y * scale_y_);
        const auto bx = checked(last.x * scale_x_), by = checked(last.y * scale_y_);
        const auto radius = checked(std::max(.5, width * (scale_x_ + scale_y_) * .25));
        checked(radius * radius);
        const auto vx = checked(bx - ax), vy = checked(by - ay), length = checked(vx * vx + vy * vy);
        const int left = clip_pixel(std::floor(std::min(ax, bx) - origin_x - radius), pixels_.size.width),
                  right = clip_pixel(std::ceil(std::max(ax, bx) - origin_x + radius), pixels_.size.width),
                  top = clip_pixel(std::floor(std::min(ay, by) - origin_y - radius), pixels_.size.height),
                  bottom = clip_pixel(std::ceil(std::max(ay, by) - origin_y + radius), pixels_.size.height);
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x) {
                const auto px = origin_x + x + .5, py = origin_y + y + .5;
                const auto t = length ? std::clamp(checked(((px - ax) * vx + (py - ay) * vy) / length), 0., 1.) : 0.;
                const auto dx = px - ax - t * vx, dy = py - ay - t * vy;
                if (dx * dx + dy * dy <= radius * radius)
                    blend(x, y, color);
            }
    }

    void ImageCanvas::path(std::span<const CE::Math::Point2D> points, CanvasColor color, double width, bool closed) {
        valid_points(points);
        checked(width);
        if (color[3] < 255 && points.size() > 2) {
            stroke(points, color, width, width, closed);
            return;
        }
        for (std::size_t i = 1; i < points.size(); ++i)
            line(points[i - 1], points[i], color, width);
        if (closed && points.size() > 2)
            line(points.back(), points.front(), color, width);
    }

    void ImageCanvas::tapered_path(std::span<const CE::Math::Point2D> points, CanvasColor color, double first_width, double last_width) {
        stroke(points, color, first_width, last_width, false);
    }

    void
    ImageCanvas::stroke(std::span<const CE::Math::Point2D> points, CanvasColor color, double first_width, double last_width, bool closed) {
        valid_points(points);
        checked(first_width);
        checked(last_width);
        if (points.size() < 2 || !color[3] || std::max(first_width, last_width) <= 0)
            return;
        // Union coverage before blending: translucent strokes must not darken at
        // joins or change appearance when a geographic curve is tessellated more finely.
        const auto extent = checked(std::max(.5, std::max(first_width, last_width) * (scale_x_ + scale_y_) * .25));
        double min_x = pixels_.size.width, max_x = 0, min_y = pixels_.size.height, max_y = 0;
        for (const auto p : points) {
            const auto x = checked((p.x - bounds_.min_x) * scale_x_), y = checked((p.y - bounds_.min_y) * scale_y_);
            min_x = std::min(min_x, x - extent);
            max_x = std::max(max_x, x + extent);
            min_y = std::min(min_y, y - extent);
            max_y = std::max(max_y, y + extent);
        }
        const auto left = clip_pixel(std::floor(min_x), pixels_.size.width);
        const auto top = clip_pixel(std::floor(min_y), pixels_.size.height);
        const auto right = clip_pixel(std::ceil(max_x), pixels_.size.width);
        const auto bottom = clip_pixel(std::ceil(max_y), pixels_.size.height);
        if (right <= left || bottom <= top)
            return;
        const auto width = right - left;
        std::vector<unsigned char> coverage(static_cast<std::size_t>(width) * (bottom - top));
        const auto segment = [&](CE::Math::Point2D a, CE::Math::Point2D b, double brush) {
            const auto origin_x = bounds_.min_x * scale_x_, origin_y = bounds_.min_y * scale_y_;
            const auto ax = checked(a.x * scale_x_), ay = checked(a.y * scale_y_);
            const auto bx = checked(b.x * scale_x_), by = checked(b.y * scale_y_);
            const auto radius = checked(std::max(.5, brush * (scale_x_ + scale_y_) * .25));
            checked(radius * radius);
            const auto vx = checked(bx - ax), vy = checked(by - ay), length = checked(vx * vx + vy * vy);
            const auto x0 = std::max(left, clip_pixel(std::floor(std::min(ax, bx) - origin_x - radius), pixels_.size.width));
            const auto y0 = std::max(top, clip_pixel(std::floor(std::min(ay, by) - origin_y - radius), pixels_.size.height));
            const auto x1 = std::min(right, clip_pixel(std::ceil(std::max(ax, bx) - origin_x + radius), pixels_.size.width));
            const auto y1 = std::min(bottom, clip_pixel(std::ceil(std::max(ay, by) - origin_y + radius), pixels_.size.height));
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const auto px = origin_x + x + .5, py = origin_y + y + .5;
                    const auto t = length ? std::clamp(checked(((px - ax) * vx + (py - ay) * vy) / length), 0., 1.) : 0.;
                    const auto dx = px - ax - t * vx, dy = py - ay - t * vy;
                    if (dx * dx + dy * dy <= radius * radius)
                        coverage[static_cast<std::size_t>(y - top) * width + x - left] = 1;
                }
        };
        for (std::size_t i = 1; i < points.size(); ++i)
            segment(points[i - 1], points[i], std::lerp(first_width, last_width, (i - .5) / (points.size() - 1)));
        if (closed)
            segment(points.back(), points.front(), first_width);
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
                if (coverage[static_cast<std::size_t>(y - top) * width + x - left])
                    blend(x, y, color);
    }

    void ImageCanvas::circle(CE::Math::Point2D centre, double radius, CanvasColor fill, CanvasColor stroke, double stroke_width) {
        valid_points(std::array{centre});
        checked(radius);
        checked(stroke_width);
        if (radius <= 0)
            return;
        const auto cx = checked((centre.x - bounds_.min_x) * scale_x_), cy = checked((centre.y - bounds_.min_y) * scale_y_);
        const auto rx = checked(radius * scale_x_), ry = checked(radius * scale_y_);
        if (rx <= 0 || ry <= 0)
            throw std::invalid_argument("Canvas circle axes must remain representable");
        const auto inner = checked(std::max(0., 1 - stroke_width / radius));
        const int left = clip_pixel(std::floor(cx - rx), pixels_.size.width), right = clip_pixel(std::ceil(cx + rx), pixels_.size.width),
                  top = clip_pixel(std::floor(cy - ry), pixels_.size.height), bottom = clip_pixel(std::ceil(cy + ry), pixels_.size.height);
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x) {
                const auto dx = (x + .5 - cx) / rx, dy = (y + .5 - cy) / ry, distance = dx * dx + dy * dy;
                if (distance <= 1)
                    blend(x, y, stroke[3] && distance >= inner * inner ? stroke : fill);
            }
    }

    double ImageCanvas::text_width(std::string_view value, double height, bool italic) const {
        const auto size = font_pixels(height, scale_y_);
        double result = 0;
        for (unsigned char c : value)
            result += fonts_.glyph(c, size, italic)->advance;
        return checked(result / scale_x_);
    }

    void
    ImageCanvas::text(CE::Math::Point2D position, std::string_view value, double height, CanvasColor color, bool centered, bool italic) {
        if (value.empty() || !color[3])
            return;
        valid_points(std::array{position});
        const auto size = font_pixels(height, scale_y_);
        auto pen = checked((position.x - bounds_.min_x) * scale_x_);
        if (centered)
            pen -= text_width(value, height, italic) * scale_x_ * .5;
        checked(pen);
        const auto baseline = checked((position.y - bounds_.min_y) * scale_y_ + size * .32);
        for (unsigned char c : value) {
            const auto retained = fonts_.glyph(c, size, italic);
            const auto& glyph = *retained;
            const auto left = checked(std::round(pen) + glyph.left), top = checked(std::round(baseline) - glyph.top);
            const auto first_x = clip_pixel(left, pixels_.size.width), last_x = clip_pixel(left + glyph.width, pixels_.size.width);
            const auto first_y = clip_pixel(top, pixels_.size.height), last_y = clip_pixel(top + glyph.height, pixels_.size.height);
            for (int y = first_y; y < last_y; ++y)
                for (int x = first_x; x < last_x; ++x) {
                    auto paint = color;
                    const auto row = static_cast<std::size_t>(y - top), column = static_cast<std::size_t>(x - left);
                    paint[3] =
                        static_cast<unsigned char>(static_cast<unsigned>(paint[3]) * glyph.coverage[row * glyph.width + column] / 255);
                    blend(x, y, paint);
                }
            pen = checked(pen + glyph.advance);
        }
    }

    void ImageCanvas::label(
        CE::Math::Point2D position,
        std::string_view value,
        double height,
        CanvasColor color,
        double angle,
        double tracking,
        CanvasColor halo,
        bool italic
    ) {
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(angle) || !std::isfinite(tracking) || tracking < 0)
            throw std::invalid_argument("Invalid cartographic label transform");
        const auto size = font_pixels(height, scale_y_);
        if (value.empty() || !color[3])
            return;
        const auto cosine = std::cos(angle), sine = std::sin(angle);
        const auto width = text_width(value, height, italic) + tracking * (value.size() - 1);
        if (!std::isfinite(width))
            throw std::invalid_argument("Cartographic label width is not finite");
        struct PlacedGlyph {
            std::shared_ptr<const CanvasFonts::Glyph> glyph;
            double left, top;
        };
        std::vector<PlacedGlyph> placed;
        auto pen = -width * .5;
        for (unsigned char c : value) {
            const auto retained = fonts_.glyph(c, size, italic);
            const auto& glyph = *retained;
            if (glyph.width && glyph.height)
                placed.push_back({retained, pen + glyph.left / scale_x_, (size * .32 - glyph.top) / scale_y_});
            pen += glyph.advance / scale_x_ + tracking;
        }
        const auto draw = [&](const PlacedGlyph& letter, const CE::Math::Point2D offset, const CanvasColor paint) {
            const auto& glyph = *letter.glyph;
            const auto left = letter.left + offset.x, top = letter.top + offset.y;
            const auto right = left + glyph.width / scale_x_, bottom = top + glyph.height / scale_y_;
            const auto transform = [&](double x, double y) {
                return CE::Math::Point2D{position.x + cosine * x - sine * y, position.y + sine * x + cosine * y};
            };
            auto min_x = std::numeric_limits<double>::infinity(), min_y = min_x, max_x = -min_x, max_y = -min_x;
            for (const auto p :
                 std::array{transform(left, top), transform(right, top), transform(right, bottom), transform(left, bottom)}) {
                checked(p.x);
                checked(p.y);
                min_x = std::min(min_x, p.x);
                max_x = std::max(max_x, p.x);
                min_y = std::min(min_y, p.y);
                max_y = std::max(max_y, p.y);
            }
            const auto clip = clip_pixel;
            const auto x0 = clip(std::floor((min_x - bounds_.min_x) * scale_x_) - 1, pixels_.size.width);
            const auto x1 = clip(std::ceil((max_x - bounds_.min_x) * scale_x_) + 1, pixels_.size.width);
            const auto y0 = clip(std::floor((min_y - bounds_.min_y) * scale_y_) - 1, pixels_.size.height);
            const auto y1 = clip(std::ceil((max_y - bounds_.min_y) * scale_y_) + 1, pixels_.size.height);
            const auto coverage = [&](int x, int y) -> double {
                return x < 0 || y < 0 || x >= glyph.width || y >= glyph.height
                           ? 0.
                           : glyph.coverage[static_cast<std::size_t>(y) * glyph.width + x];
            };
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const auto dx = bounds_.min_x + (x + .5) / scale_x_ - position.x;
                    const auto dy = bounds_.min_y + (y + .5) / scale_y_ - position.y;
                    const auto u = (cosine * dx + sine * dy - left) * scale_x_ - .5;
                    const auto v = (-sine * dx + cosine * dy - top) * scale_y_ - .5;
                    checked(u);
                    checked(v);
                    if (u < -1 || v < -1 || u >= glyph.width || v >= glyph.height)
                        continue;
                    const auto ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(v));
                    const auto alpha = std::lerp(
                        std::lerp(coverage(ix, iy), coverage(ix + 1, iy), u - ix),
                        std::lerp(coverage(ix, iy + 1), coverage(ix + 1, iy + 1), u - ix), v - iy
                    );
                    auto tint = paint;
                    tint[3] = static_cast<unsigned char>(std::clamp(std::round(paint[3] * alpha / 255.), 0., 255.));
                    blend(x, y, tint);
                }
        };
        if (halo[3]) {
            const auto radius = std::max(height * .055, .75 / scale_y_);
            for (const auto& glyph : placed)
                for (unsigned i = 0; i < 8; ++i) {
                    const auto theta = i * std::numbers::pi / 4;
                    draw(glyph, {std::cos(theta) * radius, std::sin(theta) * radius}, halo);
                }
        }
        for (const auto& glyph : placed)
            draw(glyph, {}, color);
    }

    CE::Assets::Images::Decoded ImageCanvas::finish() const& {
        if (samples_ == 1)
            return pixels_;
        CE::Assets::Images::Decoded result{{width_, height_}, std::vector<unsigned char>(static_cast<std::size_t>(width_) * height_ * 4)};
        for (std::uint32_t y = 0; y < height_; ++y)
            for (std::uint32_t x = 0; x < width_; ++x) {
                const auto target = (static_cast<std::size_t>(y) * width_ + x) * 4;
                std::array<unsigned, 4> sum{};
                for (unsigned yy = 0; yy < samples_; ++yy)
                    for (unsigned xx = 0; xx < samples_; ++xx) {
                        const auto source = ((static_cast<std::size_t>(y) * samples_ + yy) * pixels_.size.width + x * samples_ + xx) * 4;
                        for (unsigned c = 0; c < 3; ++c)
                            sum[c] += static_cast<unsigned>(pixels_.rgba[source + c]) * pixels_.rgba[source + 3];
                        sum[3] += pixels_.rgba[source + 3];
                    }
                for (unsigned c = 0; c < 3; ++c)
                    result.rgba[target + c] = sum[3] ? static_cast<unsigned char>(sum[c] / sum[3]) : 0;
                result.rgba[target + 3] = static_cast<unsigned char>(sum[3] / (samples_ * samples_));
            }
        return result;
    }

    CE::Assets::Images::Decoded ImageCanvas::finish() && {
        if (samples_ == 1)
            return std::move(pixels_);
        return static_cast<const ImageCanvas&>(*this).finish();
    }

}
