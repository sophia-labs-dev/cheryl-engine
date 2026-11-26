#pragma once

#include <cheryl/core/logging/types.h>
#include <cheryl/export.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace CE::Logging {
    enum class RecordSource { Logger, Stdout, Stderr };

    /** Owned frontend observation, independent of asynchronous file/stdio completion. */
    struct Record {
        std::uint64_t sequence = 0;
        std::chrono::system_clock::time_point time;
        Level level = Level::info;
        std::string logger, message;
        RecordSource source = RecordSource::Logger;
    };

    struct RecordSnapshot {
        std::vector<Record> records;
        std::uint64_t latest_sequence = 0;
        std::size_t dropped_records = 0, truncated_records = 0;
    };

    namespace Detail {
        struct RecordBufferState;
    }

    /** Thread-safe bounded destination for every open Cheryl logger. Construct
     * before producers to retain startup output. Compilation and logger gates
     * still apply; file/stdio gates and queue loss do not affect this destination.
     * No callbacks execute, and destruction never waits for the logging backend.
     */
    class CE_TYPE_API RecordBuffer {
        std::shared_ptr<Detail::RecordBufferState> state_;
    public:
        CE_API explicit RecordBuffer(std::size_t record_capacity = 512, std::size_t byte_capacity = 65536, std::size_t record_bytes = 4096);
        CE_API ~RecordBuffer();
        RecordBuffer(const RecordBuffer&) = delete;
        RecordBuffer& operator=(const RecordBuffer&) = delete;
        /** Copy retained records after the given local sequence. Counters include
         * evictions/allocation loss and per-record text truncation since creation.
         * The returned snapshot owns its strings; concurrent writes may follow it.
         */
        [[nodiscard]] CE_API RecordSnapshot snapshot(std::uint64_t after = 0) const;
        /** Append directly to this destination without changing logger admission. */
        CE_API void append(Level level, std::string_view logger, std::string_view message,
                           RecordSource source = RecordSource::Logger) noexcept;
    };
}
