# The whole firmware is one component: main.cpp and everything under src/.
file(GLOB_RECURSE srcs "${CMAKE_CURRENT_LIST_DIR}/../src/*.c" "${CMAKE_CURRENT_LIST_DIR}/../src/*.cpp")

idf_component_register(
  SRCS "main.cpp" ${srcs}
  INCLUDE_DIRS "."
  PRIV_REQUIRES
    app_update driver esp_adc esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_ledc esp_driver_spi
    esp_driver_usb_serial_jtag esp_event esp_http_client esp_http_server esp_lcd esp_netif esp_partition esp_ringbuf esp_timer
    esp_wifi lwip mbedtls nvs_flash spi_flash vfs ricmoo_qrcode u8g2)

idf_build_get_property(project_ver PROJECT_VER)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_TOUCH349 "FW_VERSION=\"${project_ver}\"")
# The code was written against the Arduino build's warning set. App tables leave the optional callbacks out on purpose;
# the possible snprintf truncations stay visible as warnings.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers -Wno-error=format-truncation)
# v6 renamed esp_lcd_panel_dev_config_t::color_space to rgb_ele_order; the vendored axs15231b (kept unmodified for now)
# still uses the old name.
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/../src/boards/touch349/ExternLib/axs15231b/esp_lcd_axs15231b.c"
  PROPERTIES COMPILE_DEFINITIONS "color_space=rgb_ele_order")
