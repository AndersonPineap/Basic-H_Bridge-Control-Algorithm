#include "watchdog.hpp"
#include "motor.hpp"
#include "iwdg.h"

namespace bridge::watchdog {
namespace {
volatile uint32_t lastCompleted;
volatile bool controlHealthy;
}

// Published only after the entire control step including output verification.
void completed(uint32_t now, bool safe)
{
    controlHealthy = safe;
    lastCompleted = now;
}

// Called exclusively by the foreground after servicing the display.
// A stopped SysTick cannot keep feeding, even if main still spins.
void service(uint32_t now)
{
    static uint32_t lastFeed;
    if (now-lastFeed < 20 || !controlHealthy || now-lastCompleted > 2) return;
    if (motor::healthy()) {
        HAL_IWDG_Refresh(&hiwdg);
        lastFeed = now;
    }
}
} // namespace bridge::watchdog
