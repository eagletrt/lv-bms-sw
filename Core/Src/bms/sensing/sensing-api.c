/*!
 * \file            sensing-api.c
 * \date            2026-11-25
 * \authors         Mirko Lana [mirko.lana@eagletrt.it]
 *
 * \brief           TBD.
 */

#include "scheduler-api.h"
#include "scheduler.h"
#include "sensing.h"
#include "sensing-api.h"
#include "feedback.h"
#include "feedback-api.h"
#include "current-api.h"
#include "temperature.h"
#include "temperature-api.h"

#include "eagletrt.h"
#include "eagletrt-api.h"
#include "watchdogs-api.h"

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

static constexpr volt sensing_acs_supply_min_v = 4.0F;
static constexpr volt sensing_acs_supply_max_v = 5.5F;
static constexpr volt sensing_ntc_open_ratio = 0.95F;
static constexpr volt sensing_ntc_short_v = 0.05F;

EAGLETRT_STATIC struct SensingHandler sensing_handler;
EAGLETRT_STATIC struct SensingAdcScan sensing_adc_scan;

/*!
 * \brief           Turn a Hall sensor output voltage into a current.
 *
 * \details         The sensors are ratiometric, so the +5 V rail the board
 *                  measures is used for both the quiescent point and the
 *                  sensitivity. If that reading is not plausible (rail down,
 *                  sense line open) the nominal supply is used instead, rather
 *                  than dividing by something meaningless.
 *
 * \param[in]       sensor   The sensor's transfer function.
 * \param[in]       v_sensed The sensor output in V, divider already undone.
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

EAGLETRT_STATIC void prv_sensing_api_adc_timeout_callback(void) {
    sensing_handler.scan_stop();
    sensing_handler.state = SENSING_STATE_IDLE;
}

EAGLETRT_STATIC void prv_sensing_api_process_adc_scan(const struct SensingAdcScan *scan) {
    const volt mcu_5v = scan->mcu_5v_pin / DEFINES_SENSE_MCU_5V_GAIN;

    sensing_handler.measurements.vdda = scan->vdda;
    sensing_handler.measurements.mcu_5v = mcu_5v;
    sensing_handler.measurements.vin = scan->vin_pin / DEFINES_SENSE_VIN_GAIN;
    sensing_handler.measurements.vin_unfused = scan->vin_unfused_pin / DEFINES_SENSE_VIN_UNFUSED_GAIN;
    sensing_handler.measurements.vsup = scan->vsup_pin / DEFINES_SENSE_VSUP_GAIN;
    sensing_handler.measurements.vout = scan->vout_feedback_pin / DEFINES_SENSE_VOUT_GAIN;
    sensing_handler.measurements.lvms_out = scan->lvms_output_pin / DEFINES_SENSE_LVMS_OUT_GAIN;
    sensing_handler.measurements.charger_voltage = scan->charger_voltage_pin / DEFINES_SENSE_V_CHRG_GAIN;

    const volt acs_output = scan->output_current_sense_pin / DEFINES_SENSE_I_OUT_DIVIDER_GAIN;
    const volt acs_charger = scan->charger_current_sense_pin / DEFINES_SENSE_I_CHRG_DIVIDER_GAIN;

    sensing_handler.measurements.output_current = DEFINES_SENSE_I_OUT_DIRECTION * prv_sensing_api_acs_decode(&sensing_acs_output, acs_output, mcu_5v);
    sensing_handler.measurements.charger_current = prv_sensing_api_acs_decode(&sensing_acs_charger, acs_charger, mcu_5v);

    EAGLETRT_API_UNUSED(feedback_api_set_analog(FEEDBACK_OUTPUT_ENABLE_NEGATED, scan->output_enable_feedback_pin));
    EAGLETRT_API_UNUSED(feedback_api_set_analog(FEEDBACK_OUTPUT_FUSE, scan->output_fuse_feedback_pin));
    EAGLETRT_API_UNUSED(feedback_api_set_analog(FEEDBACK_VOUT, scan->vout_feedback_pin));
    EAGLETRT_API_UNUSED(current_api_set_cells_output_current(sensing_handler.measurements.output_current));

    const size_t channel = scan->mux_channel;
    const volt ntc = scan->ntc_sense_pin;

    sensing_handler.measurements.ntc_voltage[channel] = ntc;

    if (channel < DEFINES_CELLS_NTC_COUNT) {
        enum TemperatureStatus status = TEMPERATURE_STATUS_OK;

        if (ntc >= scan->vdda * sensing_ntc_open_ratio) {
            status = TEMPERATURE_STATUS_OPEN;
        } else if (ntc <= sensing_ntc_short_v) {
            status = TEMPERATURE_STATUS_SHORTED;
        }

        sensing_handler.measurements.ntc_valid[channel] = (status == TEMPERATURE_STATUS_OK);

        EAGLETRT_API_UNUSED(temperature_api_update_temperature_status(channel, status));

        if (status == TEMPERATURE_STATUS_OK) {
            EAGLETRT_API_UNUSED(temperature_api_update_temperature(channel, temperature_api_volt_to_celsius(ntc)));
        }
    }
}

EAGLETRT_STATIC enum SensingReturnCode prv_sensing_api_handle_state(void) {
    static size_t mux_channel = 0;

    switch (sensing_handler.state) {
        case SENSING_STATE_IDLE:
            scheduler_api_watchdog_pet(&sensing_handler.adc_watchdog);
            sensing_handler.state = (sensing_handler.scan_start == SENSING_RC_OK)
                                        ? SENSING_STATE_CONVERTING
                                        : SENSING_STATE_IDLE;
            break;

        case SENSING_STATE_CONVERTING:
            scheduler_api_watchdog_pet(&sensing_handler.adc_watchdog);

            struct SensingAdcScan scan = { 0 };
            sensing_handler.take_scan(&scan); // TODO: error handling (in another issue)
            prv_sensing_api_process_adc_scan(&scan);

            mux_channel++;
            mux_channel %= DEFINES_NTC_MUX_USED_CHANNEL_COUNT;
            sensing_handler.select_mux(mux_channel);

            sensing_handler.state = SENSING_STATE_IDLE;
            break;

        case SENSING_STATE_SCANNING:
        default:
            break;
    }

    return SENSING_RC_OK;
}

enum SensingReturnCode sensing_api_init(
    sensing_adc_scan_start_callback scan_start,
    sensing_adc_take_scan_callback take_scan,
    sensing_adc_scan_stop_callback scan_stop,
    sensing_adc_select_mux_callback select_mux) {
    if (!sensing_handler.is_initialized) {
        return SENSING_RC_OK;
    }

    if (scan_start == NULL || take_scan == NULL || scan_stop == NULL || select_mux == NULL) {
        return SENSING_RC_NULL_POINTER;
    }

    sensing_handler.scan_start = scan_start;
    sensing_handler.take_scan = take_scan;
    sensing_handler.scan_stop = scan_stop;
    sensing_handler.state = SENSING_STATE_IDLE;
    sensing_handler.is_initialized = true;
    sensing_handler.watchdog_started = false;

    EAGLETRT_API_UNUSED(watchdogs_api_init_watchdog(
        &sensing_handler.adc_watchdog,
        sensing_adc_watchdog_timeout_ms,
        prv_sensing_api_adc_timeout_callback));

    return SENSING_RC_OK;
}

void sensing_api_mark_adc_scan_complete(void) {
    if (sensing_handler.state != SENSING_STATE_SCANNING) {
        return;
    }

    sensing_handler.state = SENSING_STATE_CONVERTING;
}

struct SensingMeasurements *sensing_get_measurements(void) {
}

enum SensingReturnCode sensing_api_routine_task(uint8_t task_id) {
    EAGLETRT_API_UNUSED(task_id);

    if (!sensing_handler.is_initialized) {
        return SENSING_RC_NOT_INITIALIZED;
    }

    if (!sensing_handler.watchdog_started) {
        scheduler_api_watchdog_start(&sensing_handler.adc_watchdog);
        sensing_handler.watchdog_started = true;
    }

    return prv_sensing_api_handle_state();
}
