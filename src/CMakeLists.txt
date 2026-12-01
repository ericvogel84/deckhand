# Settings file baked into the firmware until M3 (web settings page + NVS).
# Default: the committed example (made-up values). The owner builds the real one with:
#   DECKHAND_CONF=~/.config/deckhand/deckhand.conf pio run -e esp32s3 -t upload
# It becomes a generated C file in the local build dir (outside the repo) that defines
#   const char deckhand_conf_text[];   (NUL-terminated)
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
set(DECKHAND_CONF_C "${CMAKE_CURRENT_BINARY_DIR}/deckhand_conf_data.c")
file(WRITE "${DECKHAND_CONF_C}.tmp"
     "/* Generated from the deckhand settings file. Do not edit or commit. */\n"
     "const char deckhand_conf_text[] =\n\"${DECKHAND_CONF_TEXT}\";\n")
# Only touch the real file when the content changed (avoids needless rebuilds).
configure_file("${DECKHAND_CONF_C}.tmp" "${DECKHAND_CONF_C}" COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DECKHAND_CONF_SRC}")

idf_component_register(SRCS "main.c"
                            "board_otg.c"
                            "deck_usb.c"
                            "${DECKHAND_CONF_C}"
                       INCLUDE_DIRS ""
                       PRIV_REQUIRES deck_core usb esp_driver_gpio)
