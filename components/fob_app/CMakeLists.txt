idf_component_register(
    SRCS "src/fob_app.c"
         "src/board_port.c"
         "src/board_led.c"
         "src/ble_fob.c"
         "src/app_console.c"
    INCLUDE_DIRS "include"
    REQUIRES fob_core bt console esp_timer freertos
)
