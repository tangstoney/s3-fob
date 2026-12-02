idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES fob_app nvs_flash freertos
)
