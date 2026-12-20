#pragma once
#include "control.hpp"

namespace bridge::protection {
Fault resetFault();
bool takeLowVoltage();
void acknowledge();
} // namespace bridge::protection
