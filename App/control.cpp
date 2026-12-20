#include "control.hpp"
#include <algorithm>

namespace bridge {
bool decode(const uint8_t* b, uint32_t at, Command& cmd)
{
    if (b[0] > 2 || b[1] > 1 || b[2] > maxPercent ||
        (b[0] != 1 && (b[1] || b[2])) || b[3] || b[4] || b[5] || b[6] || b[7])
        return false;
    cmd = {at,b[0],b[1],b[2]};
    return true;
}

void View::status(uint8_t (&b)[8]) const
{
    b[0] = fault != Fault::None ? 2 : phase == Phase::Charge ? 4 :
           phase == Phase::Run ? 1 : phase == Phase::Brake ? 3 : 0;
    b[1] = moving() && reverse;
    b[2] = phase == Phase::Run ? target : 0;
    b[3] = mode == ModeId::Can;
    b[4] = static_cast<uint8_t>(fault);
    b[5] = b[6] = b[7] = 0;
}

void Controller::init(uint32_t now, uint16_t counter)
{
    *this = Controller{};
    lastCount = counter;
    v.stageAt = v.now = now;
}

uint8_t Controller::scan(uint8_t raw)
{
    uint8_t pressed = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const uint8_t bit = 1u << i;
        if (!((stable ^ raw) & bit)) samples[i] = 0;
        else if (++samples[i] >= 15) {
            samples[i] = 0;
            stable ^= bit;
            pressed |= stable & bit;
        }
    }
    return pressed;
}

void Controller::hint(Notice message)
{
    v.notice = message;
    noticeAt = v.now;
}

void Controller::stop()
{
    v.armed = v.editing = false;
    remainder = 0;
    v.duty = 0;
    if (v.mode == ModeId::Can) v.target = 0;
    if (v.moving()) {
        v.brakeAt = v.now;
        v.cooling = true;
        v.phase = Phase::Brake;
    }
}

void Controller::start(bool reverse)
{
    if (!v.target) { hint(Notice::Zero); return; }
    v.notice = Notice::None;
    v.reverse = reverse;
    v.armed = false;
    v.runAt = v.now;
    v.phase = Phase::Charge;
}

void Controller::remote(const Input& in)
{
    // STOP dominates the whole batch. Only a fresh STOP while already
    // disarmed and idle can authorize a subsequent batch.
    bool halt = false, handshake = false, clear = false;
    for (unsigned i=0; i<in.count; ++i) {
        const auto& c = in.frames[i];
        if (c.op == 2) clear = true;
        else if (c.op == 0 || !c.percent) {
            halt = true;
            handshake = c.op == 0 && v.now-c.at < 500;
            armAt = c.at;
        }
    }
    if (v.fault != Fault::None) {
        if (clear && !in.busError && !in.overflow &&
            (v.fault == Fault::Timeout || v.fault == Fault::Overflow))
            v.fault = Fault::None;
        return;
    }
    if (halt) {
        const bool ready = v.phase == Phase::Off && !v.cooling;
        stop();
        v.armed = ready && handshake && !clear;
        return;
    }
    if (clear || v.cooling) return;
    for (unsigned i=0; i<in.count; ++i) {
        const auto& c = in.frames[i];
        if (v.now-c.at >= 500) continue;
        if (v.moving()) {
            if (c.reverse != v.reverse) { trip(Fault::Direction); return; }
            v.target = c.percent;
        } else if (v.armed && c.at-armAt < 500) {
            v.target = c.percent;
            start(c.reverse);
        } else continue;
        lastRx = c.at;
    }
}

void Controller::tick(uint32_t now, const Input& in)
{
    v.now = now;
    const uint8_t edge = scan(in.keys);
    const uint8_t down = stable | in.keys;
    // A direction already being held when a lockout ends is not a new command.
    inhibited &= down;
    if (v.boot || v.switching || v.cooling || (down & (Mode|Brake)) ||
        (edge & Start) || (down & (Forward|Reverse)) == (Forward|Reverse))
        inhibited |= down & (Forward|Reverse);
    const uint8_t press = edge & ~inhibited;
    const int delta = static_cast<int16_t>(in.encoder-lastCount);
    lastCount = in.encoder; // never accumulate movement outside the editor
    v.held = down & Brake;
    if (v.notice != Notice::None && now-noticeAt >= 1250) v.notice = Notice::None;
    if (v.phase == Phase::Brake && now-v.brakeAt >= brakeMs) v.phase = Phase::Off;
    if (v.cooling && now-v.brakeAt >= restartGuardMs) v.cooling = false;
    if (v.armed && now-armAt >= 500) v.armed = false;
    if (handleFault(in,down)) return;
    if (v.boot) {
        if (now-v.stageAt >= bootMs) v.boot = false;
        return;
    }

    // Physical mode/brake contacts suppress torque on the first sample.
    // Debounce only the toggle. A held button cannot extend brake duration.
    if (down & (Mode|Brake)) stop();
    if (press & Mode) {
        const bool leaveCan = v.mode == ModeId::Can;
        if (leaveCan) v.fault = Fault::None;
        v.mode = leaveCan ? ModeId::Jog : ModeId::Can;
        v.target = leaveCan ? defaultPercent : 0;
        v.switching = true;
        v.notice = Notice::None;
        v.stageAt = now;
    }
    if (v.switching && now-v.stageAt >= switchMs) v.switching = false;
    if (v.mode == ModeId::Can) {
        if (in.busError) trip(Fault::Bus);
        else if (in.overflow && v.fault == Fault::None) trip(Fault::Overflow);
        else if (v.moving() && now-lastRx >= 500) { trip(Fault::Timeout); return; }
        if (in.busError || in.overflow) return;
    }
    if (v.switching || (down & (Mode|Brake))) return;

    if (v.mode == ModeId::Can) {
        if (press & Dial) hint(Notice::Unsupported);
        else if (press & (Start|Forward|Reverse)) hint(Notice::LocalLocked);
        remote(in);
    } else if (v.fault == Fault::None) {
        if (press & Start) {
            stop();
            v.mode = v.mode == ModeId::Jog ? ModeId::Continuous : ModeId::Jog;
            v.target = defaultPercent;
            v.notice = Notice::None;
            return;
        }
        if ((down & (Forward|Reverse)) == (Forward|Reverse)) {
            stop();
            hint(Notice::Conflict);
            return;
        }
        if (press & Dial) {
            if (v.mode == ModeId::Continuous) {
                v.editing = !v.editing;
                remainder = 0;
                v.notice = Notice::None;
            } else hint(Notice::Unsupported);
        } else if (v.editing) {
            remainder += encoderSign * delta;
            int clicks = remainder / countsPerClick;
            remainder %= countsPerClick;
            v.target = std::clamp(v.target + clicks*percentPerClick, 0, maxPercent);
            if (!v.target && v.moving()) { stop(); return; }
        }
        if (v.mode == ModeId::Jog && v.moving() && now-v.runAt >= jogMs) {
            stop();
            return;
        }
        if (press & (Forward|Reverse)) {
            const bool reverse = press & Reverse;
            if (v.moving() && v.reverse != reverse) {
                stop();
                hint(Notice::StopFirst);
            } else if (!v.moving() && !v.cooling) start(reverse);
        }
    }

    if (v.phase == Phase::Charge && now-v.runAt >= chargeMs) {
        v.phase = Phase::Run;
        rampAt = now-5;
    }
    if (v.phase == Phase::Run && now-rampAt >= 5) {
        rampAt = now;
        v.duty += std::clamp(10*v.target-v.duty,-9,9);
    }
}
} // namespace bridge
