# The whole firmware is one component: main.cpp and everything under src/.
# CONFIGURE_DEPENDS: a file added or removed under src/ is picked up by the next build, without a reconfigure. IDF
# also reads this file in CMake script mode (to collect the requirements), where file(GLOB) does not take it.
if(NOT CMAKE_SCRIPT_MODE_FILE)
  set(glob_opts CONFIGURE_DEPENDS)
endif()
file(GLOB_RECURSE srcs ${glob_opts} "${CMAKE_CURRENT_LIST_DIR}/../src/*.c" "${CMAKE_CURRENT_LIST_DIR}/../src/*.cpp")

idf_component_register(
  SRCS "main.cpp" ${srcs}
  INCLUDE_DIRS "."
  PRIV_REQUIRES
    app_update esp_adc esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_ledc esp_driver_spi
    esp_driver_usb_serial_jtag esp_event esp_http_client esp_http_server esp_lcd esp_netif esp_partition esp_timer
    esp_wifi lwip mbedtls nvs_flash ricmoo_qrcode u8g2)

idf_build_get_property(project_ver PROJECT_VER)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_TOUCH349 "FW_VERSION=\"${project_ver}\"")
# App tables leave the optional callbacks out on purpose.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
# v6 renamed esp_lcd_panel_dev_config_t::color_space to rgb_ele_order; the vendored axs15231b (kept unmodified for now)
# still uses the old name.
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/../src/boards/touch349/ExternLib/axs15231b/esp_lcd_axs15231b.c"
  PROPERTIES COMPILE_DEFINITIONS "color_space=rgb_ele_order")
