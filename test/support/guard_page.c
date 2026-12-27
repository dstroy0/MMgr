#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1
#endif

#include "guard_page.h"

#if MMGR_GUARD_SUPPORTED

#include <setjmp.h>

#if defined(_WIN32)
typedef jmp_buf mmgr_guard_jmp;
#define MMGR_GUARD_SETJMP(b) setjmp(b)
#define MMGR_GUARD_LONGJMP(b) longjmp((b), 1)
#else
typedef sigjmp_buf mmgr_guard_jmp;
#define MMGR_GUARD_SETJMP(b) sigsetjmp((b), 1)
#define MMGR_GUARD_LONGJMP(b) siglongjmp((b), 1)
#endif

static mmgr_guard_jmp s_trap;
static _Atomic int s_trapped;
static _Atomic int s_armed;

static _Atomic unsigned char s_touched;

#if defined(_WIN32)

#include <windows.h>

static LONG CALLBACK on_fault(PEXCEPTION_POINTERS info)
{
    if (s_armed && info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
    {
        s_trapped = 1;
        MMGR_GUARD_LONGJMP(s_trap);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static embed_address page_bytes(void)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (embed_address)si.dwPageSize;
}

static unsigned char *reserve(embed_address page)
{
    unsigned char *p = (unsigned char *)VirtualAlloc(EMBED_NULL, page * 3u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD old;

    if (p == EMBED_NULL)
    {
        return EMBED_NULL;
    }
    if (!VirtualProtect(p, page, PAGE_NOACCESS, &old) || !VirtualProtect(p + page * 2u, page, PAGE_NOACCESS, &old))
    {
        return EMBED_NULL;
    }
    AddVectoredExceptionHandler(1, on_fault);
    return p;
}

#else

#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

static void on_fault(int sig)
{
    (void)sig;
    if (s_armed)
    {
        s_trapped = 1;
        MMGR_GUARD_LONGJMP(s_trap);
    }
    _exit(1);
}

static embed_address page_bytes(void)
{
    return (embed_address)sysconf(_SC_PAGESIZE);
}

static unsigned char *reserve(embed_address page)
{
    unsigned char *p =
        (unsigned char *)mmap(EMBED_NULL, page * 3u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    struct sigaction sa;

    if (p == MAP_FAILED)
    {
        return EMBED_NULL;
    }
    if (mprotect(p, page, PROT_NONE) != 0 || mprotect(p + page * 2u, page, PROT_NONE) != 0)
    {
        return EMBED_NULL;
    }

    sa.sa_handler = on_fault;
    sa.sa_flags = 0;
    (void)sigemptyset(&sa.sa_mask);
    (void)sigaction(SIGSEGV, &sa, EMBED_NULL);
    (void)sigaction(SIGBUS, &sa, EMBED_NULL);
    return p;
}

#endif

static embed_address s_page;
static unsigned char *s_region;

static void ensure(void)
{
    if (s_page == 0u)
    {
        s_page = page_bytes();
        s_region = reserve(s_page);
        if (s_region == EMBED_NULL)
        {
            s_page = 0u;
        }
    }
}

int mmgr_guard_available(void)
{
    ensure();
    return s_region != EMBED_NULL;
}

embed_address mmgr_guard_page_size(void)
{
    ensure();
    return s_region != EMBED_NULL ? s_page : 0u;
}

unsigned char *mmgr_guard_run(void)
{
    ensure();
    return s_region != EMBED_NULL ? s_region + s_page : EMBED_NULL;
}

int mmgr_guard_traps_on(const unsigned char *p)
{
    ensure();
    s_trapped = 0;
    s_armed = 1;
    if (MMGR_GUARD_SETJMP(s_trap) == 0)
    {
        // nothing reads s_touched, and therefore an optimizer may drop the store and the load with it. A
        // volatile read is the single one access no build can remove, and it is what has to touch the page
        s_touched = *(const volatile unsigned char *)p;
    }
    s_armed = 0;
    return s_trapped;
}

int mmgr_guard_run_thunk(void (*fn)(void *), void *ctx)
{
    ensure();
    s_trapped = 0;
    s_armed = 1;
    if (MMGR_GUARD_SETJMP(s_trap) == 0)
    {
        fn(ctx);
    }
    s_armed = 0;
    return s_trapped;
}

#else

int mmgr_guard_available(void)
{
    return 0;
}

embed_address mmgr_guard_page_size(void)
{
    return 0u;
}

unsigned char *mmgr_guard_run(void)
{
    return EMBED_NULL;
}

int mmgr_guard_traps_on(const unsigned char *p)
{
    (void)p;
    return 0;
}

int mmgr_guard_run_thunk(void (*fn)(void *), void *ctx)
{
    (void)fn;
    (void)ctx;
    return 0;
}

#endif
