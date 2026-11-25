#pragma once

#include <cheryl/export.h>

#include <cheryl/tools/console/parser.h>
#include <cheryl/tools/console/session.h>
#include <cheryl/living-world/host/host.h>
#include <cheryl/living-world/magic/authoring/authoring.h>

namespace CE::LivingWorld::Console {
    namespace Core = CE::Tools::Console;
    enum class Mode { Gameplay, PracticeObserver };
    namespace Detail { struct State; class CastWork; }
    class CE_TYPE_API Adapter;
    class CE_TYPE_API Client {
        Core::Authority authority_;
        Core::Context context_;
        Core::Session session_;
        std::vector<std::pair<Core::Handle, EntityRef>> actors_;
        std::vector<std::shared_ptr<Detail::CastWork>> operations_;
        std::shared_ptr<Host> host_;
        std::unique_ptr<MagicAuthoring> authoring_;
        friend class Adapter;
        friend struct Detail::State;
        CE_LIVING_WORLD_CONSOLE_API Client(Mode mode, std::size_t capacity);
    public:
        CE_LIVING_WORLD_CONSOLE_API ~Client();
        Core::Session& session() noexcept { return session_; }
        const Core::Context& context() const noexcept { return context_; }
        CE_LIVING_WORLD_CONSOLE_API void close() noexcept;
    };
    class CE_TYPE_API Adapter {
        std::shared_ptr<Detail::State> state_;
        std::shared_ptr<Core::Registry> registry_;
        std::vector<Core::Registration> registrations_;
        CE_LIVING_WORLD_CONSOLE_API void register_commands();
    public:
        // Trusted composition supplies the same immutable plan used to construct Host.
        CE_LIVING_WORLD_CONSOLE_API Adapter(std::shared_ptr<Host>, ::Magic::PlanHandle, Host::Access);
        Adapter(const Adapter&) = delete;
        Adapter& operator=(const Adapter&) = delete;
        CE_LIVING_WORLD_CONSOLE_API ~Adapter();
        // Trusted composition issues modes. Untrusted callers receive only a Client.
        CE_LIVING_WORLD_CONSOLE_API std::shared_ptr<Client> open(Mode, std::size_t capacity = Core::max_requests);
        Core::Registry& registry() noexcept { return *registry_; }
        CE_LIVING_WORLD_CONSOLE_API void unregister_commands() noexcept;
        CE_LIVING_WORLD_CONSOLE_API void close() noexcept;
    };
}
