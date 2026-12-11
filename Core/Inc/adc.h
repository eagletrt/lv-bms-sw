/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    adc.h
  * @brief   This file contains all the function prototypes for
  *          the adc.c file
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
#ifndef __ADC_H__
#define __ADC_H__

#include "sensing.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* USER CODE BEGIN Includes */

#include <stdbool.h>
#include <stddef.h>

#include "types.h"

/* USER CODE END Includes */

extern ADC_HandleTypeDef hadc1;

/* USER CODE BEGIN Private defines */

#define ADC_RESOLUTION_BITS (12U)  /*!< ADC resolution in bits, has to match hadc1.Init.Resolution. */

/*!
 * \brief            Index of every conversion inside the ADC1 DMA buffer.
 *
 * \details          ADC1 runs with the sequencer in "not fully configurable"
 *                   mode (\c ADC_SCAN_SEQ_FIXED), which converts the enabled
 *                   channels in ascending channel-number order, no matter in
 *                   which order they were configured. This enum therefore has to
 *                   stay sorted by ADC channel number, and its length has to
 *                   match exactly the number of channels enabled in
 *                   MX_ADC1_Init(), otherwise the DMA transfer and the buffer go
 *                   out of sync.
 */
enum AdcRead {
    ADC_READ_MCU_5V_SENSE,      /*!< CH0  - PA0  - 5 V rail sense */
    ADC_READ_VSUP_SENSE,        /*!< CH1  - PA1  - supply voltage sense */
    ADC_READ_VOUT_FB,           /*!< CH2  - PA2  - output voltage feedback */
    ADC_READ_OUTPUT_EN_FB,      /*!< CH6  - PA6  - relay coil feedback */
    ADC_READ_OUT_FUSE_FB,       /*!< CH7  - PA7  - output fuse feedback */
    ADC_READ_VIN_SENSE,         /*!< CH8  - PA8  - fused input voltage sense */
    ADC_READ_MCU_TEMPSENSOR,    /*!< CH9  - internal MCU temperature sensor */
    ADC_READ_VREFINT,           /*!< CH10 - internal voltage reference */
    ADC_READ_VDDA,              /*!< CH15 - internal VDDA */
    ADC_READ_VSSA,              /*!< CH16 - internal VSSA */
    ADC_READ_I_OUT_SENSE,       /*!< CH17 - PB0  - output current sense */
    ADC_READ_LVMS_OUT_SENSE,    /*!< CH18 - PB1  - LVMS output sense */
    ADC_READ_NTC_SENSE,         /*!< CH19 - PB2  - NTC multiplexer output */
    ADC_READ_VIN_UNFUSED_SENSE, /*!< CH20 - PB10 - unfused input voltage sense */
    ADC_READ_I_CHRG_SENSE,      /*!< CH21 - PB11 - charger current sense */
    ADC_READ_V_CHRG_SENSE,      /*!< CH22 - PB12 - charger voltage sense */
    ADC_READ_COUNT              /*!< The number of conversions in a single scan */
};

/*!
 * \brief            Lifecycle of a single ADC scan.
 */
enum AdcScanState {
    ADC_SCAN_STATE_SETTLING,   /*!< The multiplexer address just changed, waiting for it to settle. */
    ADC_SCAN_STATE_CONVERTING, /*!< A DMA scan is in flight. */
    ADC_SCAN_STATE_COMPLETE,   /*!< The scan completed, its data is waiting to be processed. */
};

/* USER CODE END Private defines */

void MX_ADC1_Init(void);

/* USER CODE BEGIN Prototypes */

/*!
 * \brief            Start a single ADC scan of every enabled channel via DMA.
 *
 */
enum SensingReturnCode adc_start_scan(void);

/*!
 * \brief            Start a single ADC scan of every enabled channel via DMA.
 *
 * \param[out]       scan TBD.
 */
enum SensingReturnCode adc_take_scan(struct SensingAdcScan *scan);

/*!
 * \brief            Start a single ADC scan of every enabled channel via DMA.
 */
void adc_stop_scan(void);

/*!
 * \brief            Start a single ADC scan of every enabled channel via DMA.
 *
 * \param[in]        channel TBD.
 */
void adc_select_mux(size_t channel);

/* USER CODE END Prototypes */

#ifdef __cplusplus
}
#endif

#endif /* __ADC_H__ */
