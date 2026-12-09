# Post-build script to emit tagged firmware artifacts (.elf, .bin, .hex, .map) and size report.

file(READ "${TAG_FILE}" FW_GIT_TAG)
string(STRIP "${FW_GIT_TAG}" FW_GIT_TAG)

set(ARTIFACT_BASE "${OUT_DIR}/${BASE_NAME}_${FW_GIT_TAG}")
set(TAGGED_ELF "${ARTIFACT_BASE}.elf")
set(TAGGED_BIN "${ARTIFACT_BASE}.bin")
set(TAGGED_HEX "${ARTIFACT_BASE}.hex")
set(TAGGED_MAP "${ARTIFACT_BASE}.map")

file(COPY_FILE "${ELF_FILE}" "${TAGGED_ELF}" ONLY_IF_DIFFERENT RESULT RC)
if(NOT RC EQUAL 0)
    message(FATAL_ERROR "Failed to copy ELF to ${TAGGED_ELF}: ${RC}")
endif()

if(EXISTS "${MAP_FILE}")
    file(COPY_FILE "${MAP_FILE}" "${TAGGED_MAP}" ONLY_IF_DIFFERENT)
endif()

execute_process(
    COMMAND "${OBJCOPY}" -O binary "${TAGGED_ELF}" "${TAGGED_BIN}"
    RESULT_VARIABLE RC
)
if(NOT RC EQUAL 0)
    message(FATAL_ERROR "objcopy -O binary failed")
endif()

execute_process(
    COMMAND "${OBJCOPY}" -O ihex "${TAGGED_ELF}" "${TAGGED_HEX}"
    RESULT_VARIABLE RC
)
if(NOT RC EQUAL 0)
    message(FATAL_ERROR "objcopy -O ihex failed")
endif()

execute_process(
    COMMAND "${SIZE_TOOL}" --format=berkeley "${TAGGED_ELF}"
)
