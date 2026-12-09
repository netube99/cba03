# Primary application target for CBA03 FOC firmware (standalone at Flash base)

set(KEEL_TARGET_VERSION "0.1.0")
set(KEEL_TARGET_FW_ID 2)
set(KEEL_TARGET_DEFAULT_SLOT "standalone")
set(KEEL_TARGET_DEFAULT_OSAL "baremetal")
set(KEEL_TARGET_ALLOWED_OSAL "baremetal")
set(KEEL_TARGET_DEFAULT_DIAG "uart")
set(KEEL_TARGET_USE_DRIVERS ON)
set(KEEL_TARGET_USE_MIDDLEWARE ON)
set(KEEL_TARGET_MIN_STACK_SIZE 0x00002000)
set(KEEL_BOARD_MODULES diag stage_default can motor)

set(KEEL_TARGET_SRCS
    "${KEEL_TARGET_DIR}/app_common.c"
)
set(KEEL_TARGET_SRCS_BAREMETAL
    "${KEEL_TARGET_DIR}/app.c"
)
