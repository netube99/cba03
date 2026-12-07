include(CheckLanguage)

add_executable(keel_unit_tests
    test_unit.c
)

target_link_libraries(keel_unit_tests
    PRIVATE
        project_warnings
        keel_arch_flags
        keel_mcu
        ${BOARD_RTOS_LIBS}
        keel_middleware
        keel_drivers
        keel_core
)

# Boot-contract test links only app_common.c so adding board-domain bsp_*.h APIs
# to app/ never forces a third set of stubs here.
add_executable(keel_app_contract_tests
    test_app_contract.c
    ${CMAKE_SOURCE_DIR}/app/app_common.c
)

target_link_libraries(keel_app_contract_tests
    PRIVATE
        project_warnings
        keel_arch_flags
        keel_mcu
        ${BOARD_RTOS_LIBS}
        keel_core
)

add_executable(keel_foc_tests
    test_foc.c
)

target_link_libraries(keel_foc_tests
    PRIVATE
        project_warnings
        keel_arch_flags
        keel_mcu
        ${BOARD_RTOS_LIBS}
        keel_middleware
        keel_drivers
        keel_core
        m
)

add_test(NAME unit_tests COMMAND keel_unit_tests)
add_test(NAME foc_tests COMMAND keel_foc_tests)
add_test(NAME app_contract_tests COMMAND keel_app_contract_tests)
add_test(NAME host_sim_valid_cycles
    COMMAND $<TARGET_FILE:firmware> --cycles=1
)
add_test(NAME host_sim_invalid_cycles
    COMMAND $<TARGET_FILE:firmware> --cycles=abc
)
set_tests_properties(host_sim_invalid_cycles PROPERTIES WILL_FAIL TRUE)
add_test(NAME host_sim_negative_cycles
    COMMAND $<TARGET_FILE:firmware> --cycles=-1
)
set_tests_properties(host_sim_negative_cycles PROPERTIES WILL_FAIL TRUE)

check_language(CXX)
if(CMAKE_CXX_COMPILER)
    enable_language(CXX)
    add_executable(keel_cpp_compat_test
        test_cpp_compat.cpp
    )
    set_target_properties(keel_cpp_compat_test PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    target_link_libraries(keel_cpp_compat_test
        PRIVATE
            project_warnings
            keel_arch_flags
            keel_mcu
            ${BOARD_RTOS_LIBS}
            keel_middleware
            keel_drivers
            keel_core
    )
    add_test(NAME cpp17_header_compat COMMAND keel_cpp_compat_test)
endif()
