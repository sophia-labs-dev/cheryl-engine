#include <cheryl/storytelling.h>

#include "consumer-input.h"

#include <iostream>

int main() {
    try {
        auto play = OfflineStory::PlayDriver::start(1).value();
        Consumer::require(play.phase() == OfflineStory::PlayPhase::Bargain && !play.render().empty(),
                          "Storytelling did not present the selected bargain");
        for (const auto choice : {"promise", "close"})
            play.apply(play.resolve(choice).value()).value();
        play.advance().value();
        Consumer::require(play.phase() == OfflineStory::PlayPhase::Payoff, "Bargain did not prepare its payoff");
        play.presence(true).value();
        play.apply(play.resolve("deliver").value()).value();
        Consumer::require(play.phase() == OfflineStory::PlayPhase::Complete &&
                              play.render().find("fulfilled") != std::string::npos,
                          "Promise delivery did not complete the retained story");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
