#pragma once

namespace CE::Math {
    // Plain CPU coordinates. Callers choose axes and units; no rendering or
    // world-generation owner is retained by these values.
    struct Point2D {
        double x = 0, y = 0;
        bool operator==(const Point2D&) const = default;
    };

    // Edge coordinates in the same frame as Point2D. An all-zero value is empty;
    // operations accepting bounds define their own validation/edge inclusion.
    struct Bounds2D {
        double min_x = 0, min_y = 0, max_x = 0, max_y = 0;
        bool operator==(const Bounds2D&) const = default;
    };
}
