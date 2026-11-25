#pragma once

#include <cheryl/export.h>

#include <cheryl/living-world/tools/console/fixture.h>
#include <cheryl/living-world/tools/scenarios/io.h>
#include <cheryl/tools/console/runtime/runner.h>

namespace CE::LivingWorld::Scenarios {
    struct CE_TYPE_API Config : CE::Tools::Console::Runtime::Config {
    private:
        std::filesystem::path approved_asset_root_;
    public:
        // Trusted composition chooses this root independently of script or command input.
        CE_LIVING_WORLD_CONSOLE_API explicit Config(std::filesystem::path approved_asset_root);
        const std::filesystem::path& approved_asset_root() const noexcept { return approved_asset_root_; }
    };
    CE_LIVING_WORLD_CONSOLE_API CE::Tools::Console::Runtime::Config isolated_config(Config);

    class CE_TYPE_API ContactFixture final : public CE::Tools::Console::Runtime::Fixture {
        Console::Practice practice_;
        std::shared_ptr<Console::Client> gameplay_, diagnostic_;
    public:
        CE_LIVING_WORLD_CONSOLE_API ContactFixture(std::string_view name, std::string_view asset);
        CE_LIVING_WORLD_CONSOLE_API Core::Registry& registry() noexcept override;
        CE_LIVING_WORLD_CONSOLE_API Script::Channels channels() noexcept override;
        CE_LIVING_WORLD_CONSOLE_API std::string report_fields() const override;
        const Console::Practice& practice() const noexcept { return practice_; }
    };

    class CE_TYPE_API Job : public CE::Tools::Console::Runtime::Job {
    public:
        explicit Job(Config config) : CE::Tools::Console::Runtime::Job(isolated_config(std::move(config))) {}
        const Console::Practice* fixture() const noexcept {
            const auto* host = dynamic_cast<const ContactFixture*>(CE::Tools::Console::Runtime::Job::fixture());
            return host ? &host->practice() : nullptr;
        }
    };
}
