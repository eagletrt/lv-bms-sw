/*!
 * \file            sensing-api.h
 * \date            2026-11-25
 * \authors         Mirko Lana [mirko.lana@eagletrt.it]
 *
 * \brief           TBD.
 */

#ifndef SENSING_API_H
#define SENSING_API_H

#include "sensing.h"
#include "types.h"

/*!
 * \brief            Initialize the sensing module.
 *
 * \param[in]        scan_start  Starts a DMA scan into the given buffer.
 * \param[in]        scan_stop   Aborts a scan in flight.
 * \param[in]        select_mux  Selects the NTC multiplexer channel.
 * \param[in]        read_gpio   Reads one of the digital inputs, true if high.
 * \param[in]        vrefint_cal Factory VREFINT calibration word, 0 to use the nominal VDDA.
 *
 * \retval           SENSING_RC_OK on success
 * \retval           SENSING_RC_NULL_POINTER if a callback is NULL
 */
enum SensingReturnCode sensing_api_init(
    sensing_adc_scan_start_callback scan_start,
    sensing_adc_scan_stop_callback scan_stop,
    sensing_adc_select_mux_callback select_mux,
    sensing_gpio_read_callback read_gpio,
    uint16_t vrefint_cal);

/*!
 * \brief            Notify the module that the DMA scan has completed (call from the ISR).
 */
void sensing_api_mark_adc_scan_complete(void);

/*!
 * \brief            Get the voltage of a channel from the last completed scan.
 *
 * \details          The pin voltage is scaled with the measured VDDA and the
 *                   board divider is undone, so the result is the voltage of
 *                   the sensed node. Channels without a divider return the pin
 *                   voltage.
 *
 * \param[in]        channel The channel to read.
 *
 * \returns          volt The voltage in V, 0 V if \p channel is out of bounds.
 */
volt sensing_api_get_voltage(enum SensingAdcChannel channel);

/*!
 * \brief            Get the VDDA measured through VREFINT.
 *
 * \returns          volt VDDA in V.
 */
volt sensing_api_get_vdda(void);

/*!
 * \brief            Scheduler task: drive the scan state machine.
 *
 * \param[in]        task_id Scheduler task id, unused.
 *
 * \retval           SENSING_RC_OK on success
 * \retval           SENSING_RC_NOT_INITIALIZED if sensing_api_init() was not called
 */
enum SensingReturnCode sensing_api_routine_task(uint8_t task_id);

#endif /*! SENSING_API_H */
