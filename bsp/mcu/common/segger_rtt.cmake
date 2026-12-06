if(NOT TARGET keel_segger_rtt)
    set(SEGGER_RTT_SRC_DIR "${CMAKE_SOURCE_DIR}/third_party/segger_rtt")

    if(NOT EXISTS "${SEGGER_RTT_SRC_DIR}/RTT/SEGGER_RTT.c")
        message(FATAL_ERROR
            "SEGGER RTT not found at ${SEGGER_RTT_SRC_DIR}. "
            "Run: git submodule update --init third_party/segger_rtt"
        )
    endif()

    add_library(segger_rtt STATIC
        ${SEGGER_RTT_SRC_DIR}/RTT/SEGGER_RTT.c
    )

    target_include_directories(segger_rtt
        SYSTEM PUBLIC
            ${SEGGER_RTT_SRC_DIR}/RTT
        PUBLIC
            ${CMAKE_CURRENT_LIST_DIR}
    )

    # Expose ONLY board cfg/rtt/ for optional segger_rtt_board_cfg.h (never leak BOARD_DIR)
    if(DEFINED BOARD_DIR AND EXISTS "${BOARD_DIR}/cfg/rtt")
        target_include_directories(segger_rtt PUBLIC ${BOARD_DIR}/cfg/rtt)
    endif()

    target_compile_options(segger_rtt PRIVATE -w)
    target_link_libraries(segger_rtt PRIVATE keel_arch_flags)

    add_library(keel_segger_rtt OBJECT
        ${CMAKE_CURRENT_LIST_DIR}/segger_rtt_sink.c
    )

    target_include_directories(keel_segger_rtt
        PUBLIC
            ${CMAKE_CURRENT_LIST_DIR}
    )

    target_link_libraries(keel_segger_rtt
        PUBLIC
            segger_rtt
            keel_core
        PRIVATE
            keel_arch_flags
            project_warnings
    )
endif()
