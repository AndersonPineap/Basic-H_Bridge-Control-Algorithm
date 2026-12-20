#include "fault.hpp"

namespace bridge {
void Controller::trip(Fault code)
{
    stop();
    v.phase = Phase::Off;
    v.notice = Notice::None;
    v.switching = false;
    v.fault = code;
    stableSince = v.now;
    v.heldMs = 0;
    v.canAcknowledge = confirming = false;
}

bool Controller::handleFault(const Input& in, uint8_t down)
{
    // A communications fault or a drop in VDD cannot clear a reset-only fault.
    if (requiresReset(v.fault)) return true;
    if (in.stall) trip(Fault::Stall);
    else if (in.late) trip(Fault::Timing);
    else if (in.lowVoltage) trip(Fault::Voltage);
    if (requiresReset(v.fault)) return true;
    if (!requiresLocalAck(v.fault)) return false;

    // Require stable supply, a released panel and then a fresh, exclusive
    // brake hold. Neither a held key at boot nor a CAN frame is consent.
    if (v.now-stableSince < voltageStableMs) return true;
    if (!down) v.canAcknowledge = true;
    if (down & ~Brake) v.canAcknowledge = false;
    if (!v.canAcknowledge || down != Brake || in.keys != Brake || stable != Brake) {
        confirming = false;
        v.heldMs = 0;
        return true;
    }
    if (!confirming) {
        confirming = true;
        confirmSince = v.now;
    }
    const auto elapsed = v.now-confirmSince;
    if (elapsed < acknowledgeMs) {
        v.heldMs = static_cast<uint16_t>(elapsed);
        return true;
    }

    // Return to idle without resuming a remote session or old setpoint.
    const auto now = v.now;
    init(now,in.encoder);
    v.boot = false;
    stable = Brake;
    v.held = true;
    return true;
}

uint8_t View::lamps() const
{
    constexpr uint8_t red = RightLow | RightHigh | LeftHigh | LeftLow;
    const bool fast = (now/125)%2 == 0;
    switch (fault) {
    case Fault::Stall: return fast ? red | Blue : 0;
    case Fault::Voltage: return (now/500)%2 ? 0 : red;
    case Fault::Watchdog:
        return (now/250)%2 ? LeftHigh | RightHigh : LeftLow | RightLow;
    case Fault::Timeout: case Fault::Bus: case Fault::Overflow:
        return fast ? Blue : 0;
    case Fault::None: break;
    default: return fast ? red : 0;
    }
    uint8_t mask = (mode != ModeId::Can || ((now-stageAt)/500)%2 == 0) ? Blue : 0;
    if (phase == Phase::Brake && ((now-brakeAt)/50)%2 == 0)
        mask |= LeftLow | RightLow;
    if (phase == Phase::Run && mode != ModeId::Jog)
        mask |= reverse ? (RightHigh | LeftLow) : (LeftHigh | RightLow);
    return mask;
}
} // namespace bridge
