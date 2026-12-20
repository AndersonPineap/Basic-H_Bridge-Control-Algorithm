#include "app.h"
#include "control.hpp"
#include "fault.hpp"
#include "motor.hpp"
#include "protection.hpp"
#include "watchdog.hpp"
#include "screen.hpp"
#include "tim.h"
#include "can.h"

namespace {
using namespace bridge;

Controller controller;
Command queue[queueSize];
volatile unsigned queued;
volatile bool overflow, ready, stall;
volatile uint32_t foregroundAt;
uint32_t statusAt, lastCommand;
bool online;

// CAN RX can preempt SysTick. Foreground copies the view under the same
// short lock. No drawing, HAL transfers or waits in these critical sections.
struct Lock {
    uint32_t mask = __get_PRIMASK();
    Lock() { __disable_irq(); }
    ~Lock() { __set_PRIMASK(mask); }
};

uint8_t readKeys()
{
    const uint32_t a = ~GPIOA->IDR;
    uint8_t keys = 0;
    if (a & KEY_BRAKE_Pin) keys |= Brake;
    if (a & KEY_CAN_MODE_Pin) keys |= Mode;
    if (a & KEY_START_Pin) keys |= Start;
    if (a & KEY_FORWARD_Pin) keys |= Forward;
    if (a & KEY_REVERSE_Pin) keys |= Reverse;
    if (!(GPIOB->IDR & KEY_ENCODER_Pin)) keys |= Dial;
    return keys;
}

void lamps(uint8_t mask)
{
    constexpr uint32_t all = LED1_Pin | LED2_Pin | LED3_Pin | LED5_Pin;
    const uint32_t b = ((mask & RightLow) ? LED1_Pin : 0u)
                     | ((mask & RightHigh) ? LED2_Pin : 0u)
                     | ((mask & LeftHigh) ? LED3_Pin : 0u)
                     | ((mask & Blue) ? LED5_Pin : 0u);
    GPIOB->BSRR = b | ((all ^ b) << 16);
    GPIOA->BSRR = (mask & LeftLow) ? LED4_Pin : (uint32_t(LED4_Pin) << 16);
}

void sendStatus(const View& v)
{
    if (!online || v.now-lastCommand >= 1000) { online = false; return; }
    if (v.now-statusAt < 100 || !HAL_CAN_GetTxMailboxesFreeLevel(&hcan)) return;
    statusAt = v.now;
    CAN_TxHeaderTypeDef header{};
    header.StdId = 0x201;
    header.IDE = CAN_ID_STD;
    header.RTR = CAN_RTR_DATA;
    header.DLC = 8;
    uint8_t data[8];
    v.status(data);
    uint32_t mailbox;
    HAL_CAN_AddTxMessage(&hcan, &header, data, &mailbox);
}
} // namespace

void App_Init()
{
    if (HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL) != HAL_OK) Error_Handler();
    const uint32_t now = HAL_GetTick();
    controller.init(now, TIM3->CNT);
    const Fault cause = protection::resetFault();
    if (cause != Fault::None) controller.trip(cause);
    foregroundAt = now;
    ready = true;
}

void App_CanRx(const uint8_t data[8], uint32_t timestamp)
{
    Command cmd;
    if (!ready || !decode(data,timestamp,cmd)) return;
    const unsigned n = queued;
    if (n >= queueSize) { overflow = true; return; }
    queue[n] = cmd;
    queued = n+1;
}

void App_CanOverrun() { overflow = true; }
void App_ReportStall() { stall = true; }

void App_Tick1ms()
{
    if (!ready) return;
    const uint32_t now = HAL_GetTick();
    Input in{};
    in.keys = readKeys();
    in.encoder = TIM3->CNT;
    in.stall = stall;
    in.late = now-foregroundAt > 100;
    in.busError = hcan.State != HAL_CAN_STATE_LISTENING || (CAN1->ESR & CAN_ESR_BOFF);
    {
        Lock lock;
        in.lowVoltage = protection::takeLowVoltage();
        in.count = queued;
        for (unsigned i=0; i<in.count; ++i) in.frames[i] = queue[i];
        queued = 0;
        in.overflow = overflow;
        overflow = false;
    }
    if (in.count) {
        online = true;
        lastCommand = in.frames[in.count-1].at;
    }
    const auto& v = controller.view();
    const bool confirming = requiresLocalAck(v.fault);
    controller.tick(now,in);
    {
        // PVD may have interrupted the decision above. Recheck inside a
        // bounded critical section before enabling MOE or clearing a latch.
        Lock lock;
        const bool dropped = in.lowVoltage || protection::takeLowVoltage();
        if (dropped && !requiresReset(v.fault)) controller.trip(Fault::Voltage);
        if (confirming && v.fault == Fault::None) protection::acknowledge();
        if (!motor::apply(v,dropped) && v.fault != Fault::Pwm)
            controller.trip(Fault::Pwm);
    }
    lamps(v.lamps());
    sendStatus(v);
    watchdog::completed(now, !in.late && v.fault != Fault::Timing && motor::healthy());
}

void App_Run()
{
    static uint32_t sampled;
    static View snapshot;
    const uint32_t now = HAL_GetTick();
    foregroundAt = now;
    if (now != sampled) {
        Lock lock;
        snapshot = controller.view();
        sampled = now;
    }
    bridge::display(snapshot);
    // Normal control faults are healthy when outputs are verified off.
    // A stalled foreground, stalled tick or timing fault must never feed.
    Lock lock;
    watchdog::service(HAL_GetTick());
}
