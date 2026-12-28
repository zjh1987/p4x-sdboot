cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# The boot manager is deliberately small: only main and the components it uses
# are built.  The optional Wi-Fi/audio/USB stacks of V-Cube are not linked.
idf_build_set_property(MINIMAL_BUILD ON)

project(p4x_sdboot VERSION 1.0.0)
