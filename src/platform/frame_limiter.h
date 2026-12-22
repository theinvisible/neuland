#pragma once
#include "core/types.h"

namespace neuland {

// Paces the render loop while VSync is off (devlog 107). Pure arithmetic: App::run brings the clock and does the waiting.
class FrameLimiter {
public:
    // How long to wait before the next frame starts, in ns. fps <= 0 = no limit.
    // Frames are due on a fixed beat instead of "one period from now", so a frame that starts a little late does not push
    // back all later ones and the average hits the limit. More than one period late (hitch, dragged window): the beat
    // starts over, missed frames are not made up for in a burst.
    u64 waitNs(u64 nowNs, int fps) {
        if (fps <= 0) {
            fps_ = 0;
            return 0;
        }
        const u64 period = 1'000'000'000ull / static_cast<u64>(fps);
        if (fps != fps_ || nowNs > dueNs_ + period) dueNs_ = nowNs;
        fps_ = fps;
        const u64 wait = dueNs_ > nowNs ? dueNs_ - nowNs : 0;
        dueNs_ += period;
        return wait;
    }

private:
    u64 dueNs_ = 0; // when the next frame is due
    int fps_ = 0;   // the limit dueNs_ was calculated for; 0 = was off
};

} // namespace neuland
