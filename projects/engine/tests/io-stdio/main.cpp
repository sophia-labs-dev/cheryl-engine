#include <cheryl/core/io/standard-streams.h>
#include <cheryl/core/logging/log.h>
#include <cheryl/core/logging/process-lifetime.h>
#include <cheryl/core/logging/record-buffer.h>

#include <chrono>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std::chrono_literals;
namespace IO = CE::IO;
namespace Logging = CE::Logging;

namespace {
    constexpr char logger_name[] = "stdio-probe";

    void require(bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    }

    void write_all(int descriptor, std::string_view text) {
        while (!text.empty()) {
            const auto count = ::write(descriptor, text.data(), text.size());
            if (count < 0 && errno == EINTR) continue;
            require(count > 0, "native write failed");
            text.remove_prefix(static_cast<std::size_t>(count));
        }
    }

    std::string hex(std::string_view text) {
        constexpr char digits[] = "0123456789abcdef";
        std::string result;
        result.reserve(text.size() * 2);
        for (const unsigned char byte : text) {
            result.push_back(digits[byte >> 4]);
            result.push_back(digits[byte & 15]);
        }
        return result;
    }

    std::string raw_text(const Logging::RecordBuffer& buffer, Logging::RecordSource source) {
        std::string result;
        for (const auto& record : buffer.snapshot().records)
            if (record.source == source) result += record.message;
        return result;
    }

    template<class Predicate>
    void eventually(Predicate predicate, const char* message) {
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (!predicate()) {
            require(std::chrono::steady_clock::now() < deadline, message);
            std::this_thread::sleep_for(1ms);
        }
    }

    void report_raw(std::ostream& report, const Logging::RecordBuffer& buffer) {
        report << "stdout " << hex(raw_text(buffer, Logging::RecordSource::Stdout)) << '\n';
        report << "stderr " << hex(raw_text(buffer, Logging::RecordSource::Stderr)) << '\n';
        for (const auto& record : buffer.snapshot().records)
            if (record.source != Logging::RecordSource::Logger) report << "chunk " << hex(record.message) << '\n';
    }

    void capture(std::ostream& report, bool tee) {
        const auto buffer = std::make_shared<Logging::RecordBuffer>();
        IO::StandardStreams streams(buffer, {.input = false, .tee_output = tee});
        std::printf("printf-out\n");
        std::fflush(stdout);
        std::cout << "cout-out\n" << std::flush;
        write_all(STDOUT_FILENO, "native-out\nutf8=\xe2");
        // Wait for the reader to observe the first write before completing its
        // UTF-8 sequence, without requiring a particular number of chunks.
        eventually([&] {
            return raw_text(*buffer, Logging::RecordSource::Stdout).starts_with("printf-out\ncout-out\nnative-out\nutf8=");
        }, "split UTF-8 prefix was not read");
        write_all(STDOUT_FILENO, "\x98\x83\npartial-out");
        std::fprintf(stderr, "printf-err\n");
        std::fflush(stderr);
        std::cerr << "cerr-err\n" << std::flush;
        write_all(STDERR_FILENO, "native-err\npartial-err");
        const std::string expected_out = "printf-out\ncout-out\nnative-out\nutf8=\xe2\x98\x83\npartial-out";
        const std::string expected_err = "printf-err\ncerr-err\nnative-err\npartial-err";
        eventually([&] {
            return raw_text(*buffer, Logging::RecordSource::Stdout) == expected_out &&
                raw_text(*buffer, Logging::RecordSource::Stderr) == expected_err;
        }, "raw capture lost bytes or manufactured line endings");
        streams.close();
        streams.close();
        report_raw(report, *buffer);
    }

    IO::StandardInput drain_to_eof(IO::StandardStreams& streams) {
        IO::StandardInput result;
        eventually([&] {
            auto next = streams.take_input();
            for (auto& line : next.lines) result.lines.push_back(std::move(line));
            result.rejected_lines += next.rejected_lines;
            result.end_of_input = next.end_of_input;
            return result.end_of_input;
        }, "stdin worker did not publish EOF");
        const auto empty = streams.take_input();
        require(empty.lines.empty() && empty.rejected_lines == 0 && empty.end_of_input,
            "input drain did not reset counters or retain EOF");
        return result;
    }

    void input(std::ostream& report) {
        const auto buffer = std::make_shared<Logging::RecordBuffer>();
        IO::StandardStreams streams(buffer, {.input = true, .tee_output = false, .command_bytes = 8, .command_capacity = 64});
        const auto result = drain_to_eof(streams);
        streams.close();
        for (const auto& line : result.lines) report << "line " << hex(line) << '\n';
        report << "rejected " << result.rejected_lines << '\n';
    }

    void overflow(std::ostream& report, int control) {
        const auto buffer = std::make_shared<Logging::RecordBuffer>();
        IO::StandardStreams streams(buffer, {.input = true, .tee_output = false, .command_bytes = 16, .command_capacity = 2});
        char signal = 0;
        ssize_t count;
        do { count = ::read(control, &signal, 1); } while (count < 0 && errno == EINTR);
        require(count == 1 && signal == 'g', "missing overflow producer barrier");
        ::close(control);
        auto first = streams.take_input();
        require(first.lines == std::vector<std::string>{"first", "second"}, "full queue changed its accepted prefix");
        require(first.rejected_lines > 0, "full input queue did not reject complete lines");
        IO::StandardInput rest;
        if (!first.end_of_input) rest = drain_to_eof(streams);
        streams.close();
        report << "delivered " << first.lines.size() + rest.lines.size() << '\n';
        report << "rejected " << first.rejected_lines + rest.rejected_lines << '\n';
    }

    struct DescriptorIdentity {
        struct stat status{};
        int flags;
        explicit DescriptorIdentity(int descriptor) : flags(::fcntl(descriptor, F_GETFL)) {
            require(flags >= 0 && ::fstat(descriptor, &status) == 0, "cannot inspect inherited descriptor");
        }
        void verify(int descriptor) const {
            struct stat current{};
            require(::fstat(descriptor, &current) == 0 && current.st_dev == status.st_dev && current.st_ino == status.st_ino &&
                ::fcntl(descriptor, F_GETFL) == flags, "capture did not restore descriptor identity/flags");
        }
    };

    void lifecycle(std::ostream& report) {
        const DescriptorIdentity original_in(STDIN_FILENO), original_out(STDOUT_FILENO), original_err(STDERR_FILENO);
        const auto buffer = std::make_shared<Logging::RecordBuffer>();
        {
            IO::StandardStreams streams(buffer, {.input = true, .tee_output = false});
            bool refused = false;
            try { IO::StandardStreams nested(buffer, {.input = false}); }
            catch (const std::runtime_error&) { refused = true; }
            require(refused, "a second process capture was admitted");
            const auto held_writer = ::dup(STDOUT_FILENO);
            require(held_writer >= 0, "cannot retain captured writer");
            write_all(held_writer, "held-writer");
            eventually([&] { return raw_text(*buffer, Logging::RecordSource::Stdout) == "held-writer"; },
                "duplicated native writer was not captured");
            streams.write(IO::StandardStream::Output, "bypass-out\n");
            streams.write(IO::StandardStream::Error, "bypass-err\n");
            streams.close(); // stdin and the duplicate pipe writer deliberately remain open.
            ::close(held_writer);
            streams.close();
        }
        original_in.verify(STDIN_FILENO);
        original_out.verify(STDOUT_FILENO);
        original_err.verify(STDERR_FILENO);
        require(raw_text(*buffer, Logging::RecordSource::Stdout) == "held-writer" &&
            raw_text(*buffer, Logging::RecordSource::Stderr).empty(), "explicit bypass fed back into raw capture");
        {
            IO::StandardStreams streams(buffer, {.input = false, .tee_output = false});
            write_all(STDOUT_FILENO, "second-capture");
            eventually([&] { return raw_text(*buffer, Logging::RecordSource::Stdout) == "held-writersecond-capture"; },
                "capture could not be reacquired after close");
        }
        original_out.verify(STDOUT_FILENO);
        original_err.verify(STDERR_FILENO);
        std::cout << "restored-out\n" << std::flush;
        std::cerr << "restored-err\n" << std::flush;
        report_raw(report, *buffer);
    }

    void logger(std::ostream& report) {
        const Logging::ProcessLifetime lifetime;
        const auto buffer = std::make_shared<Logging::RecordBuffer>();
        IO::StandardStreams streams(buffer, {.input = false, .tee_output = true});
        Logging::Config config;
        config.directory = std::filesystem::current_path();
        config.rotate_on_open = false;
        config.logger_level = config.console_level = Logging::Level::warn;
        config.file_level = Logging::Level::off;
        Logging::Log<logger_name> log({}, config);
        log.set_pattern("%v");
        log.warn("logger-only");
        log.close(10s);
        streams.close();
        std::size_t logger_records = 0;
        for (const auto& record : buffer->snapshot().records)
            if (record.source == Logging::RecordSource::Logger && record.logger == logger_name && record.message == "logger-only")
                ++logger_records;
        report << "logger_records " << logger_records << '\n';
        report << "compiled " << Logging::Compile::enabled(Logging::Compile::WARNING_) << '\n';
        report_raw(report, *buffer);
    }

    void pressure(std::ostream& report) {
        const auto buffer = std::make_shared<Logging::RecordBuffer>(16, 2048, 256);
        IO::StandardStreams streams(buffer, {.input = true, .tee_output = true});
        const std::string payload(8192, 'x');
        for (int index = 0; index < 256; ++index) write_all(STDOUT_FILENO, payload);
        eventually([&] { return buffer->snapshot().dropped_records > 0; }, "bounded output did not expose eviction");
        streams.close(); // The inherited destination is deliberately not being read.
        const auto snapshot = buffer->snapshot();
        std::size_t bytes = 0;
        for (const auto& record : snapshot.records) bytes += record.logger.size() + record.message.size();
        require(snapshot.records.size() <= 16 && bytes <= 2048 && snapshot.dropped_records > 0,
            "raw output escaped the destination's capacity bounds");
        report << "bounded 1\n";
    }
}

int main(int argc, char** argv) {
    try {
        require(argc >= 3, "expected mode and report path");
        std::ofstream report(argv[2], std::ios::binary);
        require(report.good(), "cannot open isolated report");
        const std::string_view mode(argv[1]);
        if (mode == "capture" || mode == "no-tee") capture(report, mode == "capture");
        else if (mode == "input") input(report);
        else if (mode == "overflow") {
            require(argc == 4, "overflow requires a producer barrier descriptor");
            overflow(report, std::stoi(argv[3]));
        }
        else if (mode == "lifecycle") lifecycle(report);
        else if (mode == "logger") logger(report);
        else if (mode == "pressure") pressure(report);
        else throw std::runtime_error("unknown isolated mode");
        report.flush();
        require(report.good(), "cannot publish isolated report");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stdio probe failed: " << error.what() << '\n';
        return 1;
    }
}
