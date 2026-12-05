#include <cheryl/maps/hex-chart.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
    using CE::Math::Bounds2D;
    using CE::Math::Point2D;
    using CE::Tilemaps::HexChart;

    bool close(const double first, const double second) {
        return std::abs(first - second) < 1e-10;
    }

    template <class Exception, class F> void rejects(F&& action, const char* message) {
        bool rejected = false;
        try {
            action();
        } catch (const Exception&) {
            rejected = true;
        }
        ASSERT_TRUE((rejected)) << message;
    }

    void stable_source_cells() {
        for (const auto dimensions : std::array<std::array<std::uint32_t, 2>, 5>{{{1, 1}, {1, 7}, {8, 1}, {7, 6}, {64, 48}}}) {
            const HexChart chart(dimensions[0], dimensions[1]);
            ASSERT_TRUE((
                chart.layout().orientation == CE::Tilemaps::HexOrientation::Pointy && close(chart.layout().radius, 1. / std::numbers::sqrt3)
            )) << "World chart lost its pointy hex layout";
            for (std::uint32_t source = 0; source < chart.width() * chart.height(); ++source) {
                const auto centre = chart.centre(source);
                const auto row = source / chart.width(), column = source % chart.width();
                ASSERT_TRUE((close(centre.x, column + .5 + (row % 2) * .5) && close(centre.y, (1. + 1.5 * row) / std::numbers::sqrt3)))
                    << "Hex centres no longer follow stable row-major odd-r source cells";
                ASSERT_TRUE((chart.pick(centre) == source)) << "Hex centre did not pick its original source cell";
                const auto axial = chart.axial(source);
                ASSERT_TRUE(
                    (axial.q == static_cast<std::int32_t>(column) - static_cast<std::int32_t>(row / 2) &&
                     axial.r == static_cast<std::int32_t>(row))
                ) << "Hex source ID changed its axial identity";
                const auto bounds = chart.bounds();
                for (const auto corner : chart.corners(source)) {
                    ASSERT_TRUE(
                        (corner.x >= bounds.min_x - 1e-10 && corner.x <= bounds.max_x + 1e-10 && corner.y >= bounds.min_y - 1e-10 &&
                         corner.y <= bounds.max_y + 1e-10)
                    ) << "Hex corner escaped the chart's camera bounds";
                    const Point2D inward{corner.x + (centre.x - corner.x) * 1e-6, corner.y + (centre.y - corner.y) * 1e-6};
                    ASSERT_TRUE((chart.pick(inward) == source)) << "Hex corner interior picked a different source cell";
                    const auto owner = chart.pick(corner);
                    ASSERT_TRUE((owner == chart.pick(corner))) << "Shared hex corner ownership is unstable";
                    const auto sdk = CE::Tilemaps::pick_hex(chart.layout(), {corner.x, corner.y});
                    const auto owner_row = static_cast<std::int64_t>(sdk.r);
                    const auto owner_column = static_cast<std::int64_t>(sdk.q) + (owner_row - ((owner_row % 2 + 2) % 2)) / 2;
                    const bool contained =
                        owner_row >= 0 && owner_row < chart.height() && owner_column >= 0 && owner_column < chart.width();
                    ASSERT_TRUE((owner.has_value() == contained && (!owner || *owner == owner_row * chart.width() + owner_column)))
                        << "Shared hex corner ownership disagrees with SDK cube rounding";
                }
            }
        }
    }

    void connected_neighbours() {
        for (const auto dimensions : std::array<std::array<std::uint32_t, 2>, 3>{{{1, 1}, {2, 7}, {9, 8}}}) {
            const HexChart chart(dimensions[0], dimensions[1]);
            for (std::uint32_t source = 0; source < chart.width() * chart.height(); ++source)
                for (std::uint32_t direction = 0; direction < 6; ++direction)
                    for (const auto wrap : {false, true}) {
                        const auto neighbour = chart.neighbour(source, direction, wrap);
                        if (!neighbour)
                            continue;
                        ASSERT_TRUE((chart.neighbour(*neighbour, (direction + 3) % 6, wrap) == source))
                            << "Hex neighbour did not reciprocate across its shared edge";
                        if (!wrap)
                            ASSERT_TRUE((CE::Tilemaps::hex_distance(chart.axial(source), chart.axial(*neighbour)) == 1))
                                << "Bounded world neighbours are not adjacent hexes";
                    }
        }
        const HexChart chart(8, 6);
        ASSERT_TRUE((!chart.neighbour(0, 3) && chart.neighbour(0, 3, true) == 7))
            << "Longitude seam failed to join the western and eastern source cells";
        ASSERT_TRUE(
            (!chart.neighbour(0, 1, true) && !chart.neighbour(0, 2, true) && !chart.neighbour(5 * 8, 4, true) &&
             !chart.neighbour(5 * 8, 5, true))
        ) << "Longitude wrapping incorrectly joined the north and south boundaries";
    }

    void wrapped_picking() {
        const HexChart chart(11, 9);
        for (std::uint32_t source = 0; source < chart.width() * chart.height(); ++source) {
            const auto centre = chart.centre(source);
            for (const int turns : {-19, -3, -1, 0, 1, 4, 21}) {
                const Point2D shifted{centre.x + turns * static_cast<double>(chart.width()), centre.y};
                ASSERT_TRUE((chart.pick(shifted, true) == source))
                    << "Negative or multiple-turn longitude selected a different source cell";
                if (turns != 0)
                    ASSERT_TRUE((!chart.pick(shifted))) << "Bounded picking silently wrapped a longitude";
            }
        }
        const auto seam_y = chart.centre(4 * chart.width()).y;
        ASSERT_TRUE((chart.pick({-.1, seam_y}, true) == 4 * chart.width() + chart.width() - 1))
            << "Wrapped picking lost the western seam's source cell";
        ASSERT_TRUE((chart.pick({chart.width() + .1, seam_y}, true) == 4 * chart.width()))
            << "Wrapped picking lost the eastern seam's source cell";
        ASSERT_TRUE((!chart.pick({-1000., -.01}, true) && !chart.pick({1000., chart.bounds().max_y + .01}, true)))
            << "Wrapped picking escaped the bounded polar rows";
        ASSERT_TRUE((!chart.pick({std::numeric_limits<double>::max(), 1.}) && !chart.pick({1., std::numeric_limits<double>::max()})))
            << "Exterior coordinates overflowed hex picking";
    }

    void scoped_camera_bounds() {
        const HexChart chart(10, 8);
        constexpr auto r = 1. / std::numbers::sqrt3;
        ASSERT_TRUE((chart.bounds() == chart.chart_bounds(0, 0, 9, 7))) << "Full source scope disagrees with the chart's bounds";
        const auto even = chart.chart_bounds(2, 2, 4, 2);
        const auto odd = chart.chart_bounds(2, 3, 4, 3);
        const auto both = chart.chart_bounds(2, 2, 4, 3);
        ASSERT_TRUE(
            (close(even.min_x, 2.) && close(even.max_x, 5.) && close(odd.min_x, 2.5) && close(odd.max_x, 5.5) && close(both.min_x, 2.) &&
             close(both.max_x, 5.5) && close(both.min_y, 3. * r) && close(both.max_y, 6.5 * r))
        ) << "Scoped camera bounds lost row staggering or hex corner margins";
        ASSERT_TRUE((chart.chart_bounds(Bounds2D{2., 2., 5., 4.}) == both)) << "Half-open source scope added an extra row or column";
        ASSERT_TRUE((chart.chart_bounds(Bounds2D{2.1, 2.1, 4.9, 3.9}) == both))
            << "Fractional source scope failed to include touched hexes";
        ASSERT_TRUE((chart.chart_bounds(Bounds2D{-5., -5., 20., 20.}) == chart.bounds()))
            << "Source scope was not clipped to the existing world";
        ASSERT_TRUE(
            (chart.chart_bounds(Bounds2D{2., 2., 2., 4.}) == Bounds2D{} && chart.chart_bounds(Bounds2D{11., 0., 12., 3.}) == Bounds2D{})
        ) << "Empty or exterior source scope gained chart geometry";
    }

    void invalid_input() {
        rejects<std::invalid_argument>([] { HexChart chart(0, 8); }, "Empty chart width was accepted");
        rejects<std::invalid_argument>([] { HexChart chart(8, 0); }, "Empty chart height was accepted");
        rejects<std::invalid_argument>([] { HexChart chart(UINT32_MAX, 1); }, "Unrepresentable axial width was accepted");
        rejects<std::invalid_argument>([] { HexChart chart(65536, 65536); }, "Source cell ID overflow was accepted");
        const HexChart chart(8, 6);
        rejects<std::out_of_range>([&] { static_cast<void>(chart.centre(48)); }, "Invalid source cell was accepted");
        rejects<std::invalid_argument>([&] { static_cast<void>(chart.neighbour(0, 6)); }, "Invalid neighbour direction was accepted");
        rejects<std::invalid_argument>([&] { static_cast<void>(chart.pick({NAN, 1.})); }, "NaN pick was accepted");
        rejects<std::invalid_argument>([&] { static_cast<void>(chart.pick({1., INFINITY}, true)); }, "Infinite pick was accepted");
        rejects<std::out_of_range>([&] { static_cast<void>(chart.chart_bounds(0, 0, 8, 5)); }, "Outside source cell scope was accepted");
        rejects<std::invalid_argument>(
            [&] { static_cast<void>(chart.chart_bounds(Bounds2D{2., 0., 1., 2.})); }, "Reversed source scope was accepted"
        );
        rejects<std::invalid_argument>(
            [&] { static_cast<void>(chart.chart_bounds(Bounds2D{0., 0., NAN, 2.})); }, "NaN source scope was accepted"
        );
    }
}

TEST(hex_chart, stable_source_cells) {
    stable_source_cells();
}

TEST(hex_chart, connected_neighbours) {
    connected_neighbours();
}

TEST(hex_chart, wrapped_picking) {
    wrapped_picking();
}

TEST(hex_chart, scoped_camera_bounds) {
    scoped_camera_bounds();
}

TEST(hex_chart, invalid_input) {
    invalid_input();
}
