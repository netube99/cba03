if(NOT TARGET keel_newlib_noheap)
    add_library(keel_newlib_noheap OBJECT
        ${CMAKE_CURRENT_LIST_DIR}/newlib_noheap_syscalls.c
    )

    target_link_libraries(keel_newlib_noheap
        PUBLIC
            keel_core
        PRIVATE
            keel_arch_flags
            project_warnings
    )
endif()
