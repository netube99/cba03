#include "bsp/bsp.h"
#include "core/types.h"

#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>

/* Reason: fixed newlib-nano no-heap syscall ABI stubs for embedded targets */
/* NOLINTBEGIN(cert-dcl37-c,readability-identifier-naming,readability-non-const-parameter) */
#if defined(KEEL_NOHEAP_LINK_REJECT) && (KEEL_NOHEAP_LINK_REJECT == 1)
extern CORE_NORETURN void keel_error_dynamic_heap_is_forbidden(void);
void *__wrap_malloc(size_t size);
void *__wrap_calloc(size_t nmemb, size_t size);
void *__wrap_realloc(void *ptr, size_t size);
void __wrap_free(void *ptr);

void *__wrap_malloc(size_t size)
{
    UNUSED(size);
    keel_error_dynamic_heap_is_forbidden();
}

void *__wrap_calloc(size_t nmemb, size_t size)
{
    UNUSED(nmemb);
    UNUSED(size);
    keel_error_dynamic_heap_is_forbidden();
}

void *__wrap_realloc(void *ptr, size_t size)
{
    UNUSED(ptr);
    UNUSED(size);
    keel_error_dynamic_heap_is_forbidden();
}

void __wrap_free(void *ptr)
{
    UNUSED(ptr);
    keel_error_dynamic_heap_is_forbidden();
}
#endif

void _exit(int status);
int _close(int fd);
int _fstat(int fd, struct stat *st);
int _getpid(void);
int _isatty(int fd);
int _kill(int pid, int sig);
int _lseek(int fd, int ptr, int dir);
int _read(int fd, char *ptr, int len);
void *_sbrk(int incr);
int _write(int fd, char *ptr, int len);

void _exit(int status)
{
    UNUSED(status);
    bsp_fatal(KEEL_ERR_FAIL);
}

int _close(int fd)
{
    UNUSED(fd);
    return -1;
}

int _fstat(int fd, struct stat *st)
{
    UNUSED(fd);
    if (st != NULL)
    {
        st->st_mode = S_IFCHR;
    }
    return 0;
}

int _getpid(void)
{
    return 1;
}

int _isatty(int fd)
{
    UNUSED(fd);
    return 1;
}

int _kill(int pid, int sig)
{
    UNUSED(pid);
    UNUSED(sig);
    errno = EINVAL;
    return -1;
}

int _lseek(int fd, int ptr, int dir)
{
    UNUSED(fd);
    UNUSED(ptr);
    UNUSED(dir);
    return 0;
}

int _read(int fd, char *ptr, int len)
{
    UNUSED(fd);
    UNUSED(ptr);
    UNUSED(len);
    return 0;
}

void *_sbrk(int incr)
{
    UNUSED(incr);
    errno = ENOMEM;
    bsp_fatal(KEEL_ERR_NO_MEM);
}

int _write(int fd, char *ptr, int len)
{
    UNUSED(fd);
    UNUSED(ptr);
    return len;
}
/* NOLINTEND(cert-dcl37-c,readability-identifier-naming,readability-non-const-parameter) */
