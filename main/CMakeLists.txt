# See the build system documentation in IDF programming guide
# for more information about component CMakeLists.txt files.

idf_component_register(
    SRCS main.c calibracion.c sensores.c pantalla.c red.c servidor_web.c telemetria.c
         # list the source files of this component
    INCLUDE_DIRS .
         # optional, add here public include directories
    PRIV_INCLUDE_DIRS   
         # optional, add here private include directories
    REQUIRES nvs_flash esp_adc driver esp_wifi esp_netif esp_event esp_http_server mqtt json
         # optional, list the public requirements (component names)
    PRIV_REQUIRES      
         # optional, list the private requirements
)
