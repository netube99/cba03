# Standardizes embedded output artifacts (.elf, .bin, .hex, .map, size report).

function(keel_configure_firmware_artifacts TARGET_NAME)
    cmake_parse_arguments(ARG "" "IMAGE_NAME" "" ${ARGN})
    if(NOT ARG_IMAGE_NAME OR ARG_IMAGE_NAME STREQUAL "app")
        set(BASE_NAME "${BOARD}_rev${BOARD_REV}")
    else()
        set(BASE_NAME "${BOARD}_rev${BOARD_REV}_${ARG_IMAGE_NAME}")
    endif()

    set_target_properties(${TARGET_NAME} PROPERTIES
        OUTPUT_NAME "${BASE_NAME}"
        SUFFIX ".elf"
    )

    if(NOT DEFINED FW_META_GEN_DIR OR "${FW_META_GEN_DIR}" STREQUAL "")
        set(FW_META_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif()

    set(ELF_PATH "${CMAKE_CURRENT_BINARY_DIR}/${BASE_NAME}.elf")
    set(MAP_PATH "${CMAKE_CURRENT_BINARY_DIR}/${BASE_NAME}.map")

    target_link_options(${TARGET_NAME} PRIVATE
        "-Wl,-Map=${MAP_PATH}"
    )

    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}"
                "-DTAG_FILE=${FW_META_GEN_DIR}/fw_meta_tag.txt"
                "-DOUT_DIR=${CMAKE_CURRENT_BINARY_DIR}"
                "-DBASE_NAME=${BASE_NAME}"
                "-DELF_FILE=${ELF_PATH}"
                "-DMAP_FILE=${MAP_PATH}"
                "-DOBJCOPY=${CMAKE_OBJCOPY}"
                "-DSIZE_TOOL=${CMAKE_SIZE}"
                -P "${CMAKE_SOURCE_DIR}/cmake/gen_artifacts.cmake"
        COMMENT "Generating tagged .elf/.bin/.hex/.map and memory footprint report"
    )
endfunction()
