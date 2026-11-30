idf_component_register(SRCS "main.c"
                            "board_otg.c"
                            "deck_usb.c"
                       INCLUDE_DIRS ""
                       PRIV_REQUIRES deck_core usb esp_driver_gpio)
