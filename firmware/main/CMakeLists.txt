# The whole firmware is one component: the composition root (main.cpp and the wiring under main/) and everything under src/.
# CONFIGURE_DEPENDS: a file added or removed under src/ is picked up by the next build, without a reconfigure. IDF
# also reads this file in CMake script mode (to collect the requirements), where file(GLOB) does not take it.
if(NOT CMAKE_SCRIPT_MODE_FILE)
  set(glob_opts CONFIGURE_DEPENDS)
endif()
file(GLOB_RECURSE srcs ${glob_opts} "${CMAKE_CURRENT_LIST_DIR}/../src/*.c" "${CMAKE_CURRENT_LIST_DIR}/../src/*.cpp")
file(GLOB root_srcs ${glob_opts} "${CMAKE_CURRENT_LIST_DIR}/board/*.cpp" "${CMAKE_CURRENT_LIST_DIR}/pages/*.cpp")

idf_component_register(
  SRCS "main.cpp" "device_api.cpp" "scene_host.cpp" "model_host.cpp" ${root_srcs} ${srcs}
  INCLUDE_DIRS "."
  PRIV_REQUIRES
    app_update esp_adc esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_ledc esp_driver_spi
    esp_driver_usb_serial_jtag esp_event esp_http_client esp_http_server esp_lcd esp_netif esp_partition esp_timer
    esp_wifi lwip mbedtls nvs_flash)

idf_build_get_property(project_ver PROJECT_VER)
target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_TOUCH349 "FW_VERSION=\"${project_ver}\"")
# App tables leave the optional callbacks out on purpose.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
# LVGL calls its allocator (lv_malloc_core and friends, CONFIG_LV_USE_CUSTOM_MALLOC) from src/ui/runtime/lv_mem_psram.c,
# which lives in this component: the LVGL library links against it, so the linker scans this library again after LVGL.
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_link_libraries(${lvgl_lib} INTERFACE ${COMPONENT_LIB})
