if(NOT TARGET keel_newlib_noheap)
    option(KEEL_NOHEAP_LINK_REJECT
        "Reject direct malloc/calloc/realloc/free calls at link time on GNU/Clang toolchains"
        ON
    )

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

    # Reject direct dynamic heap calls at link time (never wrap _malloc_r so stack snprintf stays link-safe).
    if(KEEL_NOHEAP_LINK_REJECT AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_definitions(keel_newlib_noheap PRIVATE KEEL_NOHEAP_LINK_REJECT=1)
        target_link_options(keel_newlib_noheap INTERFACE
            -Wl,--wrap=malloc
            -Wl,--wrap=calloc
            -Wl,--wrap=realloc
            -Wl,--wrap=free
        )
    endif()
endif()
