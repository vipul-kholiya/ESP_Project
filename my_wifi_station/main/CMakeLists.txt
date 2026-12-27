idf_component_register(SRCS "console_commands.c" "my_wifi_station.c" "wifi_connect.c"
                    PRIV_REQUIRES esp_wifi nvs_flash console
                    INCLUDE_DIRS ".")
