/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZAURUS_INCLUDE_ZAURUS_SERVICES_POWER_SVC_POWER_COMMON_H_
#define ZAURUS_INCLUDE_ZAURUS_SERVICES_POWER_SVC_POWER_COMMON_H_

#include <zephyr/toolchain.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Power the machine off
 *
 * Turns the USB supply off, flushes the log and powers off; the power key
 * starts the machine again.
 */
FUNC_NORETURN void svc_power_off(void);

/**
 * @brief Reboot the machine through the boot loader
 */
FUNC_NORETURN void svc_power_reboot(void);

/**
 * @brief Sleep until the power key is pressed
 *
 * Only with CONFIG_SVC_POWER_SLEEP. Blocks the caller while asleep; call it
 * from a thread that is not needed meanwhile, not from an input callback.
 */
void svc_power_sleep(void);

#ifdef __cplusplus
}
#endif

#endif /* ZAURUS_INCLUDE_ZAURUS_SERVICES_POWER_SVC_POWER_COMMON_H_ */
