#include "cheryl-game-assets.h"

#include <cheryl/core/logging/logger.h>
#include <cheryl/core/logging/process-lifetime.h>

#include <fstream>
#include <string>

namespace {
    constexpr char category[] = "packaged-game";
}

int main() {
    CE::Logging::ProcessLifetime logging;
    CE::Logging::Logger<category>::set_level_logger(CE::Logging::Level::off);
    std::ifstream input(CherylGame::assets_directory() / "message.txt");
    std::string message;
    if (!std::getline(input, message) || message != "Cheryl packaged game asset")
        return 1;
    return CE::Logging::Logger<category>::should_log(CE::Logging::Level::warn) ? 2 : 0;
}
