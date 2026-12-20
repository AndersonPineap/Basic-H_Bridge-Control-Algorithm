/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f1xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define KEY_BRAKE_Pin GPIO_PIN_1
#define KEY_BRAKE_GPIO_Port GPIOA
#define KEY_CAN_MODE_Pin GPIO_PIN_2
#define KEY_CAN_MODE_GPIO_Port GPIOA
#define KEY_START_Pin GPIO_PIN_3
#define KEY_START_GPIO_Port GPIOA
#define KEY_FORWARD_Pin GPIO_PIN_4
#define KEY_FORWARD_GPIO_Port GPIOA
#define KEY_REVERSE_Pin GPIO_PIN_5
#define KEY_REVERSE_GPIO_Port GPIOA
#define KEY_ENCODER_Pin GPIO_PIN_0
#define KEY_ENCODER_GPIO_Port GPIOB
#define LED5_Pin GPIO_PIN_1
#define LED5_GPIO_Port GPIOB
#define BOOT1_Pin GPIO_PIN_2
#define BOOT1_GPIO_Port GPIOB
#define BRIDGE_L_LIN_Pin GPIO_PIN_13
#define BRIDGE_L_LIN_GPIO_Port GPIOB
#define BRIDGE_R_LIN_Pin GPIO_PIN_14
#define BRIDGE_R_LIN_GPIO_Port GPIOB
#define BRIDGE_L_HIN_Pin GPIO_PIN_8
#define BRIDGE_L_HIN_GPIO_Port GPIOA
#define BRIDGE_R_HIN_Pin GPIO_PIN_9
#define BRIDGE_R_HIN_GPIO_Port GPIOA
#define LED4_Pin GPIO_PIN_15
#define LED4_GPIO_Port GPIOA
#define LED3_Pin GPIO_PIN_3
#define LED3_GPIO_Port GPIOB
#define LED2_Pin GPIO_PIN_4
#define LED2_GPIO_Port GPIOB
#define LED1_Pin GPIO_PIN_5
#define LED1_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
