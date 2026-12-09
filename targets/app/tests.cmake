# Host contract tests specific to targets/app

add_executable(keel_app_contract_tests
    ${CMAKE_SOURCE_DIR}/tests/test_app_contract.c
    ${KEEL_TARGET_DIR}/app_common.c
)

target_link_libraries(keel_app_contract_tests
    PRIVATE
        project_warnings
        keel_arch_flags
        keel_mcu
        ${BOARD_RTOS_LIBS}
        keel_core
)

add_test(NAME app_contract_tests COMMAND keel_app_contract_tests)
