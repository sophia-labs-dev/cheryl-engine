#pragma once

#include <cheryl/export.h>

#include "payoff.h"
#include "language.h"
#include "aftermath.h"
#include <istream>

namespace OfflineStory {
    enum class PlayPhase { Bargain, Payoff, Complete, AftermathPending, Aftermath };
    struct PlayChoice {
        PlayPhase phase;
        D::Selection selection;
    };
    enum class PlayRefusal { Unknown, Phase, Owner };
    struct PlayError {
        PlayRefusal kind;
        std::optional<D::SessionError> owner;
    };
    struct PlayProbe; // Test-only friend; no host/debug command is exposed by the terminal protocol.
    class CE_TYPE_API PlayDriver {
        SelectedBargainHandle selected_;
        BargainEncounter bargain_;
        PayoffHandle payoff_content_;
        std::optional<PayoffEncounter> payoff_;
        D::View offer_;
        PlayPhase phase_ = PlayPhase::Bargain;
        std::array<std::uint64_t, 2> preparation_effects_;
        std::optional<RetainedLanguage> language_;
        bool with_aftermath_ = false;
        std::optional<AftermathEncounter> aftermath_;
        std::optional<RetainedLanguage> aftermath_language_;
        PlayDriver(SelectedBargainHandle, BargainEncounter, D::View, std::array<std::uint64_t, 2>);
        friend struct PlayProbe;
    public:
        PlayDriver(PlayDriver&&) noexcept = default;
        PlayDriver& operator=(PlayDriver&&) noexcept = default;
        static CE_STORYTELLING_API std::expected<PlayDriver, Error> start(std::uint64_t, bool with_aftermath = false);
        const D::View& offer() const noexcept { return offer_; }
        PlayPhase phase() const noexcept { return phase_; }
        const SelectedBargainHandle& selected() const noexcept { return selected_; }
        CE_STORYTELLING_API std::string_view speaker() const noexcept;
        CE_STORYTELLING_API std::expected<PlayChoice, PlayError> resolve(std::string_view) const;
        CE_STORYTELLING_API std::expected<void, PlayError> apply(const PlayChoice&);
        CE_STORYTELLING_API std::expected<void, D::SessionError> refresh();
        CE_STORYTELLING_API std::expected<void, Error> advance(); // Only a real completed bargain can prepare its one payoff.
        CE_STORYTELLING_API std::expected<void, Error> advance_aftermath();
        CE_STORYTELLING_API std::expected<void, Error> presence(bool);
        CE_STORYTELLING_API std::expected<void, LanguageError> set_language(const LanguageProfile&);
        const std::optional<RetainedLanguage>& language() const noexcept { return language_; }
        const std::optional<RetainedLanguage>& aftermath_language() const noexcept { return aftermath_language_; }
        CE_STORYTELLING_API std::expected<std::string, LanguageError> assist(std::string_view) const;
        CE_STORYTELLING_API std::string
        render(std::size_t frame_bytes = 16384) const; // Bounded, pure presentation of the retained offer/state.
    };
}
