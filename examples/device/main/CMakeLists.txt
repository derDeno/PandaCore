get_filename_component(core_dir "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
get_filename_component(core_component "${core_dir}" NAME)
idf_component_register(SRCS "main.cpp" "github_updates.cpp" INCLUDE_DIRS "."
    REQUIRES ${core_component} nvs_flash esp_wifi esp_netif esp_event esp_http_server lwip
             esp_hw_support bootloader_support app_update esp_app_format esp_partition mbedtls esp_http_client)
