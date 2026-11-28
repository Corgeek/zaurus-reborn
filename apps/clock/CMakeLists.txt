# Copyright (c) 2026 Takayuki Goto <tkg.develop@gmail.com>
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_LVGL AND CONFIG_DRV_SHELL)
    target_sources(app PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/app_clock_view.c
        ${CMAKE_CURRENT_LIST_DIR}/app_clock_logo.c
    )

    # Revision of this application, shown next to Zephyr's
    include(git)
    git_describe(${APPLICATION_SOURCE_DIR} APP_CLOCK_REVISION)
    if(NOT APP_CLOCK_REVISION)
        set(APP_CLOCK_REVISION "unknown")
    endif()
    target_compile_definitions(app PRIVATE APP_CLOCK_REVISION="${APP_CLOCK_REVISION}")
endif()
