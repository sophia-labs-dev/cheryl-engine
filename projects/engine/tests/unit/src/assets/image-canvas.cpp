#include <gtest/gtest.h>

#include <assets/resources/image-canvas.h>
#include <text/font-service.h>

#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
    using namespace CE::Assets::Images;
    using CE::Math::Point2D;
}

TEST(image_canvas, transparent_reduction) {
    ImageCanvas canvas(2, 1, {0, 0, 2, 1}, {255, 0, 0, 0}, 2);
    canvas.rectangle({0, 0, .5, 1}, {0, 0, 255, 128});
    const auto image = std::move(canvas).finish();
    EXPECT_EQ(image.rgba, (std::vector<unsigned char>{0, 0, 255, 64, 0, 0, 0, 0}));
}

TEST(image_canvas, union_coverage) {
    ImageCanvas canvas(4, 2, {0, 0, 4, 2}, {0, 0, 0, 0}, 1);
    const std::array<std::vector<Point2D>, 2> parts{
        std::vector<Point2D>{{0, 0}, {3, 0}, {3, 2}, {0, 2}}, std::vector<Point2D>{{1, 0}, {4, 0}, {4, 2}, {1, 2}}
    };
    canvas.polygon_union(parts, {30, 80, 120, 128});
    const auto image = canvas.finish();
    for (std::size_t pixel = 0; pixel < 8; ++pixel) {
        EXPECT_EQ(image.rgba[pixel * 4], 30);
        EXPECT_EQ(image.rgba[pixel * 4 + 3], 128);
    }
}

TEST(image_canvas, shared_pattern_phase) {
    ImageCanvas full(16, 16, {-2, -2, 2, 2}, {0, 0, 0, 0}, 1);
    ImageCanvas crop(8, 8, {-1, -1, 1, 1}, {0, 0, 0, 0}, 1);
    const Decoded source{{2, 2}, {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255}};
    const std::array polygon{Point2D{-2, -2}, Point2D{2, -2}, Point2D{2, 2}, Point2D{-2, 2}};
    full.pattern(polygon, source, {0, 0, 2, 2}, .75, 1.25);
    crop.pattern(polygon, source, {0, 0, 2, 2}, .75, 1.25);
    const auto complete = full.finish(), selected = crop.finish();
    for (std::size_t y = 0; y < 8; ++y)
        for (std::size_t x = 0; x < 8; ++x)
            for (std::size_t channel = 0; channel < 4; ++channel)
                EXPECT_EQ(selected.rgba[(y * 8 + x) * 4 + channel], complete.rgba[((y + 4) * 16 + x + 4) * 4 + channel]);
}

TEST(image_canvas, explicit_fonts) {
    ImageCanvas canvas(8, 8, {0, 0, 8, 8}, {0, 0, 0, 0});
    EXPECT_NO_THROW(canvas.rectangle({1, 1, 7, 7}, {255, 255, 255, 255}));
    EXPECT_NO_THROW(canvas.text({4, 4}, "", 3, {255, 255, 255, 255}));
    EXPECT_THROW(canvas.text({4, 4}, "A", 3, {255, 255, 255, 255}), std::runtime_error);
    const Decoded malformed{{2, 2}, {0, 0, 0, 255}};
    EXPECT_THROW(canvas.image(malformed, CE::Math::Bounds2D{0, 0, 2, 2}, {0, 0, 2, 2}), std::invalid_argument);
}

TEST(image_canvas, numeric_bounds) {
    const auto largest = std::numeric_limits<double>::max();
    const auto tiny = std::numeric_limits<double>::denorm_min();
    EXPECT_THROW(static_cast<void>(ImageCanvas(1, 1, {-largest, 0, largest, 1}, {0, 0, 0, 0})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(ImageCanvas(1, 1, {0, 0, tiny, 1}, {0, 0, 0, 0})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(ImageCanvas(1, 1, {0, 0, 1e-308, 1e-308}, {0, 0, 0, 0})), std::invalid_argument);
}

TEST(image_canvas, offscreen_geometry) {
    constexpr CanvasColor transparent{0, 0, 0, 0}, ink{255, 255, 255, 255};
    ImageCanvas canvas(8, 8, {0, 0, 8, 8}, transparent, 1);
    EXPECT_NO_THROW(canvas.rectangle({1e100, 1e100, 2e100, 2e100}, ink));
    EXPECT_NO_THROW(canvas.line({1e100, 1e100}, {1e100, 1e100}, ink, 1));
    EXPECT_NO_THROW(canvas.circle({1e100, 1e100}, 2, ink));
    const auto result = canvas.finish();
    EXPECT_EQ(result.rgba, std::vector<unsigned char>(8 * 8 * 4, 0));
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(canvas.rectangle({nan, 0, 2, 2}, ink), std::invalid_argument);
    EXPECT_THROW(canvas.line({0, 0}, {1, 1}, ink, nan), std::invalid_argument);
    EXPECT_THROW(canvas.circle({nan, 0}, 1, ink), std::invalid_argument);
    EXPECT_THROW(canvas.text({nan, 0}, "A", 1, ink), std::invalid_argument);
    EXPECT_THROW(canvas.line({-1e308, 0}, {1e308, 0}, ink, 1), std::invalid_argument);
    EXPECT_NO_THROW(canvas.rectangle({-1e308, -1e308, 1e308, 1e308}, ink));
    EXPECT_EQ(canvas.finish().rgba, std::vector<unsigned char>(8 * 8 * 4, 255));
    const std::array diagonal{Point2D{-1e308, -1e308}, Point2D{1e308, 1e308}, Point2D{-1e308, 1e308}};
    EXPECT_THROW(canvas.polygon(diagonal, ink), std::invalid_argument);
}

TEST(image_canvas, numeric_sampling) {
    ImageCanvas canvas(8, 8, {0, 0, 8, 8}, {0, 0, 0, 0}, 1);
    const Decoded oversized{{1u << 31, 1u << 31}, {}};
    EXPECT_THROW(canvas.image(oversized, CE::Math::Bounds2D{0, 0, 1, 1}, {0, 0, 1, 1}), std::invalid_argument);
    const Decoded source{{1, 1}, {255, 255, 255, 255}};
    const std::array shape{Point2D{0, 0}, Point2D{8, 0}, Point2D{8, 8}, Point2D{0, 8}};
    EXPECT_THROW(
        canvas.pattern(shape, source, {0, 0, 1, 1}, std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::denorm_min()),
        std::invalid_argument
    );
}

TEST(image_canvas, offscreen_text) {
    CE::Text::FontService service;
    const auto rasterizer = CE::Text::FontRasterizer::load(service.default_font());
    ImageCanvas canvas(8, 8, {0, 0, 8, 8}, {0, 0, 0, 0}, 1, CanvasFonts(rasterizer, rasterizer));
    EXPECT_NO_THROW(canvas.text({1e100, 1e100}, "ABC", 3, {255, 255, 255, 255}));
    EXPECT_NO_THROW(canvas.label({-1e100, -1e100}, "ABC", 3, {255, 255, 255, 255}, .3, .2));
    EXPECT_EQ(canvas.finish().rgba, std::vector<unsigned char>(8 * 8 * 4, 0));
}
