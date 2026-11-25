#include <cheryl/magic.h>

#include "consumer-input.h"

#include <iostream>

int main() {
    try {
        Magic::Catalog catalog;
        catalog.operations.push_back({Magic::Primitive::Heal, "consumer.heal"});
        auto compiled = Magic::compile(Consumer::heal_source, catalog);
        Consumer::require(compiled.has_value(), "Caller-authored spell did not compile");
        auto host = Magic::Reference::ReferenceHost::create(catalog).value();
        const auto caster = host->add_actor({{225, 0}, 100, 100, 100, 1000, false, true, true}).value();
        const auto target = host->add_actor({{250, 0}, 50, 100, 0, 1000, true, true, false}).value();
        const Magic::Reference::Request request{caster, target, std::nullopt};
        const auto before = host->snapshot();
        const auto preview = host->preview(*compiled, request).value();
        Consumer::require(preview.mana_cost == 10 && host->snapshot() == before, "Preview mutated the reference host");
        const auto ticket = host->prepare(*compiled, request).value();
        const auto observation = host->release(ticket).value();
        const auto after = host->snapshot();
        Consumer::require(after.actors[caster.slot].data.mana == 90 &&
                              after.actors[target.slot].data.health == 62 && after.actions_issued == 1 &&
                              observation->before == before && observation->after == after,
                          "Reference-host release did not retain the expected effect");
        const auto checkpoint = host->checkpoint().value();
        host->restore(checkpoint).value();
        Consumer::require(host->snapshot() == after, "Reference-host checkpoint did not restore");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
