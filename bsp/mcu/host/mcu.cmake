if(NOT TARGET keel_arch_flags)
    add_library(keel_arch_flags INTERFACE)
    target_link_libraries(keel_arch_flags INTERFACE keel_repro_flags)
endif()

add_library(keel_mcu OBJECT
    ${CMAKE_CURRENT_LIST_DIR}/time.c
    ${CMAKE_CURRENT_LIST_DIR}/osal_port.c
    ${CMAKE_CURRENT_LIST_DIR}/sim_retention.c
)

target_include_directories(keel_mcu
    PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}
)

target_compile_definitions(keel_mcu
    PRIVATE
        _POSIX_C_SOURCE=200809L
)

target_link_libraries(keel_mcu
    PUBLIC
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
