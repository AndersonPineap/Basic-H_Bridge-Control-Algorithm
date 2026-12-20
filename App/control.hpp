#pragma once
#include <cstdint>
#include <cstddef>

namespace bridge {
using std::uint8_t;
using std::uint16_t;
using std::uint32_t;

constexpr uint32_t bootMs = 3200, switchMs = 650, jogMs = 3000;
constexpr uint32_t brakeMs = 200, restartGuardMs = 600, chargeMs = 3;
constexpr int countsPerClick = 2, encoderSign = 1, percentPerClick = 5;
constexpr int defaultPercent = 50, maxPercent = 90;
constexpr unsigned queueSize = 12;

enum Key : uint8_t { Brake=1, Mode=2, Start=4, Forward=8, Reverse=16, Dial=32 };
enum class ModeId { Jog, Continuous, Can };
enum class Phase { Off, Charge, Run, Brake };
enum class Fault : uint8_t {
    None, Timeout, Bus, Direction, Overflow, Timing, Stall,
    Voltage = 7, Watchdog = 8, Pwm = 9, Clock = 10
};
constexpr uint32_t voltageStableMs = 500, acknowledgeMs = 2000;
enum class Notice { None, Unsupported, StopFirst, Zero, Conflict, LocalLocked };
enum Lamp : uint8_t { RightLow=1, RightHigh=2, LeftHigh=4, LeftLow=8, Blue=16 };

struct Command {
    uint32_t at;
    uint8_t op, reverse, percent;
};
bool decode(const uint8_t* bytes, uint32_t at, Command& cmd);

struct Input {
    uint8_t keys = 0;
    uint16_t encoder = 0;
    bool stall = false, busError = false, overflow = false, late = false;
    bool lowVoltage = false;
    Command frames[queueSize]{};
    unsigned count = 0;
};

struct View {
    ModeId mode = ModeId::Jog;
    Phase phase = Phase::Off;
    Fault fault = Fault::None;
    Notice notice = Notice::None;
    bool reverse = false, editing = false, armed = false, held = false;
    bool boot = true, switching = false, cooling = false;
    bool canAcknowledge = false;
    uint16_t heldMs = 0;
    int target = defaultPercent, duty = 0; // percent and permille respectively
    uint32_t now = 0, stageAt = 0, runAt = 0, brakeAt = 0;
    bool moving() const { return phase == Phase::Run || phase == Phase::Charge; }
    uint8_t lamps() const;
    void status(uint8_t (&bytes)[8]) const;
};

class Controller {
public:
    void init(uint32_t now, uint16_t counter);
    void tick(uint32_t now, const Input& in);
    void trip(Fault code);
    const View& view() const { return v; }
private:
    View v{};
    uint8_t stable = 0, samples[6]{}, inhibited = 0;
    uint16_t lastCount = 0;
    int remainder = 0;
    uint32_t armAt = 0, lastRx = 0, noticeAt = 0, rampAt = 0;
    uint8_t scan(uint8_t raw);
    void stop();
    void start(bool reverse);
    bool handleFault(const Input& in, uint8_t down);
    uint32_t stableSince = 0, confirmSince = 0;
    bool confirming = false;
    void hint(Notice message);
    void remote(const Input& in);
};
} // namespace bridge
