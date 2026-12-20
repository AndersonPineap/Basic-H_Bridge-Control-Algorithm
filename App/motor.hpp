#pragma once
#include "control.hpp"

namespace bridge::motor {
// Called by the control task with maskable interrupts excluded.
bool apply(const View& v, bool voltageTrip);
bool healthy();
void emergencyOff();
} // namespace bridge::motor
