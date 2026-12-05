#include <cheryl/core/diagnostics/timing-recorder.h>
#include <cheryl/text/utf8.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <locale>
#include <map>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace CE::Diagnostics {
namespace {
constexpr std::size_t raw_limit = 200000;
constexpr std::size_t group_limit = 256;
constexpr std::size_t quantile_limit = 4096;
constexpr std::size_t phase_limit = 128;

bool valid_utf8(std::string_view text) noexcept {
    std::size_t offset = 0;
    while (const auto scalar = CE::Text::decode_utf8_scalar(text, offset)) {
        if (scalar->replaced) return false;
        offset += scalar->byte_count;
    }
    return true;
}
std::optional<std::string_view> bounded_phase(std::string_view text) noexcept {
    std::size_t offset = 0;
    while (offset < text.size() && offset < phase_limit) {
        const auto scalar = CE::Text::decode_utf8_scalar(text, offset);
        if (scalar->replaced) return std::nullopt;
        if (scalar->byte_count > phase_limit - offset) break;
        offset += scalar->byte_count;
    }
    return text.substr(0, offset);
}
template<class Period>
double elapsed(TimingRecorder::Clock::time_point end, TimingRecorder::Clock::time_point begin) noexcept {
    // Subtract promoted counts: subtracting signed Clock::duration first can
    // overflow for otherwise valid extreme time_points.
    const auto ticks = static_cast<long double>(end.time_since_epoch().count()) -
        static_cast<long double>(begin.time_since_epoch().count());
    const auto unit = std::chrono::duration<long double, Period>(TimingRecorder::Clock::duration{1}).count();
    return static_cast<double>(ticks * unit);
}

void quoted(std::ostream& output, const std::string_view value) {
    output.put('"');
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char character : value) {
        switch (character) {
            case '"': output << "\\\""; break;
            case '\\': output << "\\\\"; break;
            case '\n': output << "\\n"; break;
            case '\r': output << "\\r"; break;
            case '\t': output << "\\t"; break;
            default:
                if (character < 32) output << "\\u00" << hex[character >> 4] << hex[character & 15];
                else output.put(static_cast<char>(character));
        }
    }
    output.put('"');
}
std::uint64_t mixed(std::uint64_t value) noexcept {
    value += UINT64_C(0x9e3779b97f4a7c15);
    value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31);
}
double percentile(const std::vector<double>& sorted, const double fraction) noexcept {
    if (sorted.empty()) return 0;
    const auto position = fraction * (sorted.size() - 1);
    const auto lower = static_cast<std::size_t>(position);
    return std::lerp(sorted[lower], sorted[std::min(lower + 1, sorted.size() - 1)], position - lower);
}
}

struct TimingRecorder::State {
    struct Key { std::uint32_t level; std::string phase; };
    struct Lookup { std::uint32_t level; std::string_view phase; };
    struct Compare {
        using is_transparent = void;
        template<class A, class B> bool operator()(const A& a, const B& b) const noexcept {
            if (a.level != b.level) return static_cast<int>(a.level) < static_cast<int>(b.level);
            return a.phase < b.phase;
        }
    };
    struct Group {
        std::uint32_t level;
        std::string phase;
        std::uint64_t count = 0;
        long double total_ms = 0;
        double maximum_ms = 0;
        std::vector<double> quantiles;
    };
    struct Row {
        std::uint16_t group;
        std::uint64_t id, thread;
        double start_us, duration_ms;
    };
    explicit State(std::filesystem::path destination, std::vector<std::string> names, std::string dimension_name)
        : output(std::move(destination)), categories(std::move(names)), dimension(std::move(dimension_name)) {
        rows.reserve(raw_limit);
        groups.reserve(group_limit);
    }
    std::filesystem::path output;
    std::vector<std::string> categories;
    std::string dimension;
    Clock::time_point origin = Clock::now();
    std::mutex mutex, flush_mutex;
    std::map<Key, std::uint16_t, Compare> lookup;
    std::vector<Group> groups;
    std::vector<Row> rows;
    std::uint64_t raw_dropped = 0, summary_dropped = 0, invalid_samples = 0;
};

TimingRecorder::TimingRecorder(std::filesystem::path destination,
    std::vector<std::string> categories, std::string dimension) {
    if (categories.empty() || categories.size() > group_limit || dimension.empty() || dimension.size() > 64 || !valid_utf8(dimension))
        throw std::invalid_argument("Invalid timing categories or dimension");
    for (const auto& name : categories)
        if (name.empty() || name.size() > phase_limit || !valid_utf8(name))
            throw std::invalid_argument("Timing category names must contain 1..128 valid UTF-8 bytes");
    for (const auto reserved : {"phase", "count", "mean_ms", "p50_ms", "p95_ms", "p99_ms", "max_ms",
                                "quantile_samples", "quantiles_approximate", "start_us", "duration_ms", "id", "thread"})
        if (dimension == reserved) throw std::invalid_argument("Timing dimension duplicates a reserved field");
    state_ = std::make_unique<State>(std::move(destination), std::move(categories), std::move(dimension));
}
TimingRecorder::~TimingRecorder() { flush(); }

void TimingRecorder::sample(const std::uint32_t level, std::string_view phase,
    const Clock::time_point start, const Clock::time_point finish, const std::uint64_t id) noexcept {
    try {
        const auto duration_ms = elapsed<std::milli>(finish, start);
        const auto start_us = elapsed<std::micro>(start, state_->origin);
        const auto bounded = bounded_phase(phase);
        const std::lock_guard lock(state_->mutex);
        if (level >= state_->categories.size() || !bounded || finish < start || !std::isfinite(duration_ms) || !std::isfinite(start_us)) {
            ++state_->invalid_samples;
            return;
        }
        phase = *bounded;
        auto found = state_->lookup.find(State::Lookup{level, phase});
        if (found == state_->lookup.end()) {
            if (state_->groups.size() == group_limit) {
                ++state_->summary_dropped;
                ++state_->raw_dropped;
                return;
            }
            State::Group group{level, std::string(phase)};
            group.quantiles.reserve(quantile_limit);
            const auto index = static_cast<std::uint16_t>(state_->groups.size());
            found = state_->lookup.emplace(State::Key{level, std::string(phase)}, index).first;
            // groups reserved its complete bounded capacity at construction;
            // moving this prepared group cannot leave a dangling lookup index.
            state_->groups.push_back(std::move(group));
        }
        auto& group = state_->groups[found->second];
        ++group.count;
        group.total_ms += duration_ms;
        group.maximum_ms = std::max(group.maximum_ms, duration_ms);
        // A bounded, deterministic reservoir keeps all-time quantiles useful
        // after the raw capture fills. Counts, means and maxima remain exact.
        if (group.quantiles.size() < quantile_limit) group.quantiles.push_back(duration_ms);
        else {
            const auto replace = mixed(group.count) % group.count;
            if (replace < quantile_limit) group.quantiles[replace] = duration_ms;
        }
        if (state_->rows.size() < raw_limit) {
            static thread_local const auto thread = static_cast<std::uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
            state_->rows.push_back({found->second, id, thread, start_us, duration_ms});
        } else ++state_->raw_dropped;
    } catch (...) {
        // Profiling must never turn a frame/allocation failure into an app fault.
    }
}

void TimingRecorder::flush() noexcept {
    try {
        const std::lock_guard serial(state_->flush_mutex);
        std::vector<State::Row> rows;
        std::vector<State::Group> groups;
        std::uint64_t raw_dropped, summary_dropped, invalid_samples;
        {
            const std::lock_guard lock(state_->mutex);
            rows = state_->rows;
            groups = state_->groups;
            raw_dropped = state_->raw_dropped;
            summary_dropped = state_->summary_dropped;
            invalid_samples = state_->invalid_samples;
        }
        if (state_->output.has_parent_path()) std::filesystem::create_directories(state_->output.parent_path());
        auto temporary = state_->output;
        temporary += ".tmp";
        std::ofstream output(temporary, std::ios::trunc);
        output.imbue(std::locale::classic());
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output << std::setprecision(12)
            << "{\n  \"schema_version\": 1,\n  \"clock\": \"steady_clock\",\n"
            << "  \"raw_limit\": " << raw_limit << ",\n  \"raw_dropped\": " << raw_dropped
            << ",\n  \"summary_dropped\": " << summary_dropped
            << ",\n  \"invalid_samples\": " << invalid_samples
            << ",\n  \"quantile_reservoir_limit\": " << quantile_limit << ",\n  \"summary\": [";
        for (std::size_t index = 0; index < groups.size(); ++index) {
            auto& group = groups[index];
            std::ranges::sort(group.quantiles);
            output << (index ? ",\n" : "\n") << "    {"; quoted(output, state_->dimension); output << ": "; quoted(output, state_->categories[group.level]);
            output << ", \"phase\": "; quoted(output, group.phase);
            output << ", \"count\": " << group.count
                << ", \"mean_ms\": " << static_cast<double>(group.total_ms / group.count)
                << ", \"p50_ms\": " << percentile(group.quantiles, .5)
                << ", \"p95_ms\": " << percentile(group.quantiles, .95)
                << ", \"p99_ms\": " << percentile(group.quantiles, .99)
                << ", \"max_ms\": " << group.maximum_ms
                << ", \"quantile_samples\": " << group.quantiles.size()
                << ", \"quantiles_approximate\": " << (group.count > group.quantiles.size() ? "true" : "false") << '}';
        }
        output << "\n  ],\n  \"rows\": [";
        for (std::size_t index = 0; index < rows.size(); ++index) {
            const auto& row = rows[index];
            const auto& group = groups[row.group];
            output << (index ? ",\n" : "\n") << "    {"; quoted(output, state_->dimension); output << ": "; quoted(output, state_->categories[group.level]);
            output << ", \"phase\": "; quoted(output, group.phase);
            output << ", \"start_us\": " << row.start_us << ", \"duration_ms\": " << row.duration_ms
                << ", \"id\": " << row.id << ", \"thread\": " << row.thread << '}';
        }
        output << "\n  ]\n}\n";
        output.close();
        std::filesystem::rename(temporary, state_->output);
    } catch (const std::exception& error) {
        try { std::cerr << "Timing capture could not be written: " << error.what() << '\n'; }
        catch (...) {}
    } catch (...) {}
}

TimingRecorder::Scope::Scope(std::shared_ptr<TimingRecorder> profile, const std::uint32_t level,
    const std::string_view phase, const std::uint64_t id) noexcept
    : profile_(std::move(profile)), level_(level), id_(id) {
    if (!profile_) return;
    try {
        const auto bounded = bounded_phase(phase);
        if (!bounded) { profile_.reset(); return; }
        phase_.assign(*bounded);
        start_ = Clock::now();
    } catch (...) { profile_.reset(); }
}
TimingRecorder::Scope::~Scope() {
    if (profile_) profile_->sample(level_, phase_, start_, Clock::now(), id_);
}

} // namespace CE::Diagnostics
