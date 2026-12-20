#include "app.h"
#include "protection.hpp"
#include "motor.hpp"
#include "screen.hpp"
#include "tim.h"
#include "gpio.h"
#include "i2c.h"

namespace {
using namespace bridge;
constexpr uint16_t voltageMark = 0xA507;
constexpr uint16_t watchdogMark = 0xA508;
constexpr uint16_t clockMark = 0xA50A;
volatile bool voltagePending;
Fault onReset;
}

// Capture before clearing RMVF. Available in a debugger after startup.
volatile uint32_t appResetFlags;

void App_EarlyInit()
{
    appResetFlags = RCC->CSR;
    __HAL_RCC_BKP_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    const auto mark = BKP->DR1;
    if (mark == clockMark) {
        onReset = Fault::Clock;
        BKP->DR1 = 0; // this boot is locked until another reset
    } else if (mark == voltageMark) {
        onReset = Fault::Voltage;
    } else if (mark == watchdogMark ||
               (appResetFlags & (RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF))) {
        onReset = Fault::Watchdog;
        BKP->DR1 = watchdogMark;
    }
    __HAL_RCC_CLEAR_RESET_FLAGS();

    // The F1 CubeMX SYS panel does not configure the PVD threshold.
    // PVDO rises on a voltage drop. Capture even a short dip between ticks.
    PWR_PVDTypeDef pvd{};
    pvd.PVDLevel = PWR_PVDLEVEL_7;
    pvd.Mode = PWR_PVD_MODE_IT_RISING;
    __HAL_PWR_PVD_EXTI_CLEAR_FLAG();
    HAL_PWR_ConfigPVD(&pvd);
    HAL_PWR_EnablePVD();
}

extern "C" void HAL_PWR_PVDCallback(void)
{
    motor::emergencyOff();
    voltagePending = true;
    BKP->DR1 = voltageMark;
}

namespace bridge::protection {
Fault resetFault() { return onReset; }

bool takeLowVoltage()
{
    const bool low = voltagePending || (PWR->CSR & PWR_CSR_PVDO);
    voltagePending = false;
    if (low && BKP->DR1 != voltageMark) BKP->DR1 = voltageMark;
    return low;
}

void acknowledge()
{
    if (BKP->DR1 == voltageMark || BKP->DR1 == watchdogMark) BKP->DR1 = 0;
}
} // namespace bridge::protection

// NMI cannot safely resume an interrupted MOE write. Preserve the reason and
// reset into a locked screen instead of continuing on a different PWM clock.
void App_ClockFailure()
{
    motor::emergencyOff();
    __HAL_RCC_TIM1_FORCE_RESET();
    __HAL_RCC_CLEAR_IT(RCC_IT_CSS);
    BKP->DR1 = clockMark;
    __DSB();
    NVIC_SystemReset();
}

// If HSE never starts, CSS cannot fire. Stay on the reset HSI clock and
// initialize only diagnostics. Do not start CAN, PWM or the control loop.
void App_ClockDiagnostic()
{
    Bridge_HoldPinsLow();
    __HAL_RCC_TIM1_FORCE_RESET();
    if ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI) return;
    SystemCoreClockUpdate();
    if (HAL_InitTick(TICK_INT_PRIORITY) != HAL_OK) return;
    MX_GPIO_Init();
    MX_I2C2_Init();
    View v{};
    v.fault = Fault::Clock;
    for (;;) {
        v.now = HAL_GetTick();
        const auto state = (v.now/125)%2 ? GPIO_PIN_SET : GPIO_PIN_RESET;
        HAL_GPIO_WritePin(GPIOB,LED1_Pin | LED2_Pin | LED3_Pin,state);
        HAL_GPIO_WritePin(GPIOA,LED4_Pin,state);
        display(v);
    }
}
