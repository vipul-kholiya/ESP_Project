idf_component_register(SRCS "console_commands.c" "my_wifi_station.c" "wifi_connect.c" "thingsboard.c" "lamp.c" "edge_rule.c"
                    PRIV_REQUIRES esp_wifi nvs_flash console mqtt esp_timer mbedtls esp_driver_tsens cjson led_strip
                    INCLUDE_DIRS ".")
