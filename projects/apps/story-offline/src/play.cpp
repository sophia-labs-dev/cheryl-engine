#include "cli.h"
#include "play-internal.h"

#include <stdexcept>

namespace OfflineStory {
    namespace {
        bool space(char c) {
            return c == ' ' || c == '\t' || c == '\r';
        }
        std::string_view trim(std::string_view s) {
            while (!s.empty() && space(s.front()))
                s.remove_prefix(1);
            while (!s.empty() && space(s.back()))
                s.remove_suffix(1);
            return s;
        }
        enum class Line { Ready, Eof, Limit, Invalid, Io };
        Line read_line(std::istream& in, std::array<char, 256>& bytes, std::size_t cap, std::size_t& size) {
            size = 0;
            try {
                while (true) {
                    const auto c = in.get();
                    if (c == std::char_traits<char>::eof())
                        return in.bad() || (!in.eof() && in.fail()) ? Line::Io : Line::Eof;
                    if (c == '\n')
                        return valid_utf8({bytes.data(), size}, true) ? Line::Ready : Line::Invalid;
                    if (size == cap)
                        return Line::Limit; // At most cap+1 detection bytes, no draining.
                    if (static_cast<unsigned char>(c) < 32 && c != '\t' && c != '\r')
                        return Line::Invalid;
                    if (c == 127)
                        return Line::Invalid;
                    bytes[size++] = static_cast<char>(c);
                }
            } catch (const std::exception&) {
                return Line::Io;
            }
        }
        struct Output {
            std::ostream& out;
            std::ostream& err;
            std::size_t cap, used = 0;
            PlayExit failure = PlayExit::Complete;
            bool emit(std::string_view s, bool diagnostic = false) {
                if (s.size() > cap - used) {
                    failure = PlayExit::Limit;
                    return false;
                }
                used += s.size(); // Conservative charge even on a partial failed write.
                try {
                    auto& stream = diagnostic ? err : out;
                    stream.write(s.data(), static_cast<std::streamsize>(s.size()));
                    if (!stream) {
                        failure = PlayExit::Io;
                        return false;
                    }
                } catch (const std::exception&) {
                    failure = PlayExit::Io;
                    return false;
                }
                return true;
            }
            bool prompt() {
                if (!emit("> "))
                    return false;
                try {
                    out.flush();
                    if (!out) {
                        failure = PlayExit::Io;
                        return false;
                    }
                } catch (const std::exception&) {
                    failure = PlayExit::Io;
                    return false;
                }
                return true;
            }
            PlayExit finish(PlayExit status) {
                try {
                    out.flush();
                    if (!out)
                        return PlayExit::Io;
                    err.flush();
                    if (!err)
                        return PlayExit::Io;
                } catch (const std::exception&) {
                    return PlayExit::Io;
                }
                return status;
            }
            PlayExit stop(PlayExit reason, std::string_view message) {
                // Diagnostics share the same cap; an exhausted/broken stream is never retried.
                if (reason != PlayExit::Io && message.size() <= cap - used)
                    emit(message, true);
                return failure == PlayExit::Io ? PlayExit::Io : finish(reason);
            }
        };
        std::string_view rejection(const PlayError& e) {
            if (e.kind == PlayRefusal::Unknown)
                return "Unknown choice. Use a displayed choice ID.\n";
            if (e.kind == PlayRefusal::Phase)
                return "Choice refused: that offer belongs to another scene.\n";
            if (e.owner == D::SessionError::Unavailable)
                return "Choice refused: unavailable right now. No action was taken.\n";
            return "Choice refused: that offer is no longer current. Use show.\n";
        }
    }
    std::string_view play_help() noexcept {
        return "Commands: choose ID, show, help, approach, step-away, quit.\nChoose only an offered ID. Close the bargain explicitly, then approach the handoff.\n";
    }
    PlayExit run_play(PlayDriver& driver, std::istream& input, std::ostream& out, std::ostream& err, const PlayLimits& limits) {
        Output io{out, err, limits.output_bytes};
        for (auto field : {&PlayLimits::commands, &PlayLimits::line_bytes, &PlayLimits::output_bytes, &PlayLimits::frame_bytes})
            if (limits.*field > maximum_play_limits.*field)
                return io.stop(PlayExit::Limit, "Play stopped: invalid limits.\n");
        const auto display = [&]() { return io.emit(driver.render(limits.frame_bytes)); };
        try {
            if (!io.emit("You paid 3 coins to cross by ferry and showed your fare record at the quay.\n"))
                return io.failure;
            if (!io.emit(play_help()) || !display())
                return io.failure;
            for (std::size_t count = 0;; ++count) {
                if (driver.phase() == PlayPhase::Complete) {
                    if (!io.emit("Encounter finished.\n"))
                        return io.failure;
                    return io.finish(PlayExit::Complete);
                }
                if (count == limits.commands)
                    return io.stop(PlayExit::Limit, "Play stopped: command limit.\n");
                if (!io.prompt())
                    return io.failure;
                std::array<char, 256> line;
                std::size_t size = 0;
                const auto read = read_line(input, line, limits.line_bytes, size);
                if (read == Line::Io)
                    return PlayExit::Io;
                if (read == Line::Limit || read == Line::Invalid)
                    return io.stop(PlayExit::Limit, "Play stopped: oversized or malformed input line.\n");
                if (read == Line::Eof) {
                    if (!io.emit("Play ended early; no choice is selected automatically.\n"))
                        return io.failure;
                    return io.finish(PlayExit::Early);
                }
                const auto command = trim(std::string_view(line.data(), size));
                if (command == "quit") {
                    if (!io.emit("Play ended early; no choice is selected automatically.\n"))
                        return io.failure;
                    return io.finish(PlayExit::Early);
                }
                if (command == "help") {
                    if (!io.emit(play_help()))
                        return io.failure;
                    if (driver.language() &&
                        !io.emit(
                            "Language help: assist scene|ID shows only a current authored unit in the primary language when enabled.\n"
                        ))
                        return io.failure;
                    continue;
                }
                if (driver.language() && (command == "assist" || command.starts_with("assist ") || command.starts_with("assist\t"))) {
                    const auto help = driver.assist(command.size() > 6 ? trim(command.substr(6)) : std::string_view{});
                    if (!io.emit(
                            help ? std::string_view(*help) : "Assistance refused: enable --assist and use scene or a current choice ID.\n"
                        ))
                        return io.failure;
                    continue;
                }
                if (command == "show") {
                    if (!driver.refresh())
                        return io.stop(PlayExit::Failure, "Play stopped: cannot inspect this owner.\n");
                    if (!display())
                        return io.failure;
                    continue;
                }
                if (command == "approach" || command == "step-away") {
                    if (!driver.presence(command == "approach")) {
                        if (!io.emit(
                                driver.phase() == PlayPhase::Aftermath ? "Presence refused: this scene has no handoff event.\n"
                                                                       : "Presence refused: close the bargain first.\n"
                            ))
                            return io.failure;
                        continue;
                    }
                    if (!display())
                        return io.failure;
                    continue;
                }
                if (!command.starts_with("choose ") && !command.starts_with("choose\t")) {
                    if (!io.emit("Unknown command. Use help or choose ID.\n"))
                        return io.failure;
                    continue;
                }
                auto id = trim(command.substr(6));
                if (id.empty() || id.find_first_of(" \t\r") != std::string_view::npos) {
                    if (!io.emit("Usage: choose ID.\n"))
                        return io.failure;
                    continue;
                }
                auto resolved = driver.resolve(id);
                if (!resolved) {
                    if (!io.emit(rejection(resolved.error())))
                        return io.failure;
                    continue;
                }
                auto applied = driver.apply(*resolved);
                if (!applied) {
                    if (applied.error().owner == D::SessionError::Faulted || applied.error().owner == D::SessionError::Busy ||
                        applied.error().owner == D::SessionError::MovedFrom)
                        return io.stop(PlayExit::Failure, "Play stopped: owner unavailable.\n");
                    if (!io.emit(rejection(applied.error())))
                        return io.failure;
                    continue;
                }
                if (!display())
                    return io.failure;
                if (driver.phase() == PlayPhase::Bargain && driver.offer().kind == D::NodeKind::Terminal) {
                    if (!driver.advance())
                        return io.stop(PlayExit::Failure, "Play stopped: follow-up preparation failed.\n");
                    if (!display())
                        return io.failure;
                }
                if (driver.phase() == PlayPhase::AftermathPending) {
                    if (!driver.advance_aftermath())
                        return io.stop(PlayExit::Failure, "Play stopped: aftermath preparation failed.\n");
                    if (!display())
                        return io.failure;
                }
            }
        } catch (const FrameLimit&) {
            return io.stop(PlayExit::Limit, "Play stopped: display limit.\n");
        } catch (const std::exception&) {
            return io.stop(PlayExit::Failure, "Play stopped: preparation or observation failed; prior actions may have committed.\n");
        }
    }
    int play(
        std::uint64_t seed,
        std::istream& in,
        std::ostream& out,
        std::ostream& err,
        std::optional<LanguageProfile> profile,
        bool with_aftermath
    ) {
        try {
            auto driver = PlayDriver::start(seed, with_aftermath);
            if (!driver)
                return static_cast<int>(PlayExit::Failure);
            if (profile && !driver->set_language(*profile))
                return static_cast<int>(PlayExit::Failure);
            return static_cast<int>(run_play(*driver, in, out, err));
        } catch (const std::exception&) {
            return static_cast<int>(PlayExit::Failure);
        }
    }
}
