#include <cheryl/assets/resources/decoded-image.h>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>

namespace {
using namespace CE::Assets::Images;
TEST(image_crop, pixels_and_ownership) {
    Decoded source{{3, 2}, {
        1,2,3,4, 5,6,7,8, 9,10,11,12,
        13,14,15,16, 17,18,19,20, 21,22,23,24}};
    auto result = crop(source, {1,0,2,2});
    EXPECT_EQ(result.size.width, 2u);
    EXPECT_EQ(result.size.height, 2u);
    EXPECT_EQ(result.rgba, (std::vector<unsigned char>{5,6,7,8,9,10,11,12,17,18,19,20,21,22,23,24}));
    source.rgba[4] = 99;
    EXPECT_EQ(result.rgba[0], 5u);
}
TEST(image_crop, transparent_and_partial_alpha) {
    Decoded source{{4, 3}, std::vector<unsigned char>(4 * 3 * 4)};
    EXPECT_FALSE(alpha_bounds(source, {0,0,4,3}));
    source.rgba[(1 * 4 + 2) * 4 + 3] = 1;
    source.rgba[(2 * 4 + 3) * 4 + 3] = 255;
    const auto bounds = alpha_bounds(source, {0,0,4,3});
    ASSERT_TRUE(bounds);
    EXPECT_EQ(bounds->x, 2u); EXPECT_EQ(bounds->y, 1u);
    EXPECT_EQ(bounds->width, 2u); EXPECT_EQ(bounds->height, 2u);
    const auto restricted = alpha_bounds(source, {1,0,2,2});
    ASSERT_TRUE(restricted);
    EXPECT_EQ(restricted->x, 2u); EXPECT_EQ(restricted->y, 1u);
    EXPECT_EQ(restricted->width, 1u); EXPECT_EQ(restricted->height, 1u);
}
TEST(image_crop, rejects_malformed_or_out_of_bounds) {
    const Decoded source{{1,1}, {0,0,0,255}};
    EXPECT_THROW((void)crop(source, {1,0,1,1}), std::invalid_argument);
    EXPECT_THROW((void)crop(source, {0,0,0,1}), std::invalid_argument);
    EXPECT_THROW((void)alpha_bounds(source, {0,0,1,2}), std::invalid_argument);
    EXPECT_THROW((void)crop(Decoded{{1,1}, {}}, {0,0,1,1}), std::invalid_argument);
    constexpr auto maximum = std::numeric_limits<std::uint32_t>::max();
    EXPECT_THROW((void)crop(Decoded{{maximum,maximum}, {}}, {0,0,1,1}), std::invalid_argument);
}
}
