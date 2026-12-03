# Settings file baked into the firmware until M3 (web settings page + NVS).
# Default: the committed example (made-up values). The owner builds the real one with:
#   bash tools/flash.sh     (sets DECKHAND_CONF, uses a separate build folder)
# It becomes a generated C file in the local build dir (outside the repo) that defines
#   const char deckhand_conf_text[];   (NUL-terminated)
set(DECKHAND_CONF_C "${CMAKE_CURRENT_BINARY_DIR}/deckhand_conf_data.c")
# ESP-IDF first evaluates this file in script mode (early expansion), where the binary dir is the
# current directory (= the repo). Only generate during the real configure, never into the repo.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    if(DEFINED ENV{DECKHAND_CONF} AND NOT "$ENV{DECKHAND_CONF}" STREQUAL "")
        set(DECKHAND_CONF_SRC "$ENV{DECKHAND_CONF}")
    else()
        set(DECKHAND_CONF_SRC "${CMAKE_CURRENT_LIST_DIR}/../deckhand.conf.example")
    endif()
    file(READ "${DECKHAND_CONF_SRC}" DECKHAND_CONF_TEXT)
    string(REPLACE "\\" "\\\\" DECKHAND_CONF_TEXT "${DECKHAND_CONF_TEXT}")
    string(REPLACE "\"" "\\\"" DECKHAND_CONF_TEXT "${DECKHAND_CONF_TEXT}")
    string(REPLACE "\r" "" DECKHAND_CONF_TEXT "${DECKHAND_CONF_TEXT}")
    string(REPLACE "\n" "\\n\"\n\"" DECKHAND_CONF_TEXT "${DECKHAND_CONF_TEXT}")
    file(WRITE "${DECKHAND_CONF_C}.tmp"
         "/* Generated from the deckhand settings file. Do not edit or commit. */\n"
         "const char deckhand_conf_text[] =\n\"${DECKHAND_CONF_TEXT}\";\n")
    # Only touch the real file when the content changed (avoids needless rebuilds).
    configure_file("${DECKHAND_CONF_C}.tmp" "${DECKHAND_CONF_C}" COPYONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DECKHAND_CONF_SRC}")
endif()

# The settings page and its script are embedded with EMBED_TXTFILES below.
# ESP-IDF turns them into assembly with a build rule, but PlatformIO compiles this
# component with SCons and never runs CMake's build rules, so the same files are
# generated here, during configure, into the paths CMake expects. Editing web/
# needs a reconfigure (touch this file) to refresh them.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(idf_build_dir BUILD_DIR)
    foreach(page settings.html settings.js setup.html)
        set(page_path "${CMAKE_CURRENT_LIST_DIR}/../web/${page}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}"
                    -D "DATA_FILE=${page_path}"
                    -D "SOURCE_FILE=${idf_build_dir}/${page}.S"
                    -D "FILE_TYPE=TEXT"
                    -P "${IDF_PATH}/tools/cmake/scripts/data_file_embed_asm.cmake"
            RESULT_VARIABLE embed_result)
        if(NOT embed_result EQUAL 0)
            message(FATAL_ERROR "could not embed web/${page}")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${page_path}")
    endforeach()
endif()

idf_component_register(SRCS "main.c"
                            "board_otg.c"
                            "deck_usb.c"
                            "net_wifi.c"
                            "ha_client.c"
                            "ha_link.c"
                            "settings_store.c"
                            "web_server.c"
                            "${DECKHAND_CONF_C}"
                       INCLUDE_DIRS ""
                       PRIV_REQUIRES deck_core usb esp_driver_gpio esp_wifi esp_netif
                                     esp_event nvs_flash esp_http_client mbedtls esp_timer
                                     esp_websocket_client esp_http_server mdns
                       EMBED_TXTFILES "../web/settings.html" "../web/settings.js"
                                      "../web/setup.html")
