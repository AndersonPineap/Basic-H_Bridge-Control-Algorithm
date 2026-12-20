#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

void App_EarlyInit(void);
void App_ClockFailure(void);
void App_ClockDiagnostic(void);
void App_Init(void);
void App_Run(void);
void App_Tick1ms(void);
void App_CanRx(const uint8_t data[8], uint32_t timestamp);
void App_CanOverrun(void);
/* Optional, active-high external stall indication. A trip latches until reset. */
void App_ReportStall(void);

#ifdef __cplusplus
}
#endif
