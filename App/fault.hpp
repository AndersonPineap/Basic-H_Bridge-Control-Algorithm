#pragma once
#include "control.hpp"

namespace bridge {
constexpr bool requiresReset(Fault f)
{
    return f == Fault::Direction || f == Fault::Timing || f == Fault::Stall ||
           f == Fault::Pwm || f == Fault::Clock;
}

constexpr bool requiresLocalAck(Fault f)
{
    return f == Fault::Voltage || f == Fault::Watchdog;
}
} // namespace bridge
