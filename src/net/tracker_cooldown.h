#pragma once
#include <chrono>
#include <array>
#include <cstdint>
namespace rats::net {
// Caller serializes admission and completion under the same mutex.
struct TrackerCooldown {
    using Clock = std::chrono::steady_clock;
    enum class Outcome { Valid, Failure, Neutral, Configuration };
    struct Ticket { bool allowed=false, probe=false; std::uint64_t generation=0; };
    int failures=0, stage=0;
    bool probing=false, configDisabled=false;
    std::uint64_t generation=0, skipped=0, probeAttempts=0, probeSuccess=0, probeFailure=0, probeCancelled=0;
    std::array<std::uint64_t,4> entered{};
    Clock::time_point until{};
    Ticket admit(Clock::time_point now) {
        if (configDisabled || (stage && (now < until || probing))) { ++skipped; return {}; }
        if (stage) { probing=true; ++probeAttempts; }
        return {true,stage!=0,generation};
    }
    void complete(Ticket t, Outcome outcome, Clock::time_point now) {
        if (!t.allowed || t.generation!=generation) return;
        if (outcome==Outcome::Configuration) {
            if (t.probe) ++probeFailure;
            configDisabled=true; probing=false; ++generation; return;
        }
        if (t.probe) {
            probing=false;
            if (outcome==Outcome::Neutral) { ++probeCancelled; ++generation; return; }
            if (outcome==Outcome::Valid) ++probeSuccess; else ++probeFailure;
        }
        if (outcome==Outcome::Valid) {
            failures=0; stage=0; until={};
            if (t.probe) ++generation;
        } else if (outcome==Outcome::Failure && (t.probe || ++failures>=3)) {
            stage=stage<4?stage+1:4;
            constexpr int minutes[]={2,5,15,90};
            until=now+std::chrono::minutes(minutes[stage-1]);
            ++entered[stage-1]; ++generation;
        }
    }
};
}
