#pragma once

#include <cheryl/export.h>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace CE::Logging { class RecordBuffer; }

namespace CE::IO {
    enum class StandardStream { Output, Error };

    struct StandardIoOptions {
        bool input = true; ///< Read stdin; an unavailable descriptor reports EOF.
        bool tee_output = true; ///< Also forward captured bytes to inherited destinations.
        std::size_t command_bytes = 4096; ///< Positive payload limit, excluding CRLF; SIZE_MAX is invalid.
        std::size_t command_capacity = 64; ///< Positive maximum retained input lines.
    };

    struct StandardInput {
        std::vector<std::string> lines;
        std::size_t rejected_lines = 0;
        bool end_of_input = false;
    };

    /** One process-wide descriptor capture, retaining the destination through close.
     * Linux captures C, C++ and native stdout/stderr and optionally reads stdin.
     * Other hosts fail construction explicitly. Input is copied, never executed;
     * the caller drains it on its command owner. Oversized/full-queue lines are
     * rejected whole. Output and input queues are bounded. Slow inherited output
     * may lose tee bytes rather than blocking process shutdown.
     * Only flushed C/C++ bytes reach descriptor observation. Capture preserves
     * incomplete UTF-8 tails until the remaining bytes arrive; RecordBuffer limits
     * still apply, and close uses a bounded final drain. take_input() and write()
     * are thread-safe; serialize lifetime transitions with all public calls.
     */
    class CE_TYPE_API StandardStreams final {
        struct State;
        std::unique_ptr<State> state_;

    public:
        CE_API explicit StandardStreams(std::shared_ptr<CE::Logging::RecordBuffer> buffer, StandardIoOptions options = {});
        CE_API ~StandardStreams();
        StandardStreams(const StandardStreams&) = delete;
        StandardStreams& operator=(const StandardStreams&) = delete;
        /** Return owned queued lines and reset the rejection count; EOF is sticky. */
        [[nodiscard]] CE_API StandardInput take_input();
        /** Forward already-retained command output to the original destination. */
        CE_API void write(StandardStream stream, std::string_view text);
        /** Restore descriptors and stop input/output service without awaiting EOF.
         * Idempotent; serialize close/destruction with other public calls.
         */
        CE_API void close() noexcept;
    };
}
