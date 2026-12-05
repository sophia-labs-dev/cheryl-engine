#include <cheryl/core/logging/record-buffer.h>
#include <internals/exceptions.h>

#include "record-buffer-internal.h"
#include <cheryl/core/logging/backend-guard.h>

#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>

namespace CE::Logging::Detail {
    struct RecordBufferState {
        std::mutex mutex;
        std::deque<Record> records;
        std::size_t record_capacity, byte_capacity, record_bytes, bytes = 0;
        std::uint64_t sequence = 0;
        std::size_t dropped = 0, truncated = 0;

        RecordBufferState(std::size_t count, std::size_t capacity, std::size_t record)
        : record_capacity(count), byte_capacity(capacity), record_bytes(std::min(record, capacity)) {}

        void append(Level level, std::string_view logger, std::string_view message, RecordSource source = RecordSource::Logger) noexcept {
            const std::lock_guard lock(mutex);
            const auto next = ++sequence;
            try {
                // Keep both owned strings within the configured per-record budget.
                const auto prefix = [](std::string_view text, std::size_t limit) {
                    auto count = std::min(text.size(), limit);
                    while (count && count < text.size() && (static_cast<unsigned char>(text[count]) & 0xc0) == 0x80)
                        --count;
                    return count;
                };
                const auto logger_bytes = prefix(logger, std::min(std::size_t{256}, record_bytes));
                const auto message_bytes = prefix(message, record_bytes - logger_bytes);
                Record record{
                    next, std::chrono::system_clock::now(), level, std::string{logger.substr(0, logger_bytes)},
                    std::string{message.substr(0, message_bytes)}, source
                };
                const auto size = record.logger.size() + record.message.size();
                // Allocate before evicting so a failed allocation retains useful history.
                records.push_back(std::move(record));
                bytes += size;
                if (logger_bytes != logger.size() || message_bytes != message.size())
                    ++truncated;
                while (records.size() > record_capacity || bytes > byte_capacity) {
                    bytes -= records.front().logger.size() + records.front().message.size();
                    records.pop_front();
                    ++dropped;
                }
            } catch (...) {
                ++dropped;
            }
        }
    };

    namespace {
        struct BufferRegistry;
        constinit std::atomic<BufferRegistry*> published{nullptr};
        thread_local bool accessing_buffer = false;

        struct BufferAccess {
            bool previous = accessing_buffer;
            BufferAccess() { accessing_buffer = true; }
            ~BufferAccess() { accessing_buffer = previous; }
        };

        struct BufferRegistry {
            std::mutex mutex;
            std::vector<std::weak_ptr<RecordBufferState>> buffers;
            BufferRegistry() { published.store(this, std::memory_order_release); }
            ~BufferRegistry() { published.store(nullptr, std::memory_order_release); }
        };

        BufferRegistry& registry() {
            static BufferRegistry value;
            return value;
        }
    }

    bool record_buffer_active() noexcept {
        if (accessing_buffer)
            return false;
        try {
            auto* shared = published.load(std::memory_order_acquire);
            if (!shared)
                return false;
            const std::lock_guard lock(shared->mutex);
            return std::ranges::any_of(shared->buffers, [](const auto& buffer) { return !buffer.expired(); });
        } catch (...) {
            return false;
        }
    }

    void capture_record(Level level, std::string_view logger, std::string_view message) noexcept {
        if (accessing_buffer)
            return;
        const BufferAccess access;
        try {
            auto* shared = published.load(std::memory_order_acquire);
            if (!shared)
                return;
            // Buffer access never takes the registry lock in the reverse order.
            // Retaining each state protects in-flight writes after facade release.
            const std::lock_guard lock(shared->mutex);
            std::erase_if(shared->buffers, [&](const auto& entry) {
                if (const auto buffer = entry.lock()) {
                    buffer->append(level, logger, message);
                    return false;
                }
                return true;
            });
        } catch (...) {}
    }
}

namespace CE::Logging {
    RecordBuffer::RecordBuffer(std::size_t record_capacity, std::size_t byte_capacity, std::size_t record_bytes) {
        Detail::reject_backend_reentry("construct a record buffer");
        const Detail::BufferAccess access;
        if (!record_capacity || !byte_capacity || !record_bytes)
            throw Exceptions::invalid_args(CE_HERE, "Record buffer limits must be positive");
        state_ = std::make_shared<Detail::RecordBufferState>(record_capacity, byte_capacity, record_bytes);
        auto& shared = Detail::registry();
        const std::lock_guard lock(shared.mutex);
        std::erase_if(shared.buffers, [](const auto& entry) { return entry.expired(); });
        shared.buffers.push_back(state_);
    }

    RecordBuffer::~RecordBuffer() = default;

    void RecordBuffer::append(Level level, std::string_view logger, std::string_view message, RecordSource source) noexcept {
        if (Detail::accessing_buffer)
            return;
        const Detail::BufferAccess access;
        state_->append(level, logger, message, source);
    }

    RecordSnapshot RecordBuffer::snapshot(std::uint64_t after) const {
        // Allocation hooks that log cannot recurse into this buffer while its
        // snapshot/capture mutex is held.
        const Detail::BufferAccess access;
        const std::lock_guard lock(state_->mutex);
        RecordSnapshot result;
        result.latest_sequence = state_->sequence;
        result.dropped_records = state_->dropped;
        result.truncated_records = state_->truncated;
        for (const auto& record : state_->records)
            if (record.sequence > after)
                result.records.push_back(record);
        return result;
    }
}
