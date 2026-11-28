/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef ZAURUS_INCLUDE_ZAURUS_APPS_CLOCK_APP_CLOCK_VIEW_H_
#define ZAURUS_INCLUDE_ZAURUS_APPS_CLOCK_APP_CLOCK_VIEW_H_

#include <zephyr/shell/shell.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Show the clock until q, Cancel or the screen key
 *
 * What the "clock" command does once it has set the time: it takes over
 * the LCD on the shell thread, then switches the terminal back to its
 * normal screen.
 *
 * @param sh Shell whose input is read for q
 *
 * @retval 0 The clock was shown and the terminal is back
 * @retval -errno LVGL failed to start; the display was not touched
 */
int app_clock_show(const struct shell *sh);

#ifdef __cplusplus
}
#endif

#endif /* ZAURUS_INCLUDE_ZAURUS_APPS_CLOCK_APP_CLOCK_VIEW_H_ */
