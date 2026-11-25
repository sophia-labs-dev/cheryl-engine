#include <cheryl/living-world/tools/console/fixture.h>

namespace CE::LivingWorld::Console {
    ::Magic::Catalog practice_catalog() {
        ::Magic::Catalog catalog;
        catalog.operations.push_back({::Magic::Primitive::Heal, "heal"});
        return catalog;
    }
    Practice practice(::Magic::Catalog catalog, ::Magic::PlanHandle plan, WorldScope scope) {
        auto host = std::make_shared<Host>(catalog, plan, scope, 20, 3);
        auto access = host->grant(host->entity(1));
        auto console = std::make_shared<Adapter>(host, plan, access);
        return {std::move(catalog), std::move(plan), std::move(host), std::move(access), std::move(console)};
    }
}
