/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    adc.c
  * @brief   This file provides code for the configuration
  *          of the ADC instances.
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
/* Includes ------------------------------------------------------------------*/
#include "adc.h"

/* USER CODE BEGIN 0 */

#include "bms-tasks.h"
#include "eagletrt.h"
#include "eagletrt-api.h"

#include "defines.h"
#include "current-api.h"
#include "feedback-api.h"
#include "sensing-api.h"
#include "sensing.h"
#include "stm32c0xx_hal_adc.h"
#include "temperature-api.h"
#include "bms-tasks-api.h"
#include "types.h"

#define ADC_FULL_SCALE ((float)((1UL << ADC_RESOLUTION_BITS) - 1UL))
#define ADC_VDDA_NOMINAL_V (3.3F)

EAGLETRT_STATIC EAGLETRT_VOLATILE uint16_t adc_buffer[ADC_READ_COUNT] = { 0 }; /*!< Raw DMA destination, written by the DMA only. */
EAGLETRT_STATIC EAGLETRT_VOLATILE bool adc_dma_complete;
EAGLETRT_STATIC EAGLETRT_VOLATILE bool adc_dma_in_flight;

EAGLETRT_STATIC size_t adc_mux_channel;             /*!< The multiplexer channel currently selected. */
EAGLETRT_STATIC volt adc_vdda = ADC_VDDA_NOMINAL_V; /*!< Supply voltage measured through VREFINT in V. */

EAGLETRT_STATIC float adc_pin_voltages[ADC_READ_COUNT]; /*!< Converted pin voltages in V, written by adc_routine() only. */

/*!
 * \defgroup         ntc_health Thresholds telling a real NTC reading from a broken channel.
 *
 * \details          The multiplexer common node is pulled up to 3V3 through R59 and each
 *                   NTC pulls it down. A channel with no NTC on it therefore parks at the
 *                   pull-up rail and a shorted one sits at ground, neither of which the
 *                   volt-to-celsius fit can represent. The open threshold is a fraction of
 *                   the measured VDDA rather than a fixed voltage so it tracks the supply,
 *                   and it sits above the top of the fitted range, so it can only ever
 *                   flag readings that were already unusable.
 *
 * \{
 */

#define ADC_NTC_OPEN_RATIO (0.95F) /*!< Fraction of VDDA at or above which the channel counts as open. */
#define ADC_NTC_SHORT_V (0.05F)    /*!< Voltage at or below which the channel counts as shorted. */

/*! \} */

/*! Window in which the measured +5 V rail is trusted for the Hall sensor conversions. */
#define ADC_ACS_SUPPLY_MIN_V (4.0F)
#define ADC_ACS_SUPPLY_MAX_V (5.5F)

/*!
 * \brief            Transfer function of a ratiometric Allegro bidirectional Hall sensor.
 *
 * \details          Both current sensors on the board are this shape: they idle at
 *                   a fixed fraction of their supply and move a fixed number of
 *                   volts per ampere, with both figures scaling with the supply.
 */

/*!
 * \brief            .
 *
 * \param[in]        raw.
 * \param[in]        reference.
 *
 * \returns          .
 */
EAGLETRT_STATIC_INLINE volt prv_adc_raw_to_volt(raw_volt raw, volt reference) {
    return ((volt)raw / ADC_FULL_SCALE) * reference;
}

/*!
 * \brief            Convert the whole raw scan into pin voltages.
 *
 * \details          VREFINT is converted first so that every other channel is
 *                   scaled with the actual supply voltage instead of the nominal
 *                   one. A VREFINT reading of zero (sensor not settled yet) keeps
 *                   the previous value.
 */
EAGLETRT_STATIC void prv_adc_convert_raw_scan(void) {
    const uint16_t vrefint_raw = adc_buffer[ADC_READ_VREFINT];

    if (vrefint_raw != 0U) {
        adc_vdda = (volt)__LL_ADC_CALC_VREFANALOG_VOLTAGE(vrefint_raw, LL_ADC_RESOLUTION_12B) / 1000.F;
    }

    for (size_t i = 0U; i < (size_t)ADC_READ_COUNT; ++i) {
        adc_pin_voltages[i] = prv_adc_raw_to_volt(adc_buffer[i], adc_vdda);
    }
}

/* USER CODE END 0 */

ADC_HandleTypeDef hadc1;
DMA_HandleTypeDef hdma_adc1;

/* ADC1 init function */
void MX_ADC1_Init(void) {

    /* USER CODE BEGIN ADC1_Init 0 */

    /* USER CODE END ADC1_Init 0 */

    ADC_ChannelConfTypeDef sConfig = { 0 };

    /* USER CODE BEGIN ADC1_Init 1 */

    /* USER CODE END ADC1_Init 1 */

    /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc1.Init.ScanConvMode = ADC_SCAN_SEQ_FIXED;
    hadc1.Init.EOCSelection = ADC_EOC_SEQ_CONV;
    hadc1.Init.LowPowerAutoWait = DISABLE;
    hadc1.Init.LowPowerAutoPowerOff = DISABLE;
    hadc1.Init.ContinuousConvMode = DISABLE;
    hadc1.Init.NbrOfConversion = 16;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.DMAContinuousRequests = ENABLE;
    hadc1.Init.Overrun = ADC_OVR_DATA_PRESERVED;
    hadc1.Init.SamplingTimeCommon1 = ADC_SAMPLETIME_160CYCLES_5;
    hadc1.Init.OversamplingMode = DISABLE;
    hadc1.Init.TriggerFrequencyMode = ADC_TRIGGER_FREQ_HIGH;
    if (HAL_ADC_Init(&hadc1) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_0;
    sConfig.Rank = ADC_RANK_CHANNEL_NUMBER;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_1;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_2;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_6;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_7;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_TEMPSENSOR;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_VREFINT;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_8;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_VDDA;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_VSSA;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_17;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_18;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_19;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_20;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_21;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }

    /** Configure Regular Channel
  */
    sConfig.Channel = ADC_CHANNEL_22;
    if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK) {
        Error_Handler();
    }
    /* USER CODE BEGIN ADC1_Init 2 */

    /*! Calibrate the ADC once, while it is still disabled: without this the
        offset error of the conversions is well above the accuracy the NTC
        divider needs. */
    if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK) {
        Error_Handler();
    }

    /*! Park the multiplexer on the first NTC so the very first scan is valid. */
    // prv_adc_mux_select(adc_mux_channel);

    /* USER CODE END ADC1_Init 2 */
}

void HAL_ADC_MspInit(ADC_HandleTypeDef *adcHandle) {

    GPIO_InitTypeDef GPIO_InitStruct = { 0 };
    RCC_PeriphCLKInitTypeDef PeriphClkInit = { 0 };
    if (adcHandle->Instance == ADC1) {
        /* USER CODE BEGIN ADC1_MspInit 0 */

        /* USER CODE END ADC1_MspInit 0 */

        /** Initializes the peripherals clocks
  */
        PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
        PeriphClkInit.AdcClockSelection = RCC_ADCCLKSOURCE_SYSCLK;
        if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK) {
            Error_Handler();
        }

        /* ADC1 clock enable */
        __HAL_RCC_ADC_CLK_ENABLE();

        __HAL_RCC_GPIOA_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();
        /**ADC1 GPIO Configuration
    PA0     ------> ADC1_IN0
    PA1     ------> ADC1_IN1
    PA2     ------> ADC1_IN2
    PA6     ------> ADC1_IN6
    PA7     ------> ADC1_IN7
    PB0     ------> ADC1_IN17
    PB1     ------> ADC1_IN18
    PB2     ------> ADC1_IN19
    PB10     ------> ADC1_IN20
    PB11     ------> ADC1_IN21
    PB12     ------> ADC1_IN22
    PA8     ------> ADC1_IN8
    */
        GPIO_InitStruct.Pin = MCU_5V_SENSE_Pin | VSUP_SENSE_MCU_Pin | VOUT_FB_MCU_Pin | OUTPUT_EN_FB_MCU_Pin | OUT_FUSE_FB_MCU_Pin | VIN_SENSE_MCU_Pin;
        GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
        GPIO_InitStruct.Pull = GPIO_NOPULL;
        HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

        GPIO_InitStruct.Pin = I_OUT_SENSE_Pin | LVMS_OUT_SENSE_Pin | NTC_SENSE_MCU_Pin | VIN_UNFUSED_SENSE_MCU_Pin | I_CHRG_SENSE_MCU_Pin | V_CHRG_SENSE_MCU_Pin;
        GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
        GPIO_InitStruct.Pull = GPIO_NOPULL;
        HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

        /* ADC1 DMA Init */
        /* ADC1 Init */
        hdma_adc1.Instance = DMA1_Channel1;
        hdma_adc1.Init.Request = DMA_REQUEST_ADC1;
        hdma_adc1.Init.Direction = DMA_PERIPH_TO_MEMORY;
        hdma_adc1.Init.PeriphInc = DMA_PINC_DISABLE;
        hdma_adc1.Init.MemInc = DMA_MINC_ENABLE;
        hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
        hdma_adc1.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
        hdma_adc1.Init.Mode = DMA_NORMAL;
        hdma_adc1.Init.Priority = DMA_PRIORITY_LOW;
        if (HAL_DMA_Init(&hdma_adc1) != HAL_OK) {
            Error_Handler();
        }

        __HAL_LINKDMA(adcHandle, DMA_Handle, hdma_adc1);

        /* ADC1 interrupt Init */
        HAL_NVIC_SetPriority(ADC1_IRQn, 0, 0);
        HAL_NVIC_EnableIRQ(ADC1_IRQn);
        /* USER CODE BEGIN ADC1_MspInit 1 */

        /* USER CODE END ADC1_MspInit 1 */
    }
}

void HAL_ADC_MspDeInit(ADC_HandleTypeDef *adcHandle) {

    if (adcHandle->Instance == ADC1) {
        /* USER CODE BEGIN ADC1_MspDeInit 0 */

        /* USER CODE END ADC1_MspDeInit 0 */
        /* Peripheral clock disable */
        __HAL_RCC_ADC_CLK_DISABLE();

        /**ADC1 GPIO Configuration
    PA0     ------> ADC1_IN0
    PA1     ------> ADC1_IN1
    PA2     ------> ADC1_IN2
    PA6     ------> ADC1_IN6
    PA7     ------> ADC1_IN7
    PB0     ------> ADC1_IN17
    PB1     ------> ADC1_IN18
    PB2     ------> ADC1_IN19
    PB10     ------> ADC1_IN20
    PB11     ------> ADC1_IN21
    PB12     ------> ADC1_IN22
    PA8     ------> ADC1_IN8
    */
        HAL_GPIO_DeInit(GPIOA, MCU_5V_SENSE_Pin | VSUP_SENSE_MCU_Pin | VOUT_FB_MCU_Pin | OUTPUT_EN_FB_MCU_Pin | OUT_FUSE_FB_MCU_Pin | VIN_SENSE_MCU_Pin);

        HAL_GPIO_DeInit(GPIOB, I_OUT_SENSE_Pin | LVMS_OUT_SENSE_Pin | NTC_SENSE_MCU_Pin | VIN_UNFUSED_SENSE_MCU_Pin | I_CHRG_SENSE_MCU_Pin | V_CHRG_SENSE_MCU_Pin);

        /* ADC1 DMA DeInit */
        HAL_DMA_DeInit(adcHandle->DMA_Handle);

        /* ADC1 interrupt Deinit */
        HAL_NVIC_DisableIRQ(ADC1_IRQn);
        /* USER CODE BEGIN ADC1_MspDeInit 1 */

        /* USER CODE END ADC1_MspDeInit 1 */
    }
}

/* USER CODE BEGIN 1 */

enum SensingReturnCode adc_start_scan(void) {
    if (adc_dma_in_flight) {
        return SENSING_RC_ADC_BUSY;
    }

    adc_dma_complete = false;
    adc_dma_in_flight = true;

    if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buffer, ADC_READ_COUNT) != HAL_OK) {
        adc_dma_in_flight = true;
        return SENSING_RC_ERROR;
    }

    return SENSING_RC_OK;
}

enum SensingReturnCode adc_take_scan(struct SensingAdcScan *scan) {
    if (scan == NULL) {
        return SENSING_RC_NULL_POINTER;
    }

    if (!adc_dma_complete) {
        return SENSING_RC_ADC_BUSY;
    }

    adc_dma_complete = false;
    adc_dma_in_flight = false;

    prv_adc_convert_raw_scan();

    scan->mux_channel = adc_mux_channel;
    scan->vdda = adc_vdda;
    scan->mcu_5v_pin = adc_pin_voltages[ADC_READ_MCU_5V_SENSE];
    scan->vsup_pin = adc_pin_voltages[ADC_READ_VSUP_SENSE];
    scan->vout_feedback_pin = adc_pin_voltages[ADC_READ_VOUT_FB];
    scan->output_enable_feedback_pin = adc_pin_voltages[ADC_READ_OUTPUT_EN_FB];
    scan->output_fuse_feedback_pin = adc_pin_voltages[ADC_READ_OUT_FUSE_FB];
    scan->vin_pin = adc_pin_voltages[ADC_READ_VIN_SENSE];
    scan->mcu_temperature_sensor_pin = adc_pin_voltages[ADC_READ_MCU_TEMPSENSOR];
    scan->output_current_sense_pin = adc_pin_voltages[ADC_READ_I_OUT_SENSE];
    scan->lvms_output_pin = adc_pin_voltages[ADC_READ_LVMS_OUT_SENSE];
    scan->ntc_sense_pin = adc_pin_voltages[ADC_READ_NTC_SENSE];
    scan->vin_unfused_pin = adc_pin_voltages[ADC_READ_VIN_UNFUSED_SENSE];
    scan->charger_current_sense_pin = adc_pin_voltages[ADC_READ_I_CHRG_SENSE];
    scan->charger_voltage_pin = adc_pin_voltages[ADC_READ_V_CHRG_SENSE];

    return SENSING_RC_OK;
}

void adc_stop_scan(void) {
    if (adc_dma_in_flight) {
        EAGLETRT_API_UNUSED(HAL_ADC_Stop_DMA(&hadc1));
    }

    adc_dma_complete = false;
    adc_dma_in_flight = false;
}

void adc_select_mux(size_t channel) {
    channel %= DEFINES_NTC_MUX_CHANNEL_COUNT;

    HAL_GPIO_WritePin(MUX_A0_MCU_GPIO_Port, MUX_A0_MCU_Pin, (channel & 0x1U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(MUX_A1_MCU_GPIO_Port, MUX_A1_MCU_Pin, (channel & 0x2U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(MUX_A2_MCU_GPIO_Port, MUX_A2_MCU_Pin, (channel & 0x4U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(MUX_A3_MCU_GPIO_Port, MUX_A3_MCU_Pin, (channel & 0x8U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc) {
    if (hadc->Instance != ADC1) {
        return;
    }

    adc_dma_complete = true;
    adc_dma_in_flight = false;

    sensing_api_mark_adc_scan_complete();
}

/* USER CODE END 1 */
