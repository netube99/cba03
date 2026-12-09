# Embedded C Coding Style (BARR-C:2018)

This project adopts **BARR-C:2018** as its sole C17 coding standard, enforced via a lightweight 3-layer gate (`cmake/warnings.cmake`, `.clang-format`, `.clang-tidy`) and unified in `tools/check.py`.

## 1. Quick Reference (BARR-C:2018 Core Rules)

### Modules & Headers
- Every `.h` file must use `#ifndef <MODULE>_<FILE>_H` / `#define <MODULE>_<FILE>_H` / `#endif /* <MODULE>_<FILE>_H */` include guards.
- `#include` order is preserved (`SortIncludes: Never`); hardware-isolated layers (`targets/`, `middleware/`, `core/`, `drivers/`) must never include vendor SDK or concrete `bsp/mcu/` / `bsp/boards/` / `bsp/rtos/` headers (and Zone A layers `core/`, `drivers/`, portable `middleware/` must never include RTOS headers).
- Public headers must include `extern "C"` guards for C++ compatibility.

### Data Types & Bitwise Operations
- Use standard fixed-width types (`uint8_t`, `int16_t`, `uint32_t`, `bool`, `size_t`) instead of raw `int`/`long` for hardware or protocol data.
- Always use unsigned literals with `u` suffix (e.g., `0u`, `1u << 5u`) for bitmasks, shifts, and unsigned comparisons.
- Avoid `float`/`double` promotions (`-Wdouble-promotion`) and exact float equality (`-Wfloat-equal`).

### Naming Conventions
| Entity | Convention | Example |
| :--- | :--- | :--- |
| Functions & local variables | `lower_case` | `drv_led_set`, `cycle_count` |
| Global / file-scope variables | `g_` + `lower_case` | `g_fw_info`, `g_write_fn` |
| `typedef` types | `lower_case` + `_t` | `keel_err_t`, `drv_led_t` |
| `struct` / `enum` tags | `lower_case` | `struct ringbuf` |
| Macros & `enum` constants | `UPPER_CASE` | `KEEL_OK`, `APP_TAG` |
| Semantic prefixes (review) | `b_` (bool), `p_` (pointer) when helpful | `b_ready`, `p_buf` |

### Control Flow, Formatting & Keywords
- **Allman braces**, 4-space indentation, no tabs, LF endings, 100-column limit.
- Always use `{}` around `if`, `else`, `for`, `while`, `do` bodies; no single-line statements or multiple statements per line.
- Initialize every local variable at declaration (`cppcoreguidelines-init-variables`).
- Declare module-internal functions and variables `static`; mark immutable descriptors and read-only pointer parameters `const`.
- Prefer `core/types.h` portability macros over raw compiler attributes: `CORE_NODISCARD`, `CORE_IGNORE_RESULT(expr)`, `CORE_NORETURN`, `CORE_SECTION(sec)`, `CORE_USED`, `CORE_WEAK`, `CORE_ALIGNED(n)`, `UNUSED(x)`, `ARRAY_SIZE(arr)`.

## 2. Embedded Reliability Rules (Review & Design)

1. **Bounded Hardware Polling**: Every register/flag wait loop must include a bounded timeout (e.g., `osal_get_tick_ms()` / `osal_port_tick_ms()` or bounded counter) and return `KEEL_ERR_TIMEOUT` on expiry.
2. **No Post-Init Dynamic Memory or Recursion**: Never call `malloc`/`free` or write recursive functions in firmware runtime paths.
3. **Mandatory Error Handling**: Functions returning `keel_err_t` marked with `CORE_NODISCARD` must have their return value checked by callers (or explicitly discarded via `CORE_IGNORE_RESULT(expr)` on best-effort paths).

## 3. Running Checks Locally

```bash
# 1. Auto-format self-written C/H files (targets, middleware, core, drivers, bsp, tests)
python3 tools/check.py format

# 2. Fast (<100 ms) layered DAG boundary check
python3 tools/check.py arch

# 3. Read-only format + layered DAG boundary + parallel clang-tidy gate
python3 tools/check.py all

# 4. Full CI gate (superset of all: checks, -Werror builds for all presets, host runs, ctest)
python3 tools/check.py ci

# 5. Inspect top-N per-function stack usage from GCC .su files
python3 tools/check.py stack

# Optional: install forwarding git pre-commit hook (runs format --staged + arch)
python3 tools/check.py install-hooks
```

## 4. Deviation Policy

Global suppression of warnings or checks is **forbidden**. Localized deviations are permitted only for unavoidable low-level code (e.g., fixed ISR vector names, register bit-banding, linker section attributes) and **must** include a brief reason comment:

```c
// clang-format off
/* Reason: fixed hardware register layout table */
...
// clang-format on

/* Reason: ... */
// NOLINT(bugprone-...)
```
