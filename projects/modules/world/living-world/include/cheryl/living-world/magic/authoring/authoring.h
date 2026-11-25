#pragma once

#include <cheryl/export.h>

#include <cheryl/living-world/host/host.h>

#include <array>
#include <string>

namespace CE::LivingWorld {
    enum class DraftState { Accepted, Invalid, Unsupported, Refused };
    struct SpellDraft {
        std::uint64_t id = 0;
        std::string source;
        DraftState state = DraftState::Invalid;
        std::optional<Host::Accepted> accepted;
        std::optional<Host::AcceptanceFailure> failure;
    };
    using SpellDraftHandle = std::shared_ptr<const SpellDraft>;

    class CE_TYPE_API MagicAuthoring final {
        Host& host_;
        Host::Access access_;
        std::array<SpellDraftHandle, 8> drafts_{};
        std::size_t size_ = 0;
        SpellDraftHandle latest_;
    public:
        CE_LIVING_WORLD_API MagicAuthoring(Host& host, Host::Access access) noexcept;
        CE_LIVING_WORLD_API std::expected<SpellDraftHandle, Error> edit(std::string_view source) noexcept;
        CE_LIVING_WORLD_API SpellDraftHandle latest() const noexcept;
        CE_LIVING_WORLD_API std::expected<Host::CastQuote, Error> quote(EntityRef recipient) const noexcept;
        CE_LIVING_WORLD_API std::expected<Action, Error> action(EntityRef recipient);
    };
}
