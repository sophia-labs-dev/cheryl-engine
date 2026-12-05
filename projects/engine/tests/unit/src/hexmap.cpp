#include <cheryl/maps/hexmap.h>
#include <cheryl/assets/geometry/hex-geometry.h>

#include <gtest/gtest.h>
#include <internals/exceptions.h>

#include <cmath>
#include <limits>
#include <utility>

namespace {
    namespace Maps = CE::Tilemaps;
    namespace Geometry = CE::Rendering::Geometry;
    using CE::Exceptions::bad_request;
    using CE::Exceptions::invalid_args;

    constexpr std::array orientations{Maps::HexOrientation::Pointy, Maps::HexOrientation::Flat};
}

TEST(hexmap, storage) {
    for (const auto orientation : orientations) {
        Maps::HexMap map({7, 6}, 2, orientation);
        EXPECT_EQ(map.extent(), (Maps::Extent{7, 6}));
        EXPECT_EQ(map.layer_count(), 2u);
        for (std::int64_t row = 0; row < 6; ++row)
            for (std::int64_t column = 0; column < 7; ++column) {
                const Maps::Point offset{column, row};
                const auto axial = map.axial(offset);
                EXPECT_TRUE(map.contains(axial));
                EXPECT_EQ(map.offset(axial), offset);
                EXPECT_EQ(map.get({1}, axial), (Maps::TileId{}));
                map.set({1}, axial, {static_cast<std::uint32_t>(row * 7 + column + 1)});
            }
        auto copy = map;
        copy.set({1}, {0, 0}, {99});
        EXPECT_EQ(map.get({1}, {0, 0}), (Maps::TileId{1}));
        EXPECT_EQ(copy.get({1}, {0, 0}), (Maps::TileId{99}));
        EXPECT_THROW(static_cast<void>(map.axial({-1, 0})), bad_request);
        EXPECT_THROW(static_cast<void>(map.axial({7, 0})), bad_request);
        EXPECT_THROW(static_cast<void>(map.get({2}, {0, 0})), bad_request);
        EXPECT_THROW(map.set({0}, {-20, -20}, {9}), bad_request);
        Maps::HexMap moved(std::move(copy));
        EXPECT_EQ(moved.get({1}, {0, 0}), (Maps::TileId{99}));
        EXPECT_FALSE(copy.contains({0, 0}));
        EXPECT_THROW(static_cast<void>(copy.get({0}, {0, 0})), bad_request);
    }
}

TEST(hexmap, offset) {
    Maps::HexMap pointy({3, 5}, 1);
    EXPECT_EQ(pointy.axial({0, 4}), (Maps::HexPoint{-2, 4}));
    EXPECT_EQ(pointy.offset({-2, 4}), (Maps::Point{0, 4}));
    EXPECT_EQ(pointy.axial({0, 1}), (Maps::HexPoint{0, 1}));
    EXPECT_FALSE(pointy.contains({0, -1}));
    Maps::HexMap flat({5, 3}, 1, Maps::HexOrientation::Flat);
    EXPECT_EQ(flat.axial({4, 0}), (Maps::HexPoint{4, -2}));
    EXPECT_EQ(flat.offset({4, -2}), (Maps::Point{4, 0}));
    EXPECT_FALSE(flat.contains({-1, 0}));
    const auto maximum = std::numeric_limits<std::int32_t>::max();
    EXPECT_FALSE(pointy.contains({maximum, maximum}));
}

TEST(hexmap, invalid_storage) {
    EXPECT_THROW(static_cast<void>(Maps::HexMap({0, 3}, 1)), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::HexMap({3, 3}, 0)), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::HexMap({std::numeric_limits<std::uint32_t>::max(), 1}, 1)), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::HexMap({1, 1}, 1, static_cast<Maps::HexOrientation>(99))), invalid_args);
}

TEST(hexmap, centers) {
    const double root_three = std::sqrt(3.0);
    const Maps::HexLayout pointy{2.0, {10.0, 20.0}, Maps::HexOrientation::Pointy};
    const auto east = Maps::hex_center(pointy, {1, 0});
    EXPECT_NEAR(east.x, 10.0 + 2.0 * root_three, 1e-12);
    EXPECT_EQ(east.y, 20.0);
    const auto southeast = Maps::hex_center(pointy, {0, 1});
    EXPECT_NEAR(southeast.x, 10.0 + root_three, 1e-12);
    EXPECT_EQ(southeast.y, 23.0);
    const Maps::HexLayout flat{2.0, {10.0, 20.0}, Maps::HexOrientation::Flat};
    const auto next = Maps::hex_center(flat, {1, 0});
    EXPECT_EQ(next.x, 13.0);
    EXPECT_NEAR(next.y, 20.0 + root_three, 1e-12);
}

TEST(hexmap, roundtrip) {
    for (const auto orientation : orientations)
        for (const auto radius : {0.125, 1.0, 47.5}) {
            const Maps::HexLayout layout{radius, {-11.25, 31.75}, orientation};
            for (std::int32_t q = -12; q <= 12; ++q)
                for (std::int32_t r = -12; r <= 12; ++r) {
                    const Maps::HexPoint point{q, r};
                    const auto center = Maps::hex_center(layout, point);
                    EXPECT_EQ(Maps::pick_hex(layout, center), point);
                    const auto corners = Maps::hex_corners(layout, point);
                    for (const auto corner : corners) {
                        const Maps::LocalPoint inside{center.x + (corner.x - center.x) * .98, center.y + (corner.y - center.y) * .98};
                        EXPECT_EQ(Maps::pick_hex(layout, inside), point);
                    }
                }
        }
}

TEST(hexmap, boundaries) {
    for (const auto orientation : orientations) {
        const Maps::HexLayout layout{4.0, {}, orientation};
        const auto first = Maps::hex_center(layout, {});
        const auto adjacent = Maps::hex_neighbor({}, 0);
        const auto second = Maps::hex_center(layout, adjacent);
        const Maps::LocalPoint before{first.x + (second.x - first.x) * .499999, first.y + (second.y - first.y) * .499999};
        const Maps::LocalPoint after{first.x + (second.x - first.x) * .500001, first.y + (second.y - first.y) * .500001};
        const Maps::LocalPoint edge{(first.x + second.x) * .5, (first.y + second.y) * .5};
        EXPECT_EQ(Maps::pick_hex(layout, before), (Maps::HexPoint{}));
        EXPECT_EQ(Maps::pick_hex(layout, after), adjacent);
        const auto owner = Maps::pick_hex(layout, edge);
        EXPECT_TRUE(owner == Maps::HexPoint{} || owner == adjacent);
        EXPECT_EQ(Maps::pick_hex(layout, edge), owner);
    }
}

TEST(hexmap, picking) {
    for (const auto orientation : orientations) {
        const Maps::HexMap map({9, 7}, 1, orientation);
        const Maps::HexLayout layout{3.0, {2.0, 8.0}, orientation};
        for (std::int64_t row = 0; row < 7; ++row)
            for (std::int64_t column = 0; column < 9; ++column) {
                const auto point = map.axial({column, row});
                EXPECT_EQ(Maps::pick_hex(map, layout, Maps::hex_center(layout, point)), point);
            }
        EXPECT_FALSE(Maps::pick_hex(map, layout, Maps::hex_center(layout, {-10, -10})));
        EXPECT_FALSE(Maps::pick_hex(map, layout, {std::numeric_limits<double>::max(), 0.0}));
        auto mismatch = layout;
        mismatch.orientation = orientation == Maps::HexOrientation::Pointy ? Maps::HexOrientation::Flat : Maps::HexOrientation::Pointy;
        EXPECT_THROW(static_cast<void>(Maps::pick_hex(map, mismatch, {})), invalid_args);
    }
}

TEST(hexmap, neighbors) {
    const Maps::HexPoint point{-12, 8};
    const auto neighbors = Maps::hex_neighbors(point);
    for (std::uint32_t i = 0; i < neighbors.size(); ++i) {
        EXPECT_EQ(Maps::hex_distance(point, neighbors[i]), 1u);
        EXPECT_EQ(Maps::hex_neighbor(neighbors[i], (i + 3) % 6), point);
        for (std::uint32_t j = i + 1; j < neighbors.size(); ++j)
            EXPECT_NE(neighbors[i], neighbors[j]);
    }
    EXPECT_EQ(Maps::hex_distance({-3, -5}, {7, 8}), 23u);
    EXPECT_EQ(Maps::hex_distance({-3, 5}, {7, -8}), 13u);
    EXPECT_EQ(Maps::hex_distance(point, point), 0u);
    const auto low = std::numeric_limits<std::int32_t>::min();
    const auto high = std::numeric_limits<std::int32_t>::max();
    EXPECT_EQ(Maps::hex_distance({low, low}, {high, high}), UINT64_C(8589934590));
    EXPECT_THROW(static_cast<void>(Maps::hex_neighbor(point, 6)), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::hex_neighbor({high, 0}, 0)), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::hex_neighbors({low, 0})), invalid_args);
}

TEST(hexmap, invalid_layout) {
    const auto infinity = std::numeric_limits<double>::infinity();
    for (const auto radius : {0.0, -1.0, infinity, std::numeric_limits<double>::denorm_min()}) {
        const Maps::HexLayout layout{radius};
        EXPECT_THROW(static_cast<void>(Maps::hex_center(layout, {})), invalid_args);
        EXPECT_THROW(static_cast<void>(Maps::pick_hex(layout, {})), invalid_args);
    }
    EXPECT_THROW(static_cast<void>(Maps::hex_corners({1.0, {infinity, 0.0}}, {})), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::hex_center({1.0, {1e30, 0.0}}, {})), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::pick_hex({}, {infinity, 0.0})), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::pick_hex({}, {1e30, 0.0})), invalid_args);
    EXPECT_THROW(static_cast<void>(Maps::hex_center({1.0, {}, static_cast<Maps::HexOrientation>(99)}, {})), invalid_args);
}

TEST(hexmap, geometry) {
    for (const auto orientation : orientations) {
        const Maps::HexLayout layout{5.0, {13.0, -7.0}, orientation};
        const Geometry::HexUVRect uv{.25, .125, .5, .375};
        const auto vertices = Geometry::make_hexagon(layout, {-2, 4}, uv);
        const auto center = Maps::hex_center(layout, {-2, 4});
        double area = 0.0;
        for (std::size_t i = 0; i < vertices.size(); i += 3) {
            const auto a = vertices[i];
            const auto b = vertices[i + 1];
            const auto c = vertices[i + 2];
            EXPECT_FLOAT_EQ(a.x, static_cast<float>(center.x));
            EXPECT_FLOAT_EQ(a.y, static_cast<float>(-center.y));
            const auto cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            EXPECT_GT(cross, 0.0f);
            area += cross * .5;
        }
        EXPECT_NEAR(area, 1.5 * std::sqrt(3.0) * 25.0, .001);
        for (const auto vertex : vertices) {
            EXPECT_GE(vertex.u, .25f);
            EXPECT_LE(vertex.u, .5f);
            EXPECT_GE(vertex.v, .625f);
            EXPECT_LE(vertex.v, .875f);
            EXPECT_EQ(vertex.z, 0.0f);
        }
    }
}

TEST(hexmap, invalid_geometry) {
    EXPECT_THROW(static_cast<void>(Geometry::make_hexagon({}, {}, {0.5, 0.0, 0.25, 1.0})), invalid_args);
    EXPECT_THROW(static_cast<void>(Geometry::make_hexagon({}, {}, {-0.1, 0.0, 1.0, 1.0})), invalid_args);
    EXPECT_THROW(static_cast<void>(Geometry::make_hexagon({1.0, {1e10, 0.0}}, {})), invalid_args);
    EXPECT_THROW(static_cast<void>(Geometry::make_hexagon({1e39}, {})), invalid_args);
}
