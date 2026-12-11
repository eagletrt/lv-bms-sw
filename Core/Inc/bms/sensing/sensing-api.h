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
 * \brief
 *
 * \param[in]
 * \param[in]
 * \param[in]
 * \param[in]
 * 
 * \retval
 */
enum SensingReturnCode sensing_api_init(
    sensing_adc_scan_start_callback scan_start,
    sensing_adc_take_scan_callback take_scan,
    sensing_adc_scan_stop_callback scan_stop,
    sensing_adc_select_mux_callback select_mux);

/*!
 * \brief
 */
void sensing_api_mark_adc_scan_complete(void);

struct SensingMeasurements *sensing_get_measurements(void);

enum SensingReturnCode sensing_api_routine(uint8_t task_id);

#endif /*! SENSING_API_H */
