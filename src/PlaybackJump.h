#pragma once

#include <cmath>
#include <cstdint>

namespace syncthia {

// Audacity can change the return cursor without moving the playing stream.
// Pair its notification with a discontinuity in the adjacent position report,
// in either order. No position reports are used to adjust clock phase.
class PlaybackJump {
public:
    void start(uint64_t now, double position) noexcept {
        *this = {};
        lastNs = now;
        lastPosition = position;
    }

    uint64_t positionTime() const noexcept { return lastNs; }

    bool cursor(uint64_t now, double target) noexcept {
        if (moved && adjacent(lastNs, now) && matches(target, lastPosition)) {
            clear();
            return true;
        }
        cursorTarget = target;
        cursorNs = now;
        return false;
    }

    bool position(uint64_t now, double position) noexcept {
        if (!std::isfinite(position) || position < 0 || now < lastNs) return false;
        const double elapsed = (now - lastNs) / 1e9;
        const double movement = position - lastPosition;
        const double step = movement - elapsed;
        lastNs = now;
        lastPosition = position;
        moved = movement != 0 && std::abs(step) > reportResolution;

        // Loops and a repeated seek to the same target can be silent. Require
        // the new position to keep advancing on its new path for one report.
        // A late initial report and a stalled report followed by catch-up
        // must not cause a restart.
        const bool checking = std::abs(candidate) > jumpThreshold;
        // If the second report brings us back within the original threshold,
        // don't treat the catch-up itself as a new jump.
        const bool returned = checking && std::abs(candidate + step) <= jumpThreshold;
        const bool confirmed = (moved && adjacent(cursorNs, now) && matches(cursorTarget, position))
            || (checking && movement > 0 && std::abs(step) <= confirmationTolerance);
        candidate = haveReport && !returned ? step : 0;
        haveReport = true;
        cursorTarget = -1;
        if (confirmed) clear();
        return confirmed;
    }

private:
    static constexpr double reportResolution = 0.010;
    // Allow one reporting quantum at either end of a confirmation interval.
    static constexpr double confirmationTolerance = 2 * reportResolution;
    static constexpr double jumpThreshold = 0.150;
    static bool adjacent(uint64_t earlier, uint64_t later) noexcept {
        // A ruler seek updates both properties in the same action. Expire a
        // lone notification after one nominal Audacity 4.0.2 player update.
        constexpr uint64_t updateNs = 16'000'000;
        return earlier <= later && later - earlier <= updateNs;
    }
    static bool matches(double target, double position) noexcept {
        // Both properties receive the same seek time in Audacity 4.0.2.
        return target >= 0 && std::abs(target - position) < 1e-9;
    }
    void clear() noexcept {
        cursorTarget = -1;
        candidate = 0;
        moved = false;
    }
    uint64_t lastNs = 0, cursorNs = 0;
    double lastPosition = 0, cursorTarget = -1, candidate = 0;
    bool haveReport = false, moved = false;
};

} // namespace syncthia
