cmake_minimum_required(VERSION 3.16.0)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# PlatformIO passes src/ via EXTRA_COMPONENT_DIRS; add deck_core as an
# ESP-IDF component alongside it.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/lib/deck_core"
    ${EXTRA_COMPONENT_DIRS})

project(deckhand)
