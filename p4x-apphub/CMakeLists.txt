cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Only main and the components it pulls in are built (display, LVGL, Lua,
# Ethernet, HTTP server, SD/FAT).  This keeps the image small enough for the
# 10.4 MB active slot of the P4X SD Boot Manager.
idf_build_set_property(MINIMAL_BUILD ON)

project(p4x_apphub VERSION 1.0.0)
