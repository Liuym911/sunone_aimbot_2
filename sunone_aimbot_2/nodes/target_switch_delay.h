#pragma once
#include <chrono>
#include <optional>

namespace NodeGraph
{
class TargetSwitchDelay
{
    using Clock = std::chrono::steady_clock;
    int acceptedId = -1;
    std::optional<Clock::time_point> lostAt;

public:
    bool allow(bool locked, int id, bool observed, int delayMs, Clock::time_point now)
    {
        if (!locked || delayMs <= 0)
        {
            acceptedId = -1;
            lostAt.reset();
            return true;
        }
        if (acceptedId < 0 || (id == acceptedId && observed))
        {
            if (observed && id >= 0) acceptedId = id;
            lostAt.reset();
            return true;
        }
        // Count missed frames toward the delay. Keep the old track's normal prediction grace.
        if (!lostAt) lostAt = now;
        if (id == acceptedId) return true;
        if (!observed || id < 0 || now - *lostAt < std::chrono::milliseconds(delayMs))
            return false;
        acceptedId = id;
        lostAt.reset();
        return true;
    }
};
}
