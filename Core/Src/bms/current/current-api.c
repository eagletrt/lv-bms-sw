/*!
 * \file            current-api.c
 * \date            2026-04-28
 * \authors         Mirko Lana [mirko.lana@eagletrt.it]
 *
 * \brief           Current module APIs.
 */

#include "current.h"
#include "current-api.h"

#include "types.h"
#include "eagletrt.h"
#include "voltage-api.h"

#ifdef CONFIG_CURRENT_MODULE_ENABLE

EAGLETRT_STATIC struct CurrentHandler current_handler;

enum CurrentReturnCode current_api_init(void) {
    current_handler = (struct CurrentHandler){ 0 };

    return CURRENT_RC_OK;
}

enum CurrentReturnCode current_api_set_output_current(ampere current) {
    current_handler.output_current = current;

    return CURRENT_RC_OK;
}

enum CurrentReturnCode current_api_set_charger_current(ampere current) {
    current_handler.charger_current = current;

    return CURRENT_RC_OK;
}

ampere current_api_get_output_current(void) {
    return current_handler.output_current;
}

ampere current_api_get_charger_current(void) {
    return current_handler.charger_current;
}

kilowatt current_api_get_power() {
    return voltage_api_get_sum() * current_handler.output_current;
}

#endif /*! CONFIG_CURRENT_MODULE_ENABLE */
