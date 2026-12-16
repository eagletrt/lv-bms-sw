/*!
 * \file            sensing.h
 * \date            2026-11-25
 * \authors         Mirko Lana [mirko.lana@eagletrt.it]
 *
 * \brief           TBD.
 */

#ifndef SENSING_H
#define SENSING_H

#include <stdint.h>

#include "types.h"
#include "watchdogs.h"

constexpr uint32_t sensing_adc_watchdog_timeout_ms = 0U;

enum SensingReturnCode {
    SENSING_RC_OK,
    SENSING_RC_NULL_POINTER,
    SENSING_RC_ADC_BUSY,
    SENSING_RC_NOT_INITIALIZED,
    SENSING_RC_ERROR,
};

/*!
 * \brief            Index of every sample inside the ADC DMA buffer.
 */
enum SensingAdcChannel : uint8_t {
    SENSING_ADC_CHANNEL_MCU_5V_SENSE,      /*!< CH0  - PA0  - 5 V rail sense */
    SENSING_ADC_CHANNEL_VSUP_SENSE,        /*!< CH1  - PA1  - supply voltage sense */
    SENSING_ADC_CHANNEL_VOUT_FB,           /*!< CH2  - PA2  - output voltage feedback */
    SENSING_ADC_CHANNEL_OUTPUT_EN_FB,      /*!< CH6  - PA6  - relay coil feedback */
    SENSING_ADC_CHANNEL_OUT_FUSE_FB,       /*!< CH7  - PA7  - output fuse feedback */
    SENSING_ADC_CHANNEL_VIN_SENSE,         /*!< CH8  - PA8  - fused input voltage sense */
    SENSING_ADC_CHANNEL_MCU_TEMPSENSOR,    /*!< CH9  - internal MCU temperature sensor */
    SENSING_ADC_CHANNEL_VREFINT,           /*!< CH10 - internal voltage reference */
    SENSING_ADC_CHANNEL_VDDA,              /*!< CH15 - internal VDDA */
    SENSING_ADC_CHANNEL_VSSA,              /*!< CH16 - internal VSSA */
    SENSING_ADC_CHANNEL_I_OUT_SENSE,       /*!< CH17 - PB0  - output current sense */
    SENSING_ADC_CHANNEL_LVMS_OUT_SENSE,    /*!< CH18 - PB1  - LVMS output sense */
    SENSING_ADC_CHANNEL_NTC_SENSE,         /*!< CH19 - PB2  - NTC multiplexer output */
    SENSING_ADC_CHANNEL_VIN_UNFUSED_SENSE, /*!< CH20 - PB10 - unfused input voltage sense */
    SENSING_ADC_CHANNEL_I_CHRG_SENSE,      /*!< CH21 - PB11 - charger current sense */
    SENSING_ADC_CHANNEL_V_CHRG_SENSE,      /*!< CH22 - PB12 - charger voltage sense */
    SENSING_ADC_CHANNEL_COUNT              /*!< The number of conversions in a single scan */
};

enum SensingGpio : uint8_t {
    SENSING_GPIO_SUPPLY_EN_FB,
    SENSING_GPIO_SUPPLY_DELAY_FB,
    SENSING_GPIO_CHRG_STATUS_FB,
    SENSING_GPIO_CHRG_VIN_VALID_FB,
    SENSING_GPIO_OUTPUT_DELAY_FB,
    SENSING_GPIO_COUNT
};

enum SensingSource : uint8_t {
    SENSING_SOURCE_ADC,
    SENSING_SOURCE_GPIO
};

struct SensingFeedbackSource {
    enum SensingSource source;
    uint8_t index;
};

enum SensingAdcState : uint8_t {
    SENSING_STATE_IDLE = 0U,
    SENSING_STATE_SCANNING,
    SENSING_STATE_CONVERTING
};

typedef enum SensingReturnCode (*sensing_adc_scan_start_callback)(raw_volt *buffer, size_t size);
typedef void (*sensing_adc_scan_stop_callback)(void);
typedef void (*sensing_adc_select_mux_callback)(size_t channel);
typedef bool (*sensing_gpio_read_callback)(enum SensingGpio gpio);

struct SensingAcsSensor {
    float supply_nominal_v; /*!< Vcc the sensitivity is specified at, in V */
    float zero_ratio;       /*!< Quiescent output as a fraction of Vcc */
    float sensitivity_v_a;  /*!< Output swing per ampere at nominal Vcc, in V/A */
};

struct SensingHandler {
    sensing_adc_scan_start_callback scan_start;
    sensing_adc_scan_stop_callback scan_stop;
    sensing_adc_select_mux_callback select_mux;
    sensing_gpio_read_callback read_gpio;

    enum SensingAdcState state;
    struct Watchdog adc_watchdog;
    raw_volt adc_samples[SENSING_ADC_CHANNEL_COUNT];

    uint16_t vrefint_cal;
    volt vdda;
    size_t mux_channel;

    bool is_initialized;
    bool is_watchdog_started;
};

#endif /*! SENSING_H */
