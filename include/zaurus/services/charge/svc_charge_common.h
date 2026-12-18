/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZAURUS_INCLUDE_ZAURUS_SERVICES_CHARGE_SVC_CHARGE_COMMON_H_
#define ZAURUS_INCLUDE_ZAURUS_SERVICES_CHARGE_SVC_CHARGE_COMMON_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** State of the charger */
enum svc_charge_mode {
    /** No AC adapter, or charging not started */
    SVC_CHARGE_OFF,
    /** Charging */
    SVC_CHARGE_ON,
    /** The battery is full; charging stopped until the adapter is plugged in again */
    SVC_CHARGE_DONE,
    /** A check failed; charging stopped until the adapter is plugged in again */
    SVC_CHARGE_ERROR,
};

/** Battery level, as Linux's APM status */
enum svc_charge_level {
    SVC_CHARGE_LEVEL_HIGH,
    SVC_CHARGE_LEVEL_LOW,
    /** On battery, the machine powers off at this level */
    SVC_CHARGE_LEVEL_CRITICAL,
};

/** Battery and charger state; voltages and temperature are raw MAX1111 codes */
struct svc_charge_status {
    enum svc_charge_mode mode;
    enum svc_charge_level level;
    bool ac_online;
    uint8_t percent;
    int16_t voltage;
    /** Last thermistor code; higher is hotter */
    int16_t temperature;
    int16_t ac_voltage;
    /** Seconds since the adapter was plugged in, while charging */
    uint32_t charging_s;
};

/**
 * @brief Get the battery and charger state
 */
void svc_charge_get_status(struct svc_charge_status *status);

/**
 * @brief Tell whether the charger is on
 */
bool svc_charge_is_charging(void);

/**
 * @brief Check the adapter and the battery now, and wait for the result
 *
 * For the power service, when the machine wakes up to look after charging.
 */
void svc_charge_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* ZAURUS_INCLUDE_ZAURUS_SERVICES_CHARGE_SVC_CHARGE_COMMON_H_ */
