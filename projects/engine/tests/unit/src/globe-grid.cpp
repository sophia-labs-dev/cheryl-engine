#include <cheryl/maps/globe-grid.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace {
    using namespace CE::Tilemaps;
    double dot(const GlobePoint a, const GlobePoint b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    GlobePoint cross(const GlobePoint a, const GlobePoint b) {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }
    void near(const double a, const double b, const char* message) {
        EXPECT_LT(std::abs(a - b), 1e-11) << message;
    }
    template <class Exception, class Operation> void rejects(Operation operation, const char* message) {
        bool rejected = false;
        try {
            operation();
        } catch (const Exception&) {
            rejected = true;
        }
        ASSERT_TRUE((rejected)) << message;
    }

    void topology(const std::uint32_t level) {
        const GlobeGrid grid(level);
        std::uint64_t scale = 1;
        for (std::uint32_t i = 0; i < level; ++i)
            scale *= 4;
        ASSERT_TRUE((grid.subdivision() == level && grid.cells().size() == 10 * scale + 2)) << "Globe subdivision has the wrong cell count";
        std::map<std::array<double, 3>, std::uint32_t> vertices;
        std::map<std::pair<std::uint32_t, std::uint32_t>, unsigned> edges;
        std::size_t pentagons = 0;
        for (const auto& cell : grid.cells()) {
            ASSERT_TRUE((&grid.cell(cell.id) == &cell)) << "Globe cell IDs do not index their records";
            near(dot(cell.centre, cell.centre), 1, "Globe centre is not on the unit sphere");
            ASSERT_TRUE((cell.corners.size() == cell.neighbours.size() && (cell.corners.size() == 5 || cell.corners.size() == 6)))
                << "Globe dual cell is neither a pentagon nor a hexagon";
            pentagons += cell.corners.size() == 5;
            std::set<GlobeCellId> unique;
            std::vector<std::uint32_t> polygon;
            for (std::size_t i = 0; i < cell.corners.size(); ++i) {
                const auto p = cell.corners[i], next = cell.corners[(i + 1) % cell.corners.size()];
                near(dot(p, p), 1, "Globe corner is not on the unit sphere");
                ASSERT_TRUE((dot(p, cell.centre) > 0 && dot(cross(p, next), cell.centre) > 0)) << "Globe polygon winding is inconsistent";
                const auto [vertex, inserted] = vertices.emplace(std::array{p.x, p.y, p.z}, static_cast<std::uint32_t>(vertices.size()));
                polygon.push_back(vertex->second);
                const auto other = cell.neighbours[i];
                ASSERT_TRUE((other != cell.id && other < grid.cells().size() && unique.insert(other).second))
                    << "Invalid or duplicate globe neighbour";
                const auto& neighbour = grid.cell(other);
                const auto back = std::ranges::find(neighbour.neighbours, cell.id);
                ASSERT_TRUE((back != neighbour.neighbours.end())) << "Globe adjacency is not reciprocal";
                const auto edge = static_cast<std::size_t>(back - neighbour.neighbours.begin());
                ASSERT_TRUE((neighbour.corners[edge] == next && neighbour.corners[(edge + 1) % neighbour.corners.size()] == p))
                    << "Adjacent globe polygons do not share the same reversed edge";
            }
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const auto [a, b] = std::minmax(polygon[i], polygon[(i + 1) % polygon.size()]);
                ++edges[{a, b}];
            }
        }
        ASSERT_TRUE((pentagons == 12)) << "A spherical hex grid must retain exactly twelve pentagons";
        ASSERT_TRUE((vertices.size() == 20 * scale && edges.size() == 30 * scale))
            << "Globe dual topology has the wrong vertex or edge count";
        ASSERT_TRUE(
            (static_cast<std::int64_t>(vertices.size()) - static_cast<std::int64_t>(edges.size()) +
                 static_cast<std::int64_t>(grid.cells().size()) ==
             2)
        ) << "Globe Euler characteristic is not two";
        for (const auto& [edge, count] : edges)
            ASSERT_TRUE((count == 2)) << "A globe edge is not shared by exactly two cells";
        std::vector<bool> reached(grid.cells().size());
        std::vector<GlobeCellId> queue{0};
        reached[0] = true;
        for (std::size_t i = 0; i < queue.size(); ++i)
            for (const auto other : grid.cell(queue[i]).neighbours)
                if (!reached[other]) {
                    reached[other] = true;
                    queue.push_back(other);
                }
        ASSERT_TRUE((queue.size() == grid.cells().size())) << "The globe contains disconnected cells";
        const auto stride = std::max<std::size_t>(1, grid.cells().size() / 31);
        for (std::size_t i = 0; i < grid.cells().size(); i += stride) {
            const auto p = grid.cell(static_cast<GlobeCellId>(i)).centre;
            ASSERT_TRUE((grid.nearest(p) == i)) << "Globe picking does not recover cell centres";
            const auto opposite = grid.cell(grid.nearest({-p.x, -p.y, -p.z})).centre;
            near(dot(p, opposite), -1, "Globe antipodes are not geometrically consistent");
        }
        const GlobeGrid replay(level);
        for (const auto& cell : grid.cells()) {
            const auto& again = replay.cell(cell.id);
            ASSERT_TRUE((cell.centre == again.centre && cell.corners == again.corners && cell.neighbours == again.neighbours))
                << "Globe IDs or polygons changed during deterministic replay";
        }
        for (const auto latitude : std::array{-80., -60., -30., 0., 30., 60., 80.}) {
            const auto west = grid.nearest(globe_direction(latitude, -179.999999));
            const auto east = grid.nearest(globe_direction(latitude, 179.999999));
            ASSERT_TRUE((west == east || std::ranges::find(grid.cell(west).neighbours, east) != grid.cell(west).neighbours.end()))
                << "Date-line coordinates introduced a discontinuity into globe adjacency";
        }
    }

    void coordinates() {
        for (const auto latitude : std::array{-89., -45., 0., 45., 89.})
            for (const auto longitude : std::array{-179., -90., 0., 90., 179.}) {
                const auto direction = globe_direction(latitude, longitude);
                const auto geographic = globe_lat_lon(direction);
                near(geographic.latitude_degrees, latitude, "Globe latitude did not round-trip");
                near(geographic.longitude_degrees, longitude, "Globe longitude did not round-trip");
                const auto repeated = globe_direction(latitude, longitude + 720);
                near(dot(direction, repeated), 1, "Globe longitude does not wrap geometrically");
            }
        const auto origin = globe_raster_cell(globe_direction(0, 0), 8, 4);
        ASSERT_TRUE((origin.column == 4 && origin.row == 2 && origin.index == 20)) << "Globe source raster origin is wrong";
        const auto west = globe_raster_cell(globe_direction(0, -180), 8, 4);
        const auto east = globe_raster_cell(globe_direction(0, 180), 8, 4);
        ASSERT_TRUE((west.column == 0 && east.column == 0 && west.index == east.index))
            << "Source raster date-line canonicalization failed";
        ASSERT_TRUE((globe_raster_cell({0, 1, 0}, 8, 4).row == 0 && globe_raster_cell({0, -1, 0}, 8, 4).row == 3))
            << "Source raster pole sampling escaped the image";
        const auto huge = globe_raster_cell({0, -1, 0}, UINT32_MAX, UINT32_MAX);
        ASSERT_TRUE((huge.index == static_cast<std::uint64_t>(huge.row) * UINT32_MAX + huge.column)) << "Source raster index overflowed";
        rejects<std::invalid_argument>(
            [] { GlobeGrid invalid(GlobeGrid::max_subdivision + 1); }, "Unsupported globe subdivision was accepted"
        );
        rejects<std::out_of_range>([] { static_cast<void>(GlobeGrid{}.cell(12)); }, "Invalid globe cell ID was accepted");
        rejects<std::invalid_argument>([] { static_cast<void>(GlobeGrid{}.nearest({})); }, "Zero picking direction was accepted");
        rejects<std::invalid_argument>(
            [] { static_cast<void>(globe_lat_lon({std::numeric_limits<double>::infinity(), 0, 0})); }, "Infinite direction was accepted"
        );
        rejects<std::invalid_argument>([] { static_cast<void>(globe_direction(91, 0)); }, "Invalid globe latitude was accepted");
        rejects<std::invalid_argument>(
            [] { static_cast<void>(globe_direction(0, std::numeric_limits<double>::quiet_NaN())); }, "Invalid globe longitude was accepted"
        );
        rejects<std::invalid_argument>([] { static_cast<void>(globe_raster_cell({1, 0, 0}, 0, 4)); }, "Empty source raster was accepted");
    }
}

TEST(globe_grid, subdivision_0) {
    topology(0);
}

TEST(globe_grid, subdivision_1) {
    topology(1);
}

TEST(globe_grid, subdivision_2) {
    topology(2);
}

TEST(globe_grid, subdivision_3) {
    topology(3);
}

TEST(globe_grid, subdivision_4) {
    topology(4);
}

TEST(globe_grid, subdivision_5) {
    topology(5);
}

TEST(globe_grid, coordinates) {
    coordinates();
}
