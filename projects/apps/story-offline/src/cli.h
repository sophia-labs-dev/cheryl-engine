#pragma once

#include <cheryl/storytelling/play.h>
#include <istream>

namespace OfflineStory {
    int run(std::ostream&, std::string_view set, std::string_view action, std::size_t flavour, std::string_view mode);

    int run_watch(
        std::ostream&,
        std::string_view set,
        std::string_view ferry_action,
        std::string_view action,
        std::size_t flavour,
        std::string_view mode
    );

    void print_relief(std::ostream&, const ReliefState&);

    int run_bargain(
        std::ostream&,
        std::string_view configuration,
        std::string_view prior,
        std::string_view route,
        std::size_t flavour,
        std::string_view mode
    );

    int run_selected(std::ostream&, std::uint64_t, std::string_view profile, std::string_view route);

    void print_payoff(std::ostream&, const PayoffState&);

    int run_payoff(std::ostream&, std::uint64_t, std::string_view prior, std::string_view route, std::string_view mode);

    struct PlayLimits {
        std::size_t commands = 64, line_bytes = 256, output_bytes = 65536, frame_bytes = 16384;
    };
    inline constexpr PlayLimits maximum_play_limits{};
    enum class PlayExit { Complete = 0, Early = 1, Usage = 2, Limit = 3, Io = 4, Failure = 5 };
    std::string_view play_help() noexcept;
    PlayExit run_play(PlayDriver&, std::istream&, std::ostream&, std::ostream&, const PlayLimits& = {});
    int play(std::uint64_t, std::istream&, std::ostream&, std::ostream&, std::optional<LanguageProfile> = {}, bool with_aftermath = false);
}
