#pragma once

#include <cheryl/living-world/tools/console/fixture.h>
#include <consumer/fixture.h>

namespace CE::LivingWorld::Console {
    inline Practice practice(WorldScope scope = {}) {
        auto catalog = practice_catalog();
        auto plan = fixture_plan(catalog);
        return practice(std::move(catalog), std::move(plan), scope);
    }
}
