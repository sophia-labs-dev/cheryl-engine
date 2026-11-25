#pragma once

#include <cheryl/export.h>

#include <cheryl/living-world/tools/console/adapter.h>

namespace CE::LivingWorld::Console {
    struct Practice {
        ::Magic::Catalog catalog;
        ::Magic::PlanHandle plan;
        std::shared_ptr<Host> host;
        Host::Access access;
        std::shared_ptr<Adapter> console;
    };
    CE_LIVING_WORLD_CONSOLE_API ::Magic::Catalog practice_catalog();
    CE_LIVING_WORLD_CONSOLE_API Practice practice(::Magic::Catalog, ::Magic::PlanHandle, WorldScope scope = {});
}
