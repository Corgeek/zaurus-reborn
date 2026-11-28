/*
 * Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Screen key: terminal, beacon, clock, terminal again
 *
 * Each press of the zaurus,screen-key chosen input device (a big USB Enter
 * key, at the booth) moves on to the next screen. At the terminal it types
 * "beacon" into the shell and runs it; in the beacon view it switches to the
 * clock; in the clock it goes back to the terminal. Without that chosen node
 * nothing presses the key, and the views work as plain shell commands.
 */

#ifndef ZAURUS_INCLUDE_ZAURUS_APPS_CYCLE_APP_CYCLE_H_
#define ZAURUS_INCLUDE_ZAURUS_APPS_CYCLE_APP_CYCLE_H_

#include <stdbool.h>

#include <zephyr/shell/shell.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The screens, in the order the screen key goes through them */
enum app_cycle_view {
    APP_CYCLE_TERMINAL,
    APP_CYCLE_BEACON,
    APP_CYCLE_CLOCK,
};

/**
 * @brief Tell which screen is up
 *
 * A view calls it with its own screen when it comes up, and with
 * APP_CYCLE_TERMINAL when it hands the display back to the terminal.
 *
 * @param view Screen now up
 */
void app_cycle_show(enum app_cycle_view view);

/**
 * @brief Take a press of the screen key
 *
 * For a view to poll while it is up.
 *
 * @retval true The screen key was pressed: move on
 * @retval false It was not
 */
bool app_cycle_pressed(void);

/**
 * @brief Show the screen after the given view's
 *
 * Called on the shell thread by a view that the screen key moves on from,
 * with the terminal still on its alternate screen. The next view takes the
 * display, and gives it back to the terminal when it ends.
 *
 * @param sh Shell running the view
 * @param view View being left
 *
 * @retval 0 The next view ran and left the terminal's normal screen up
 * @retval -ENOENT The next screen is the terminal: leave as usual
 * @retval -errno The next view could not start: leave as usual
 */
int app_cycle_onward(const struct shell *sh, enum app_cycle_view view);

#ifdef __cplusplus
}
#endif

#endif /* ZAURUS_INCLUDE_ZAURUS_APPS_CYCLE_APP_CYCLE_H_ */
