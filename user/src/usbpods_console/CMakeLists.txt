idf_component_register(
    SRCS
        "console.c"
        "console_util.c"
        "console_cmd_core.c"
        "console_cmd_media.c"
        "console_cmd_periph.c"
        "console_cmd_slots.c"
        "console_cmd_tail.c"
    INCLUDE_DIRS
        "${CMAKE_CURRENT_LIST_DIR}/.."
    REQUIRES
        device
        service
        btstack
)

set(CONSOLE_DEFS
    HAVE_AAC_FDK=1
    HAVE_AACELD=1
    HAVE_LDAC=1
)
if(CONFIG_USBPODS_ENABLE_LHDC)
    list(APPEND CONSOLE_DEFS HAVE_LHDC=1)
endif()

target_compile_definitions(${COMPONENT_LIB} PRIVATE ${CONSOLE_DEFS})
