# For more information about component CMakeLists.txt files.

idf_component_register(
    SRCS "main.c"
         "src/ir_receiver.c"
         "src/ir_transmitter.c"
         "src/keypad.c"
         "src/nvs_storage.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_timer esp_driver_ledc esp_driver_i2c nvs_flash log
)