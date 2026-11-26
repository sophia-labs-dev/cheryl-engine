#include <cheryl/core/io/standard-streams.h>
#include <cheryl/core/logging/record-buffer.h>

#include "standard-streams-internal.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

#if defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace CE::IO {
#if defined(__linux__)
    namespace Detail {
        namespace {
            class Descriptor {
                int value_ = -1;
            public:
                Descriptor() = default;
                explicit Descriptor(int value) : value_(value) {}
                ~Descriptor() { reset(); }
                Descriptor(const Descriptor&) = delete;
                Descriptor& operator=(const Descriptor&) = delete;
                int get() const noexcept { return value_; }
                void reset(int value = -1) noexcept {
                    if (value_ >= 0)
                        static_cast<void>(::close(value_));
                    value_ = value;
                }
            };

            [[noreturn]] void native_failure(const char* operation) {
                throw std::runtime_error(std::string{operation} + ": " + std::strerror(errno));
            }

            void duplicate(Descriptor& result, int source) {
                result.reset(::fcntl(source, F_DUPFD_CLOEXEC, 3));
                if (result.get() < 0)
                    native_failure("Save standard stream");
            }

            int replace(int source, int destination) noexcept {
                int result;
                do {
                    result = ::dup2(source, destination);
                } while (result < 0 && errno == EINTR);
                return result;
            }

            void pipe(Descriptor& reader, Descriptor& writer) {
                int descriptors[2];
                if (::pipe2(descriptors, O_CLOEXEC) != 0)
                    native_failure("Create standard stream channel");
                reader.reset(descriptors[0]);
                writer.reset(descriptors[1]);
                if (::fcntl(reader.get(), F_SETFL, O_NONBLOCK) != 0)
                    native_failure("Configure standard stream channel");
            }

            struct Destination {
                static constexpr std::size_t capacity = 1024 * 1024;
                Descriptor original, writer;
                std::string pending;
                std::size_t consumed = 0;
                bool socket = false;

                void initialize(int stream, bool input = false) {
                    duplicate(original, stream);
                    struct stat status{};
                    if (::fstat(original.get(), &status) != 0)
                        native_failure("Inspect inherited standard stream");
                    socket = S_ISSOCK(status.st_mode);
                    if (S_ISREG(status.st_mode) || socket) {
                        duplicate(writer, original.get());
                    } else {
                        // Reopening gives pipes/terminals independent nonblocking
                        // flags; fcntl on dup() would alter the inherited owner.
                        const auto path = "/proc/self/fd/" + std::to_string(original.get());
                        writer.reset(::open(path.c_str(), (input ? O_RDONLY : O_WRONLY) | O_NONBLOCK | O_CLOEXEC | O_NOCTTY));
                        if (writer.get() < 0)
                            native_failure("Open nonblocking inherited standard stream");
                    }
                    if (!input)
                        pending.reserve(capacity);
                }

                void flush() noexcept {
                    while (consumed < pending.size()) {
                        const auto size = std::min(std::size_t{4096}, pending.size() - consumed);
                        // Socket writes avoid SIGPIPE; pipe/terminal writes below
                        // are made by the service with SIGPIPE blocked.
                        const auto written = socket
                            ? ::send(writer.get(), pending.data() + consumed, size, MSG_DONTWAIT | MSG_NOSIGNAL)
                            : ::write(writer.get(), pending.data() + consumed, size);
                        if (written > 0) {
                            consumed += static_cast<std::size_t>(written);
                            continue;
                        }
                        if (written < 0 && errno == EINTR)
                            continue;
                        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                            return;
                        pending.clear();
                        consumed = 0;
                        return;
                    }
                    pending.clear();
                    consumed = 0;
                }

                void enqueue(std::string_view text) noexcept {
                    try {
                        if (consumed) {
                            pending.erase(0, consumed);
                            consumed = 0;
                        }
                        pending.append(text.substr(0, capacity - pending.size()));
                    } catch (...) {}
                }
            };

            thread_local bool accessing_route = false;
            struct RouteAccess {
                bool previous = accessing_route;
                RouteAccess() { accessing_route = true; }
                ~RouteAccess() { accessing_route = previous; }
            };

            struct OutputRoute {
                std::mutex mutex;
                std::condition_variable flushed;
                std::array<Destination, 2> destinations;

                void write(bool error, std::string_view text) noexcept {
                    const RouteAccess access;
                    const std::lock_guard lock(mutex);
                    destinations[error ? 1 : 0].enqueue(text);
                }
                bool flush() noexcept {
                    const RouteAccess access;
                    const std::lock_guard lock(mutex);
                    bool pending = false;
                    for (auto& destination : destinations) {
                        destination.flush();
                        pending = pending || !destination.pending.empty();
                    }
                    if (!pending)
                        flushed.notify_all();
                    return pending;
                }
                void wait_flushed() noexcept {
                    std::unique_lock lock(mutex);
                    static_cast<void>(flushed.wait_for(lock, std::chrono::milliseconds(50), [&] {
                        return std::ranges::all_of(destinations, [](const auto& destination) { return destination.pending.empty(); });
                    }));
                }
            };

            std::mutex route_mutex;
            std::shared_ptr<OutputRoute> active_route;
            bool occupied = false;

            std::shared_ptr<OutputRoute> current_route() noexcept {
                const std::lock_guard lock(route_mutex);
                return active_route;
            }

            std::size_t complete_prefix(std::string_view text, std::size_t limit) noexcept {
                auto count = std::min(text.size(), limit);
                if (!count)
                    return 0;
                const auto continuation = [](unsigned char byte) { return (byte & 0xc0) == 0x80; };
                if (count < text.size()) {
                    while (count && continuation(static_cast<unsigned char>(text[count])))
                        --count;
                    return count ? count : std::min(text.size(), limit);
                }
                auto start = count - 1;
                while (start && continuation(static_cast<unsigned char>(text[start])))
                    --start;
                const auto lead = static_cast<unsigned char>(text[start]);
                const std::size_t expected = lead >= 0xc2 && lead <= 0xdf ? 2
                    : lead >= 0xe0 && lead <= 0xef ? 3 : lead >= 0xf0 && lead <= 0xf4 ? 4 : 1;
                return expected > count - start ? start : count;
            }
        }

        bool write_logger_output(bool error, std::string_view text) noexcept {
            if (accessing_route)
                return true;
            const std::lock_guard lock(route_mutex);
            if (active_route) {
                active_route->write(error, text);
                return true;
            }
            return false;
        }

        bool flush_logger_output() noexcept {
            // The service owns native writes so backend threads cannot block on
            // a full inherited destination or receive its SIGPIPE.
            if (accessing_route)
                return true;
            if (const auto route = current_route()) {
                route->wait_flushed();
                return true;
            }
            return false;
        }
    }

    struct StandardStreams::State {
        const pid_t owner = ::getpid();
        std::shared_ptr<CE::Logging::RecordBuffer> buffer;
        StandardIoOptions options;
        std::shared_ptr<Detail::OutputRoute> route;
        std::array<Detail::Descriptor, 2> readers, writers;
        Detail::Descriptor wake_reader, wake_writer;
        Detail::Destination input;
        std::unique_ptr<std::thread> worker;
        std::atomic<bool> stopping = false;
        std::mutex input_mutex;
        StandardInput queued;
        std::string input_line;
        std::array<std::string, 2> utf8_tail;
        std::array<bool, 2> redirected{};
        bool input_discarded = false, input_finished = false, owns_process = false, closed = false;

        State(std::shared_ptr<CE::Logging::RecordBuffer> destination, StandardIoOptions configured)
        : buffer(std::move(destination)), options(configured) {
            if (!buffer || !options.command_bytes || !options.command_capacity ||
                options.command_bytes == std::numeric_limits<std::size_t>::max())
                throw std::invalid_argument("Standard streams require a buffer and positive input limits");
            {
                const std::lock_guard lock(Detail::route_mutex);
                if (Detail::occupied)
                    throw std::runtime_error("Standard streams are already captured in this process");
                Detail::occupied = owns_process = true;
            }
            try {
                route = std::make_shared<Detail::OutputRoute>();
                route->destinations[0].initialize(STDOUT_FILENO);
                route->destinations[1].initialize(STDERR_FILENO);
                for (std::size_t index = 0; index < readers.size(); ++index)
                    Detail::pipe(readers[index], writers[index]);
                Detail::pipe(wake_reader, wake_writer);
                if (::fcntl(wake_writer.get(), F_SETFL, O_NONBLOCK) != 0)
                    Detail::native_failure("Configure standard stream wake channel");
                if (options.input) {
                    try {
                        input.initialize(STDIN_FILENO, true);
                    } catch (const std::runtime_error&) {
                        queued.end_of_input = input_finished = true;
                    }
                }
                std::cout.flush();
                std::cerr.flush();
                if (std::fflush(nullptr) != 0)
                    throw std::runtime_error("Cannot flush standard streams before capture");
                worker = std::make_unique<std::thread>([this] { service(); });
                const std::lock_guard lock(Detail::route_mutex);
                for (std::size_t index = 0; index < readers.size(); ++index) {
                    if (Detail::replace(writers[index].get(), index ? STDERR_FILENO : STDOUT_FILENO) < 0)
                        Detail::native_failure("Capture standard stream");
                    redirected[index] = true;
                }
                Detail::active_route = route;
            } catch (...) {
                close();
                throw;
            }
        }

        ~State() { close(); }

        void append_output(std::size_t index, std::string_view text, bool final = false) {
            std::string bytes = std::move(utf8_tail[index]);
            utf8_tail[index].clear();
            bytes.append(text);
            std::size_t offset = 0;
            while (offset < bytes.size()) {
                const auto remaining = std::string_view{bytes}.substr(offset);
                auto count = Detail::complete_prefix(remaining, 1024);
                if (!count) {
                    if (!final) {
                        utf8_tail[index] = remaining;
                        break;
                    }
                    count = remaining.size();
                }
                buffer->append(index ? CE::Logging::Level::err : CE::Logging::Level::info,
                    index ? "stderr" : "stdout", remaining.substr(0, count),
                    index ? CE::Logging::RecordSource::Stderr : CE::Logging::RecordSource::Stdout);
                offset += count;
            }
        }

        void finish_line() {
            if (!input_line.empty() && input_line.back() == '\r')
                input_line.pop_back();
            const std::lock_guard lock(input_mutex);
            if (input_discarded || input_line.size() > options.command_bytes || queued.lines.size() >= options.command_capacity)
                ++queued.rejected_lines;
            else
                queued.lines.push_back(std::move(input_line));
            input_line.clear();
            input_discarded = false;
        }

        void read_input() {
            std::array<char, 4096> bytes;
            const auto count = input.socket
                ? ::recv(input.writer.get(), bytes.data(), bytes.size(), MSG_DONTWAIT)
                : ::read(input.writer.get(), bytes.data(), bytes.size());
            if (count > 0) {
                for (const char byte : std::string_view{bytes.data(), static_cast<std::size_t>(count)}) {
                    if (byte == '\n')
                        finish_line();
                    else if (!input_discarded) {
                        if (input_line.size() == options.command_bytes + 1) {
                            input_discarded = true;
                            input_line.clear();
                        } else
                            input_line.push_back(byte);
                    }
                }
            } else if (count == 0 || (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
                if (input_discarded || !input_line.empty())
                    finish_line();
                const std::lock_guard lock(input_mutex);
                queued.end_of_input = input_finished = true;
            }
        }

        void drain_output(std::size_t index, std::size_t budget) {
            std::array<char, 4096> bytes;
            while (budget) {
                const auto count = ::read(readers[index].get(), bytes.data(), std::min(bytes.size(), budget));
                if (count > 0) {
                    const auto text = std::string_view{bytes.data(), static_cast<std::size_t>(count)};
                    append_output(index, text);
                    if (options.tee_output)
                        route->write(index != 0, text);
                    budget -= static_cast<std::size_t>(count);
                } else if (count < 0 && errno == EINTR)
                    continue;
                else
                    break;
            }
        }

        void service() noexcept {
            sigset_t blocked;
            ::sigemptyset(&blocked);
            ::sigaddset(&blocked, SIGPIPE);
            static_cast<void>(::pthread_sigmask(SIG_BLOCK, &blocked, nullptr));
            try {
                while (!stopping.load(std::memory_order_acquire)) {
                    std::array<pollfd, 4> channels{{
                        {wake_reader.get(), POLLIN, 0}, {readers[0].get(), POLLIN, 0},
                        {readers[1].get(), POLLIN, 0},
                        {options.input && !input_finished ? input.writer.get() : -1, POLLIN, 0}
                    }};
                    const int ready = ::poll(channels.data(), channels.size(), 10);
                    if (ready < 0 && errno != EINTR)
                        break;
                    for (std::size_t index = 0; index < readers.size(); ++index)
                        if (channels[index + 1].revents & (POLLIN | POLLHUP))
                            drain_output(index, 65536);
                    if (!stopping.load(std::memory_order_acquire) && channels[3].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL))
                        read_input();
                    static_cast<void>(route->flush());
                }
                // Accepted output is drained with a fixed budget. A duplicated
                // writer or child process can keep a channel open indefinitely.
                for (std::size_t index = 0; index < readers.size(); ++index) {
                    drain_output(index, 262144);
                    append_output(index, {}, true);
                }
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
                while (route->flush() && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            } catch (...) {
                // Never let allocation or native destination failures terminate
                // the application from its background observation service.
            }
        }

        void close() noexcept {
            if (closed)
                return;
            closed = true;
            if (::getpid() != owner) {
                // A fork child has no service thread to join. Its copied thread
                // facade must not run std::thread's joinable destructor.
                static_cast<void>(worker.release());
                return;
            }
            try {
                if (redirected[0] || redirected[1]) {
                    std::cout.flush();
                    std::cerr.flush();
                    static_cast<void>(std::fflush(nullptr));
                }
            } catch (...) {}
            {
                const std::lock_guard lock(Detail::route_mutex);
                if (Detail::active_route == route)
                    Detail::active_route.reset();
                for (std::size_t index = 0; index < readers.size(); ++index) {
                    if (!redirected[index])
                        continue;
                    struct stat current{}, channel{};
                    const int stream = index ? STDERR_FILENO : STDOUT_FILENO;
                    if (::fstat(stream, &current) == 0 && ::fstat(writers[index].get(), &channel) == 0 &&
                        current.st_dev == channel.st_dev && current.st_ino == channel.st_ino)
                        static_cast<void>(Detail::replace(route->destinations[index].original.get(), stream));
                    redirected[index] = false;
                }
            }
            stopping.store(true, std::memory_order_release);
            if (wake_writer.get() >= 0)
                static_cast<void>(::write(wake_writer.get(), "x", 1));
            if (worker && worker->joinable())
                worker->join();
            worker.reset();
            for (std::size_t index = 0; index < readers.size(); ++index) {
                readers[index].reset();
                writers[index].reset();
            }
            wake_reader.reset();
            wake_writer.reset();
            input.writer.reset();
            input.original.reset();
            if (owns_process) {
                const std::lock_guard lock(Detail::route_mutex);
                Detail::occupied = owns_process = false;
            }
        }
    };
#else
    namespace Detail {
        bool write_logger_output(bool, std::string_view) noexcept { return false; }
        bool flush_logger_output() noexcept { return false; }
    }
    struct StandardStreams::State {};
#endif

    StandardStreams::StandardStreams(std::shared_ptr<CE::Logging::RecordBuffer> buffer, StandardIoOptions options) {
#if defined(__linux__)
        state_ = std::make_unique<State>(std::move(buffer), options);
#else
        static_cast<void>(buffer);
        static_cast<void>(options);
        throw std::runtime_error("Standard stream descriptor capture is supported on Linux only");
#endif
    }

    StandardStreams::~StandardStreams() { close(); }

    StandardInput StandardStreams::take_input() {
#if defined(__linux__)
        const std::lock_guard lock(state_->input_mutex);
        StandardInput result;
        result.lines.swap(state_->queued.lines);
        result.rejected_lines = std::exchange(state_->queued.rejected_lines, 0);
        result.end_of_input = state_->queued.end_of_input;
        return result;
#else
        return {};
#endif
    }

    void StandardStreams::write(StandardStream stream, std::string_view text) {
#if defined(__linux__)
        if (state_->closed)
            throw std::logic_error("Standard streams have closed");
        if (stream != StandardStream::Output && stream != StandardStream::Error)
            throw std::invalid_argument("Unknown standard stream");
        state_->route->write(stream == StandardStream::Error, text);
#else
        static_cast<void>(stream);
        static_cast<void>(text);
#endif
    }

    void StandardStreams::close() noexcept {
#if defined(__linux__)
        if (state_)
            state_->close();
#endif
    }
}
