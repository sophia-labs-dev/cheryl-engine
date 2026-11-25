#include <cheryl/living-world/sites/sites.h>

#include "consumer-input.h"

#include <array>
#include <iostream>

int main() {
    try {
        namespace Sites = CE::LivingWorld::Sites;
        const std::array<ProcGen::Index, 2> extents{5, 4};
        const auto elevation = ProcGen::generate_elevation(extents, {42, 7, 1}, {3, 10, 10},
                                                          ProcGen::elevation_hard_limits).value();
        const auto baseline = Sites::Baseline::generated(1, elevation).value();
        const Sites::Stamp stamp{{1, 1}, baseline, {2, 5, 4, 0, 0}, 7, 4, 1};
        const std::array<Sites::Binding, 3> bindings{{
            {{{1, 1}, 1, 2, 6}, 201, 101},
            {{{1, 1}, 1, 2, 7}, 202, 102},
            {{{1, 1}, 1, 2, 8}, 203, 103}
        }};
        std::array<Sites::ReachFact, 3> facts{{
            {101, Sites::WaterUse::usable, Sites::Reason::supply_available, Sites::Text::from("consumer-measured-flow").value()},
            {102, Sites::WaterUse::not_usable, Sites::Reason::no_supply, Sites::Text::from("consumer-dry-reach").value()},
            {103, Sites::WaterUse::unknown, Sites::Reason::no_measurement, Sites::Text::from("consumer-unmeasured-reach").value()}
        }};
        const auto water = Sites::WaterFacts::make(stamp, bindings, facts).value();
        const ProcGen::SettlementOptions options{3, 0, 0, 1};
        const auto batch = Sites::select_and_assess(elevation, stamp, water, options, ProcGen::settlement_hard_limits).value();
        Consumer::require(batch.achieved() == 3 && batch.count(Sites::Verdict::suitable) == 1 &&
                              batch.count(Sites::Verdict::unsuitable) == 1 && batch.count(Sites::Verdict::unknown) == 1,
                          "Settlement shortlist did not retain caller water evidence");
        Sites::Preserved preserved;
        preserved.town_count = 1;
        preserved.towns[0] = {1, 6, 11, true};
        auto owner = Sites::Owner::create(water, preserved, 19, {9, 2}).value();
        const auto access = owner->access();
        Consumer::require(owner->read(access, batch).value().count(Sites::Verdict::suitable) == 1,
                          "Settlement owner did not admit its current evidence");
        facts[0] = {101, Sites::WaterUse::not_usable, Sites::Reason::supply_lost,
                    Sites::Text::from("consumer-flow-diverted").value()};
        const auto image = owner->capture(access).value();
        const auto change = Sites::Candidate::prepare(image, {{1, 1}, 1, 1}, bindings, facts).value();
        const auto adopted = owner->adopt(access, change).value();
        const auto repeated = owner->adopt(access, change).value();
        Consumer::require(!adopted.existing && repeated.existing && adopted.receipt == repeated.receipt &&
                              adopted.receipt.water_revision == 5 && owner->preserved(access).value() == preserved,
                          "Water adoption repeated or changed a preserved town");
        const auto stale = owner->read(access, batch);
        Consumer::require(!stale && stale.error().reason == Sites::Error::stale, "Old settlement evidence remained current");
        const auto current = owner->capture(access).value();
        const auto reassessed = Sites::select_and_assess(elevation, current.water.stamp(), current.water, options,
                                                         ProcGen::settlement_hard_limits).value();
        Consumer::require(reassessed.count(Sites::Verdict::suitable) == 0 &&
                              reassessed.count(Sites::Verdict::unsuitable) == 2,
                          "Settlement suitability did not reflect the retained water change");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
