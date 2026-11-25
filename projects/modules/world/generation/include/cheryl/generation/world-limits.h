#pragma once

#include "maze.h"

namespace ProcGen {
    // Bounded contiguous-world profile; individual stages also admit their own
    // storage/work budgets and physical-frame constraints before allocation.
    inline constexpr Index world_max_cells = 524'288;
    inline constexpr Index regional_max_axis = 1024;
    inline constexpr double regional_max_extent_metres = 256'000.0;
}
