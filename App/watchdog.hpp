#pragma once
#include "control.hpp"

namespace bridge::watchdog {
void completed(uint32_t now, bool safe);
void service(uint32_t now);
} // namespace bridge::watchdog
