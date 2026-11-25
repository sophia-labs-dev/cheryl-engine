#include <cheryl/living-world/host/host.h>
#include <cheryl/living-world/language/practice.hpp>
#include <cheryl/living-world/magic/authoring/authoring.h>
#include <cheryl/living-world/recovery/paired.h>
#include <cheryl/living-world/story/scene/scene.h>
#if CHERYL_HAS_LIVING_WORLD_CONSOLE
#include <cheryl/living-world/tools/console/fixture.h>
#include <cheryl/living-world/tools/scenarios/runner.h>
#endif

#include "consumer-input.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

#if CHERYL_HAS_LIVING_WORLD_CONSOLE
namespace {
    namespace Scenarios = CE::LivingWorld::Scenarios;
    namespace Script = CE::Tools::Console::Scenario;
    class CallerDirectory {
        std::filesystem::path root_;
    public:
        explicit CallerDirectory(const std::filesystem::path& parent) {
            std::filesystem::create_directories(parent);
            root_ = parent / ("run-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            Consumer::require(std::filesystem::create_directory(root_), "Could not create caller-owned scenario directory");
        }
        ~CallerDirectory() {
            std::error_code ignored;
            std::filesystem::remove_all(root_, ignored);
        }
        const std::filesystem::path& root() const { return root_; }
    };
    class CallerIo {
        CE::Workers::Pool pool_{1};
    public:
        std::shared_ptr<Scenarios::IoService> io = std::make_shared<Scenarios::IoService>(pool_.make_group());
        ~CallerIo() {
            io->close_admission();
            io->settle();
            pool_.shutdown();
        }
    };
    void write(const std::filesystem::path& path, std::string_view source) {
        std::ofstream output(path, std::ios::binary);
        output << source;
        output.close();
        Consumer::require(static_cast<bool>(output), "Could not write caller-owned scenario input");
    }
    int complete(Scenarios::Job& job) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (job.disposition() == Script::Disposition::Running && std::chrono::steady_clock::now() < deadline) {
            static_cast<void>(job.step());
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Consumer::require(job.disposition() != Script::Disposition::Running, "Scenario completion watchdog expired");
        return job.batch_exit();
    }
    void caller_scenarios(const std::filesystem::path& parent) {
        CallerDirectory directory(parent);
        const auto scripts = directory.root() / "scripts";
        const auto assets = directory.root() / "assets";
        const auto output = directory.root() / "output";
        for (const auto& root : {scripts, assets, output})
            Consumer::require(std::filesystem::create_directory(root), "Could not create caller-owned input/output root");
        write(assets / "S1.verse", Consumer::heal_source);
        write(scripts / "heal.console", R"(script.version 1
fixture.load contact-heal-v1
magic.cast S1 target=marin -> attempt
retry $attempt -> duplicate
await $attempt max_steps=4 -> outcome
expect $outcome.gain == 8
observe actor.read marin -> target
expect $target.health == 20
finish
)");
        CallerIo lane;
        const auto config = [&](std::string run) {
            Scenarios::Config value(assets);
            value.script_root = scripts;
            value.output_root = output;
            value.script = "heal.console";
            value.run_id = std::move(run);
            value.build_id = "installed-sdk-consumer";
            value.io = lane.io;
            return value;
        };
        Scenarios::Job accepted(config("accepted"));
        Consumer::require(complete(accepted) == 0 && accepted.fixture() && accepted.durable(),
                          "Installed scenario did not complete from caller-owned inputs");
        Consumer::require(Scenarios::completed_report(output, "accepted", accepted.source_id(), "installed-sdk-consumer"),
                          "Installed scenario did not publish a successful identified report");
        const auto* world = accepted.fixture();
        Consumer::require(world->host->actor(world->access, world->host->entity(2))->health == 20 &&
                              world->host->actor(world->access, world->host->entity(1))->reserve == 7,
                          "Caller scenario did not retain one exact paid heal");
        auto redirected = config("redirected");
        redirected.asset_root = scripts;
        Scenarios::Job denied(std::move(redirected));
        Consumer::require(complete(denied) != 0 && denied.fixture() == nullptr && denied.durable() &&
                              !Scenarios::completed_report(output, "redirected", denied.source_id(), "installed-sdk-consumer"),
                          "Scenario root redirection admitted an effect or successful report");
        Consumer::require(world->host->actor(world->access, world->host->entity(1))->reserve == 7,
                          "Rejected scenario changed the independent completed world");
    }
}
#endif

int main(int argc, char** argv) {
    try {
        Consumer::require(argc == 2, "Expected a caller-owned scenario directory");
        static_cast<void>(argv);
        namespace Living = CE::LivingWorld;
        Living::Language::PracticeSession language;
        std::ostringstream lesson;
        Consumer::require(language.command("discover", lesson) &&
                              language.stage() == Living::Language::PracticeStage::PredictEnglish,
                          "Language practice did not present the caller lesson");
        Consumer::require(language.command("respond fire ring | ring | dimensions remain unresolved", lesson) &&
                              language.stage() == Living::Language::PracticeStage::PredictFrench &&
                              language.responses().size() == 1 && language.responses()[0].phrase_and_head_match,
                          "Language practice did not retain the caller prediction");
        Magic::Catalog catalog;
        catalog.operations.push_back({Magic::Primitive::Heal, "consumer.heal"});
        auto compiled = Magic::compile(Consumer::heal_source, catalog);
        Consumer::require(compiled.has_value(), "Caller-authored joined-world spell did not compile");
        Living::Host host(catalog, *compiled);
        const auto player = host.grant(host.entity(1));
        Living::MagicAuthoring authoring(host, player);
        Consumer::require(authoring.edit(Consumer::heal_source).value()->state == Living::DraftState::Accepted,
                          "Joined-world authoring did not retain the caller spell");
        Living::Scene scene(host, player, host.entity(2));
        scene.request(scene.display().offer.value()).value();
        const auto applied = scene.process().value();
        Consumer::require(applied.state == Living::Disposition::Applied && applied.gain == 8,
                          "Joined scene did not settle the exact heal action");
        const auto cut = Living::Recovery::capture(host, scene).value();
        auto restored = Living::Recovery::restore(cut, host, player).value();
        const auto access = restored.host().grant(restored.host().entity(1));
        Consumer::require(restored.host().actor(access, restored.host().entity(2))->health == 20,
                          "Joined recovery lost the applied heal");
        static_cast<void>(restored.host().deliver());
        restored.scene().refresh().value();
        Consumer::require(restored.scene().state() == Living::SceneState::Helped,
                          "Recovered scene did not present its retained outcome");
#if CHERYL_HAS_LIVING_WORLD_CONSOLE
        auto practice = Living::Console::practice(catalog, *compiled);
        auto client = practice.console->open(Living::Console::Mode::Gameplay);
        Consumer::require(practice.host->actor(practice.access, practice.host->entity(2))->health == 12,
                          "Console practice did not construct independent caller-owned state");
        Consumer::require(!practice.console->registry().commands(client->context()).empty(), "Console adapter did not register commands");
        namespace Core = CE::Tools::Console;
        const auto request = Core::bind_text(practice.console->registry(), client->context(), "magic.cast S1 marin").value();
        auto& session = client->session();
        static_cast<void>(session.submit(1, request).value());
        session.pump().value();
        session.pump().value();
        Consumer::require(session.lookup(1).value()->stage == Core::Stage::Succeeded &&
                              practice.host->actor(practice.access, practice.host->entity(2))->health == 20 &&
                              practice.host->actor(practice.access, practice.host->entity(1))->reserve == 7,
                          "Installed Console adapter did not complete the caller heal");
        static_cast<void>(session.submit(1, request).value());
        Consumer::require(practice.host->actor(practice.access, practice.host->entity(1))->reserve == 7,
                          "Console retry repeated the paid effect");
        caller_scenarios(argv[1]);
        client->close();
        practice.console->close();
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
