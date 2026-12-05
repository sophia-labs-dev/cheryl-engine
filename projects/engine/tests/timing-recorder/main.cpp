#include <cheryl/core/diagnostics/timing-recorder.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using Recorder = CE::Diagnostics::TimingRecorder;
using namespace std::chrono_literals;
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
nlohmann::json read(const std::filesystem::path& path) {
    std::ifstream input(path);
    return nlohmann::json::parse(input);
}
struct Directory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("cheryl-timing-" + std::to_string(Recorder::Clock::now().time_since_epoch().count()));
    Directory() { std::filesystem::create_directory(path); }
    ~Directory() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};
}

int main() {
    try {
        Directory directory;
        const auto path = directory.path / "parallel.json";
        const auto begin = Recorder::Clock::now();
        const auto finish = begin + 2ms;
        {
            Recorder recorder(path, {"world"}, "level");
            std::atomic<bool> started = false;
            std::vector<std::jthread> writers;
            for (unsigned thread = 0; thread < 4; ++thread)
                writers.emplace_back([&] {
                    started.store(true);
                    for (unsigned index = 0; index < 51000; ++index)
                        recorder.sample(0, "generate", begin, finish, index);
                });
            while (!started.load()) std::this_thread::yield();
            recorder.flush(); // races with recording, exports a consistent snapshot
            writers.clear();
            recorder.sample(1, "invalid category", begin, finish);
            recorder.sample(0, "negative duration", finish, begin);
            recorder.flush();
            const auto result = read(path);
            require(result.at("schema_version") == 1, "schema changed");
            require(result.at("invalid_samples") == 2, "invalid sample accounting");
            require(result.at("raw_dropped") == 4000, "raw bound accounting");
            require(result.at("rows").size() == 200000, "raw capture bound");
            const auto& summary = result.at("summary").at(0);
            require(result.at("summary").size() == 1 && summary.at("level") == "world", "game schema compatibility");
            require(summary.at("count") == 204000, "concurrent all-time count");
            require(summary.at("mean_ms") == 2 && summary.at("max_ms") == 2, "exact mean/maximum");
            require(summary.at("quantile_samples") == 4096 && summary.at("quantiles_approximate") == true,
                    "bounded approximate quantiles");
            require(summary.at("p50_ms") == 2 && summary.at("p99_ms") == 2, "quantile values");
        }
        {
            const auto grouped_path = directory.path / "groups.json";
            Recorder recorder(grouped_path, {"escaped\"\ncategory"}, "custom\"key");
            for (unsigned index = 0; index < 260; ++index)
                recorder.sample(0, std::to_string(index), begin, finish);
            recorder.flush();
            const auto result = read(grouped_path);
            require(result.at("summary").size() == 256, "group bound");
            require(result.at("summary_dropped") == 4 && result.at("raw_dropped") == 4, "group overflow accounting");
            require(result.at("rows").at(0).at("custom\"key") == "escaped\"\ncategory", "JSON escaping");
        }
        {
            const auto scoped_path = directory.path / "scope.json";
            auto recorder = std::make_shared<Recorder>(scoped_path, std::vector<std::string>{"scope"});
            { Recorder::Scope scope(recorder, 0, std::string(140, 'x'), 73); }
            { Recorder::Scope disabled(nullptr, 0, "disabled"); }
            recorder.reset(); // final flush retains owned labels and bounded phase
            const auto result = read(scoped_path);
            const auto& row = result.at("rows").at(0);
            require(result.at("rows").size() == 1 && row.at("id") == 73, "RAII capture");
            require(row.at("phase").get<std::string>().size() == 128, "phase bound");
        }
        bool rejected = false;
        try { Recorder invalid(path, {"x"}, "phase"); }
        catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "reserved JSON field accepted");
        {
            const auto unicode_path = directory.path / "unicode.json";
            Recorder recorder(unicode_path, {"世界"}, "分類");
            recorder.sample(0, std::string(126, 'a') + "界", begin, finish);
            recorder.sample(0, "extreme", Recorder::Clock::time_point::min(), Recorder::Clock::time_point::max());
            recorder.sample(0, std::string(1, static_cast<char>(0xff)), begin, finish);
            recorder.flush();
            const auto result = read(unicode_path); // strict UTF-8 JSON parser
            require(result.at("invalid_samples") == 1, "malformed phase accepted");
            require(result.at("rows").at(0).at("phase").get<std::string>() == std::string(126, 'a'),
                    "UTF-8 phase split at byte bound");
            require(result.at("rows").at(0).at("分類") == "世界", "Unicode labels changed");
            require(result.at("rows").at(1).at("duration_ms").get<double>() > 0,
                    "extreme time range overflowed");
        }
        rejected = false;
        try { Recorder invalid(path, {std::string(1, static_cast<char>(0xff))}); }
        catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "malformed UTF-8 label accepted");
        std::cout << "Timing recorder concurrency, bounds, export and scope checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
