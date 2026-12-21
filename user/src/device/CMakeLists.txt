file(GLOB device_srcs
    "${CMAKE_CURRENT_LIST_DIR}/audio/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/bt/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/bt/codec/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/input/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/periph/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/storage/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/uart/*.c"
    "${CMAKE_CURRENT_LIST_DIR}/usb/*.c"
)

set(DEVICE_DEFS
    HAVE_AAC_FDK=1
    HAVE_AACELD=1
    HAVE_LDAC=1
)

if(CONFIG_USBPODS_ENABLE_LHDC)
    list(APPEND DEVICE_DEFS HAVE_LHDC=1)
    list(REMOVE_ITEM device_srcs
        "${CMAKE_CURRENT_LIST_DIR}/bt/codec/codec_lhdc_stub.c")
else()
    list(REMOVE_ITEM device_srcs
        "${CMAKE_CURRENT_LIST_DIR}/bt/codec/codec_lhdc.c")
    list(APPEND device_srcs
        "${CMAKE_CURRENT_LIST_DIR}/bt/codec/codec_lhdc_stub.c")
endif()

idf_component_register(
    SRCS ${device_srcs}
    INCLUDE_DIRS
        "${CMAKE_CURRENT_LIST_DIR}/.."
    REQUIRES
        bsp
        service
        btstack
        btstack_config
        bt
        fdk-aac
        dr_libs
        ldac
        lhdc
        espressif__tinyusb
        espressif__esp_asrc
        esp_driver_gpio
        esp_driver_i2c
        esp_driver_i2s
        esp_driver_pcnt
        esp_driver_sdmmc
        esp_driver_uart
        fatfs
        sdmmc
        vfs
        nvs_flash
        esp_timer
        spi_flash
    WHOLE_ARCHIVE
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE ${DEVICE_DEFS})

idf_component_get_property(tusb_lib espressif__tinyusb COMPONENT_LIB)
target_include_directories(${tusb_lib} PUBLIC "${CMAKE_CURRENT_LIST_DIR}/usb")
