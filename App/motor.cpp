#include "motor.hpp"
#include "tim.h"

namespace bridge::motor {
namespace {
constexpr uint32_t channels = TIM_CCER_CC1E | TIM_CCER_CC1NE |
                              TIM_CCER_CC2E | TIM_CCER_CC2NE;
constexpr uint32_t period = 3600;
constexpr uint16_t idleBdtr = TIM_BDTR_OSSI | TIM_BDTR_OSSR | TIM_BDTR_BKP | 72u;
constexpr uint32_t dmaConfig = DMA_CCR_DIR | DMA_CCR_MSIZE_0 | DMA_CCR_PSIZE_0 | DMA_CCR_PL;
constexpr uint32_t guardConfig = TIM_CR1_OPM | TIM_CR1_URS;
constexpr uint32_t pwmModes = TIM_CCMR1_OC1PE | TIM_CCMR1_OC2PE |
                              TIM_OCMODE_PWM1 | (TIM_OCMODE_PWM1 << 8);
Phase previous = Phase::Off;
uint32_t left, right, phaseSince;
bool isolated, reverse;

bool configured()
{
    return __HAL_RCC_TIM1_IS_CLK_ENABLED() && __HAL_RCC_TIM2_IS_CLK_ENABLED() &&
        __HAL_RCC_DMA1_IS_CLK_ENABLED() &&
        TIM1->PSC == 0 && TIM1->ARR == period-1 && TIM1->RCR == 0 &&
        TIM1->CCMR1 == pwmModes && TIM1->CR2 == 0 && TIM1->SMCR == 0 &&
        TIM1->DIER == 0 && TIM2->PSC == 7199 && TIM2->ARR == 99 &&
        TIM2->SMCR == 0 && TIM2->CR2 == 0;
}

void off()
{
    Bridge_Off();
    TIM1->CCER = 0;
    TIM1->CR1 &= ~TIM_CR1_CEN;
    TIM2->DIER = 0;
    TIM2->CR1 = guardConfig;
    DMA1_Channel2->CCR &= ~DMA_CCR_EN;
    TIM1->CCR1 = 0;
    TIM1->CCR2 = 0;
    previous = Phase::Off;
    left = right = 0;
}

bool isolate()
{
    off();
    // AT MOST one attempt to drive per reset if the PWM configuration is bad.
    // Hold the pins as GPIO lows even if the alternate function is corrupted.
    __HAL_RCC_TIM1_FORCE_RESET();
    Bridge_HoldPinsLow();
    isolated = true;
    return false;
}

bool guardArmed()
{
    return TIM2->CR1 == (guardConfig | TIM_CR1_CEN) &&
        TIM2->DIER == TIM_DIER_UDE && !(TIM2->SR & TIM_SR_UIF) &&
        DMA1_Channel2->CCR == (dmaConfig | DMA_CCR_EN) &&
        DMA1_Channel2->CNDTR == 1 &&
        DMA1_Channel2->CPAR == reinterpret_cast<uint32_t>(&TIM1->BDTR) &&
        DMA1_Channel2->CMAR == reinterpret_cast<uint32_t>(&idleBdtr) &&
        !(DMA1->ISR & (DMA_ISR_TEIF2 | DMA_ISR_TCIF2));
}

// TIM2_UP is routed to DMA1 channel 2 (RM0008, table 78). The transfer is
// one halfword directly to BDTR, no CPU or interrupt handler required.
// PSC=7199, ARR=99 at 72 MHz gives a 10 ms deadline.
bool armGuard()
{
    TIM2->DIER = 0;
    TIM2->CR1 = guardConfig;
    TIM2->EGR = TIM_EGR_UG;
    TIM2->SR = 0;
    DMA1_Channel2->CCR &= ~DMA_CCR_EN;
    DMA1->IFCR = DMA_IFCR_CGIF2;
    DMA1_Channel2->CPAR = reinterpret_cast<uint32_t>(&TIM1->BDTR);
    DMA1_Channel2->CMAR = reinterpret_cast<uint32_t>(&idleBdtr);
    DMA1_Channel2->CNDTR = 1;
    DMA1_Channel2->CCR = dmaConfig | DMA_CCR_EN;
    TIM2->DIER = TIM_DIER_UDE;
    TIM2->CR1 |= TIM_CR1_CEN;
    return guardArmed();
}
} // namespace

void emergencyOff()
{
    Bridge_Off();
}

bool healthy()
{
    if (isolated) {
        return (RCC->APB2RSTR & RCC_APB2RSTR_TIM1RST) &&
               !(GPIOA->ODR & (BRIDGE_L_HIN_Pin | BRIDGE_R_HIN_Pin)) &&
               !(GPIOB->ODR & (BRIDGE_L_LIN_Pin | BRIDGE_R_LIN_Pin)) &&
               (GPIOA->CRH & 0xffu) == 0x22u && (GPIOB->CRH & 0xff00000u) == 0x2200000u;
    }
    if (!configured()) return false;
    const bool active = previous != Phase::Off;
    return TIM1->BDTR == (idleBdtr | (active ? TIM_BDTR_MOE : 0u)) &&
           TIM1->CCER == (active ? channels : 0u) &&
           TIM1->CR1 == (TIM_CR1_ARPE | (active ? TIM_CR1_CEN : 0u)) &&
           TIM1->CCR1 == left && TIM1->CCR2 == right &&
           (!active || guardArmed());
}

bool apply(const View& v, bool voltageTrip)
{
    if (isolated) return false;
    // A PVD interrupt already dropped MOE asynchronously. Do not classify
    // that expected change as a PWM configuration fault.
    if (voltageTrip) off();
    if (!healthy() || v.duty < 0 || v.duty > maxPercent*10 ||
        (v.phase != Phase::Run && v.duty != 0)) return isolate();
    if (v.phase == Phase::Off) {
        if (previous != Phase::Off) off();
        return healthy() || isolate();
    }
    if (voltageTrip || v.fault != Fault::None || v.boot ||
        (v.switching && v.phase != Phase::Brake)) return isolate();

    // Validate the transition independently of the user-interface state.
    if (v.phase != previous) {
        const bool legal =
            (previous == Phase::Off && v.phase == Phase::Charge) ||
            (previous == Phase::Charge && v.phase == Phase::Run) ||
            ((previous == Phase::Charge || previous == Phase::Run) && v.phase == Phase::Brake);
        if (!legal) return isolate();
        phaseSince = v.now;
    }
    if ((v.phase == Phase::Charge && v.now-phaseSince >= chargeMs) ||
        (v.phase == Phase::Brake && v.now-phaseSince >= brakeMs)) return isolate();

    if (previous == Phase::Off) {
        if (!armGuard()) return isolate();
        reverse = v.reverse;
        TIM1->EGR = TIM_EGR_UG;
        TIM1->CCER = channels;
        TIM1->CR1 |= TIM_CR1_CEN;
        TIM1->BDTR = idleBdtr | TIM_BDTR_MOE;
    } else {
        if (v.reverse != reverse) return isolate();
        // Never reload DMA or MOE during a drive. An expired guard stays off.
        TIM2->CNT = 0;
        const uint32_t pwm = (period*static_cast<uint32_t>(v.duty)+500)/1000;
        left = reverse ? 0 : pwm;
        right = reverse ? pwm : 0;
        TIM1->CR1 |= TIM_CR1_UDIS;
        TIM1->CCR1 = left;
        TIM1->CCR2 = right;
        TIM1->CR1 &= ~TIM_CR1_UDIS;
    }
    previous = v.phase;
    return healthy() || isolate();
}
} // namespace bridge::motor
