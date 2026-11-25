#pragma once

#include <stdexcept>
#include <string_view>

namespace Consumer {
    inline constexpr std::string_view heal_source = R"(
spoken release via contact after 0 ms {
  bind hand = willing touched actor at release ;
  together ordered {
    on hand bridge Mend@1 { sela 12 hp tava-a } ;
  }
}
)";
    inline void require(bool condition, const char* message) {
        if (!condition)
            throw std::runtime_error(message);
    }
}
