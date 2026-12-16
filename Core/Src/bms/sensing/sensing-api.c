/*!
 * \file            sensing-api.c
 * \date            2026-11-25
 * \authors         Mirko Lana [mirko.lana@eagletrt.it]
 *
 * \brief           TBD.
 */

#include "sensing.h"
#include "sensing-api.h"
#include "feedback.h"
#include "feedback-api.h"
#include "current-api.h"
#include "temperature.h"
#include "temperature-api.h"
#include "scheduler-api.h"

#include "eagletrt.h"
#include "eagletrt-api.h"
#include "watchdogs-api.h"

static constexpr uint8_t sensing_adc_resolution_bits = 12U;
static constexpr float sensing_adc_full_scale = (float)((1UL << sensing_adc_resolution_bits) - 1UL);
static constexpr volt sensing_adc_vdda_nominal = 3.3F;
static constexpr volt sensing_vrefint_cal_vref = 3.0F;

static constexpr volt sensing_acs_supply_min_v = 4.0F;
static constexpr volt sensing_acs_supply_max_v = 5.5F;

static constexpr volt sensing_ntc_open_ratio = 0.95F;
static constexpr volt sensing_ntc_short_v = 0.05F;

EAGLETRT_STATIC const struct SensingAcsSensor sensing_acs_charger = {
    .supply_nominal_v = DEFINES_SENSE_I_CHRG_SUPPLY_NOMINAL_V,
    .zero_ratio = DEFINES_SENSE_I_CHRG_ZERO_RATIO,
    .sensitivity_v_a = DEFINES_SENSE_I_CHRG_SENSITIVITY_V_A,
};

EAGLETRT_STATIC const struct SensingAcsSensor sensing_acs_output = {
    .supply_nominal_v = DEFINES_SENSE_I_OUT_SUPPLY_NOMINAL_V,
    .zero_ratio = DEFINES_SENSE_I_OUT_ZERO_RATIO,
    .sensitivity_v_a = DEFINES_SENSE_I_OUT_SENSITIVITY_V_A,
};

EAGLETRT_STATIC const float sensing_channel_gain[SENSING_ADC_CHANNEL_COUNT] = {
    [SENSING_ADC_CHANNEL_MCU_5V_SENSE] = DEFINES_SENSE_MCU_5V_GAIN,
    [SENSING_ADC_CHANNEL_VSUP_SENSE] = DEFINES_SENSE_VSUP_GAIN,
    [SENSING_ADC_CHANNEL_VOUT_FB] = DEFINES_SENSE_VOUT_GAIN,
    [SENSING_ADC_CHANNEL_OUTPUT_EN_FB] = 1.F,
    [SENSING_ADC_CHANNEL_OUT_FUSE_FB] = 1.F,
    [SENSING_ADC_CHANNEL_VIN_SENSE] = DEFINES_SENSE_VIN_GAIN,
    [SENSING_ADC_CHANNEL_MCU_TEMPSENSOR] = 1.F,
    [SENSING_ADC_CHANNEL_VREFINT] = 1.F,
    [SENSING_ADC_CHANNEL_VDDA] = 1.F,
    [SENSING_ADC_CHANNEL_VSSA] = 1.F,
    [SENSING_ADC_CHANNEL_I_OUT_SENSE] = DEFINES_SENSE_I_OUT_DIVIDER_GAIN,
    [SENSING_ADC_CHANNEL_LVMS_OUT_SENSE] = DEFINES_SENSE_LVMS_OUT_GAIN,
    [SENSING_ADC_CHANNEL_NTC_SENSE] = 1.F,
    [SENSING_ADC_CHANNEL_VIN_UNFUSED_SENSE] = DEFINES_SENSE_VIN_UNFUSED_GAIN,
    [SENSING_ADC_CHANNEL_I_CHRG_SENSE] = DEFINES_SENSE_I_CHRG_DIVIDER_GAIN,
    [SENSING_ADC_CHANNEL_V_CHRG_SENSE] = DEFINES_SENSE_V_CHRG_GAIN,
};

EAGLETRT_STATIC const struct SensingFeedbackSource sensing_feedback_sources[FEEDBACK_COUNT] = {
    [FEEDBACK_SUPPLY_ENABLE_NEGATED] = { SENSING_SOURCE_GPIO, SENSING_GPIO_SUPPLY_EN_FB },
    [FEEDBACK_SUPPLY_DELAY] = { SENSING_SOURCE_GPIO, SENSING_GPIO_SUPPLY_DELAY_FB },
    [FEEDBACK_CHARGE_STATUS_NEGATED] = { SENSING_SOURCE_GPIO, SENSING_GPIO_CHRG_STATUS_FB },
    [FEEDBACK_CHARGE_VIN_VALID_NEGATED] = { SENSING_SOURCE_GPIO, SENSING_GPIO_CHRG_VIN_VALID_FB },
    [FEEDBACK_OUTPUT_ENABLE_NEGATED] = { SENSING_SOURCE_ADC, SENSING_ADC_CHANNEL_OUTPUT_EN_FB },
    [FEEDBACK_OUTPUT_DELAY] = { SENSING_SOURCE_GPIO, SENSING_GPIO_OUTPUT_DELAY_FB },
    [FEEDBACK_OUTPUT_FUSE] = { SENSING_SOURCE_ADC, SENSING_ADC_CHANNEL_OUT_FUSE_FB },
    [FEEDBACK_VOUT] = { SENSING_SOURCE_ADC, SENSING_ADC_CHANNEL_VOUT_FB },
};

EAGLETRT_STATIC struct SensingHandler sensing_handler;

/*!
 * \brief            Convert a value gathered from an ADC to a voltage in V.
 *
 * \param[in]        raw The raw value to convert.
 * \param[in]        reference The voltage reference in V.
 *
 * \returns          volt The converted sample in V.
 */
EAGLETRT_STATIC_INLINE volt prv_adc_raw_to_volt(raw_volt raw, volt reference) {
    return ((volt)raw / sensing_adc_full_scale) * reference;
}

EAGLETRT_STATIC_INLINE volt prv_sensing_api_pin_voltage(enum SensingAdcChannel channel) {
    return prv_adc_raw_to_volt(sensing_handler.adc_samples[channel], sensing_handler.vdda);
}

EAGLETRT_STATIC void prv_sensing_api_update_vdda(void) {
    const raw_volt vrefint_raw = sensing_handler.adc_samples[SENSING_ADC_CHANNEL_VREFINT];

    if (vrefint_raw == 0U || sensing_handler.vrefint_cal == 0U) {
        return;
    }

    sensing_handler.vdda = sensing_vrefint_cal_vref * (volt)sensing_handler.vrefint_cal / (volt)vrefint_raw;
}

/*!
 * \brief           Turn a Hall sensor output voltage into a current.
 *
 * \details         The sensors are ratiometric, so the +5 V rail the board
 *                  measures is used for both the quiescent point and the
 *                  sensitivity. If that reading is not plausible (rail down,
 *                  sense line open) the nominal supply is used instead, rather
 *                  than dividing by something meaningless.
 *
 * \param[in]       sensor        The sensor's transfer function.
 * \param[in]       sensed_output The sensor output in V, divider already undone.
 * \param[in]       supply        The measured sensor supply in V.
 *
 * \returns         ampere The current in A, sign as the sensor sees it.
 */
EAGLETRT_STATIC ampere prv_sensing_api_acs_decode(
    const struct SensingAcsSensor *sensor,
    volt sensed_output,
    volt supply) {

    if (supply < sensing_acs_supply_min_v || supply > sensing_acs_supply_max_v) {
        supply = sensor->supply_nominal_v;
    }

    const volt zero = supply * sensor->zero_ratio;
    const float sensitivity = sensor->sensitivity_v_a * (supply / sensor->supply_nominal_v);

    return (ampere)((sensed_output - zero) / sensitivity);
}

EAGLETRT_STATIC void prv_sensing_api_process_ntc(void) {
    const size_t channel = sensing_handler.mux_channel;

    if (channel >= DEFINES_CELLS_NTC_COUNT) {
        return;
    }

    const volt ntc = prv_sensing_api_pin_voltage(SENSING_ADC_CHANNEL_NTC_SENSE);
    enum TemperatureStatus status = TEMPERATURE_STATUS_OK;

    if (ntc >= sensing_handler.vdda * sensing_ntc_open_ratio) {
        status = TEMPERATURE_STATUS_OPEN;
    } else if (ntc <= sensing_ntc_short_v) {
        status = TEMPERATURE_STATUS_SHORTED;
    }

    EAGLETRT_API_UNUSED(temperature_api_update_temperature_status(channel, status));

    if (status == TEMPERATURE_STATUS_OK) {
        EAGLETRT_API_UNUSED(temperature_api_update_temperature(channel, temperature_api_volt_to_celsius(ntc)));
    }
}

EAGLETRT_STATIC void prv_sensing_api_process_feedbacks(void) {
    for (size_t i = 0U; i < (size_t)FEEDBACK_COUNT; ++i) {
        const struct SensingFeedbackSource *src = &sensing_feedback_sources[i];

        volt value = 0.F;
        if (src->source == SENSING_SOURCE_ADC) {
            value = prv_sensing_api_pin_voltage(src->index);
        } else if (sensing_handler.read_gpio(src->index)) {
            value = sensing_handler.vdda;
        }

        EAGLETRT_API_UNUSED(feedback_api_set_analog((enum Feedback)i, value));
    }
}

EAGLETRT_STATIC void prv_sensing_api_process_adc_scan(void) {
    prv_sensing_api_update_vdda();

    const volt mcu_5v = sensing_api_get_voltage(SENSING_ADC_CHANNEL_MCU_5V_SENSE);
    const volt acs_output = sensing_api_get_voltage(SENSING_ADC_CHANNEL_I_OUT_SENSE);
    const volt acs_charger = sensing_api_get_voltage(SENSING_ADC_CHANNEL_I_CHRG_SENSE);

    EAGLETRT_API_UNUSED(current_api_set_output_current(
        DEFINES_SENSE_I_OUT_DIRECTION * prv_sensing_api_acs_decode(&sensing_acs_output, acs_output, mcu_5v)));
    EAGLETRT_API_UNUSED(current_api_set_charger_current(
        prv_sensing_api_acs_decode(&sensing_acs_charger, acs_charger, mcu_5v)));

    prv_sensing_api_process_feedbacks();
    prv_sensing_api_process_ntc();
}

EAGLETRT_STATIC void prv_sensing_api_adc_timeout_callback(void) {
    sensing_handler.scan_stop();
    sensing_handler.state = SENSING_STATE_IDLE;
}

EAGLETRT_STATIC enum SensingReturnCode prv_sensing_api_handle_state(void) {
    enum SensingReturnCode res = SENSING_RC_OK;

    switch (sensing_handler.state) {
        case SENSING_STATE_IDLE:
            res = sensing_handler.scan_start(sensing_handler.adc_samples, SENSING_ADC_CHANNEL_COUNT);

            if (res == SENSING_RC_OK) {
                scheduler_api_watchdog_pet(&sensing_handler.adc_watchdog);
                sensing_handler.state = SENSING_STATE_SCANNING;
            }
            break;

        case SENSING_STATE_CONVERTING:
            scheduler_api_watchdog_pet(&sensing_handler.adc_watchdog);

            prv_sensing_api_process_adc_scan();

            sensing_handler.mux_channel = (sensing_handler.mux_channel + 1U) % DEFINES_NTC_MUX_USED_CHANNEL_COUNT;
            sensing_handler.select_mux(sensing_handler.mux_channel);

            sensing_handler.state = SENSING_STATE_IDLE;
            break;

        case SENSING_STATE_SCANNING:
        default:
            break;
    }

    return res;
}

enum SensingReturnCode sensing_api_init(
    sensing_adc_scan_start_callback scan_start,
    sensing_adc_scan_stop_callback scan_stop,
    sensing_adc_select_mux_callback select_mux,
    sensing_gpio_read_callback read_gpio,
    uint16_t vrefint_cal) {
    if (sensing_handler.is_initialized) {
        return SENSING_RC_OK;
    }

    if (scan_start == NULL || scan_stop == NULL || select_mux == NULL || read_gpio == NULL) {
        return SENSING_RC_NULL_POINTER;
    }

    sensing_handler.scan_start = scan_start;
    sensing_handler.scan_stop = scan_stop;
    sensing_handler.select_mux = select_mux;
    sensing_handler.read_gpio = read_gpio;
    sensing_handler.state = SENSING_STATE_IDLE;
    sensing_handler.vrefint_cal = vrefint_cal;
    sensing_handler.vdda = sensing_adc_vdda_nominal;
    sensing_handler.mux_channel = 0U;
    sensing_handler.is_watchdog_started = false;

    EAGLETRT_API_UNUSED(watchdogs_api_init_watchdog(
        &sensing_handler.adc_watchdog,
        sensing_adc_watchdog_timeout_ms,
        prv_sensing_api_adc_timeout_callback));

    sensing_handler.select_mux(sensing_handler.mux_channel);
    sensing_handler.is_initialized = true;

    return SENSING_RC_OK;
}

volt sensing_api_get_voltage(enum SensingAdcChannel channel) {
    if (channel >= SENSING_ADC_CHANNEL_COUNT) {
        return 0.F;
    }

    return prv_sensing_api_pin_voltage(channel) / sensing_channel_gain[channel];
}

volt sensing_api_get_vdda(void) {
    return sensing_handler.vdda;
}

void sensing_api_mark_adc_scan_complete(void) {
    if (sensing_handler.state != SENSING_STATE_SCANNING) {
        return;
    }

    sensing_handler.state = SENSING_STATE_CONVERTING;
}

enum SensingReturnCode sensing_api_routine_task(uint8_t task_id) {
    EAGLETRT_API_UNUSED(task_id);

    if (!sensing_handler.is_initialized) {
        return SENSING_RC_NOT_INITIALIZED;
    }

    if (!sensing_handler.is_watchdog_started) {
        scheduler_api_watchdog_start(&sensing_handler.adc_watchdog);
        sensing_handler.is_watchdog_started = true;
    }

    return prv_sensing_api_handle_state();
}
