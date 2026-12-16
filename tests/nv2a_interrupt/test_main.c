#include "xbox_memory_layout.h"

#include <stdio.h>
#include <stdlib.h>

#define PMC     0xFD000100u
#define PTIMER  0xFD009100u
#define PGRAPH  0xFD400100u
#define PCRTC   0xFD600100u
#define ENABLE  0x40u
#define TIMER_SUMMARY (1u << 20)
#define GRAPH_SUMMARY (1u << 12)
#define CRTC_SUMMARY  (1u << 24)

/* The recompiled title supplies these. The interrupt register model never
 * calls guest code. */
typedef void (*recomp_func_t)(void);
recomp_func_t recomp_lookup(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

static struct {
    uint32_t address;
    volatile LONG status, enable;
} registers[] = {{PMC}, {PTIMER}, {PGRAPH}, {PCRTC}};

static uint32_t pause_read, pause_write;
static volatile LONG armed;
static HANDLE paused, resume, concurrent_start;

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "line %d: %s failed\n", __LINE__, #expr); exit(1); } \
} while (0)

static volatile LONG *word(uint32_t va)
{
    for (unsigned i = 0; i < sizeof(registers) / sizeof(registers[0]); ++i) {
        if (registers[i].address == va) return &registers[i].status;
        if (registers[i].address + ENABLE == va) return &registers[i].enable;
    }
    abort();
}

static void pause_access(void)
{
    if (InterlockedExchange(&armed, 0)) {
        SetEvent(paused);
        CHECK(WaitForSingleObject(resume, 3000) == WAIT_OBJECT_0);
    }
}

static uint32_t reg_read(uint32_t va)
{
    uint32_t value = (uint32_t)InterlockedCompareExchange(word(va), 0, 0);
    if (va == pause_read) pause_access();
    return value;
}

static void reg_write(uint32_t va, uint32_t value)
{
    if (va == pause_write) pause_access();
    InterlockedExchange(word(va), (LONG)value);
}

static DWORD WINAPI raise_pending(LPVOID unused)
{
    (void)unused;
    xbox_Nv2aIntrRaise(PTIMER, 2);
    return 0;
}

static DWORD WINAPI refresh_summary(LPVOID unused)
{
    (void)unused;
    xbox_Nv2aIntrUpdate();
    return 0;
}

static DWORD WINAPI raise_other_bit(LPVOID unused)
{
    (void)unused;
    SetEvent(concurrent_start);
    xbox_Nv2aIntrRaise(PTIMER, 1);
    return 0;
}

static DWORD WINAPI ack_and_raise(LPVOID unused)
{
    (void)unused;
    SetEvent(concurrent_start);
    xbox_Nv2aIntrAck(PTIMER, 1);
    xbox_Nv2aIntrAck(PTIMER, 1);
    xbox_Nv2aIntrRaise(PGRAPH, 0x100000u);
    xbox_Nv2aIntrUpdate();
    return 0;
}

static void overlap(LPTHREAD_START_ROUTINE operation, LPTHREAD_START_ROUTINE competing)
{
    InterlockedExchange(&armed, 1);
    HANDLE first = CreateThread(NULL, 0, operation, NULL, 0, NULL);
    CHECK(first && WaitForSingleObject(paused, 3000) == WAIT_OBJECT_0);
    HANDLE concurrent = CreateThread(NULL, 0, competing, NULL, 0, NULL);
    CHECK(concurrent && WaitForSingleObject(concurrent_start, 3000) == WAIT_OBJECT_0);
    DWORD before_resume = WaitForSingleObject(concurrent, 50);
    SetEvent(resume);
    CHECK(WaitForSingleObject(first, 3000) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(concurrent, 3000) == WAIT_OBJECT_0);
    CloseHandle(first);
    CloseHandle(concurrent);
    CHECK(before_resume == WAIT_TIMEOUT);
}

int main(void)
{
    for (unsigned i = 0; i < sizeof(registers) / sizeof(registers[0]); ++i)
        xbox_Nv2aSetPageHooks(registers[i].address & ~0xFFFu, reg_read, reg_write);
    paused = CreateEventW(NULL, FALSE, FALSE, NULL);
    resume = CreateEventW(NULL, FALSE, FALSE, NULL);
    concurrent_start = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(paused && resume && concurrent_start);

    xbox_Nv2aIntrEnable(PTIMER + ENABLE, UINT32_MAX, 3);
    xbox_Nv2aIntrEnable(PGRAPH + ENABLE, UINT32_MAX, 0x100000u);
    xbox_Nv2aIntrEnable(PCRTC + ENABLE, UINT32_MAX, 1);
    xbox_Nv2aIntrRaise(PCRTC, 1);

    /* Concurrent producers of separate bits in the same word both latch. */
    pause_read = PTIMER;
    overlap(raise_pending, raise_other_bit);
    pause_read = 0;
    CHECK(xbox_Nv2aIntrRead(PTIMER) == 3);
    xbox_Nv2aIntrAck(PTIMER, 2);
    CHECK(reg_read(PMC) == (CRTC_SUMMARY | TIMER_SUMMARY));

    /* Pause the raise after reading bit 0. An acknowledgement must not be
     * undone when the raise stores the different bit in that same word. */
    pause_read = PTIMER;
    overlap(raise_pending, ack_and_raise);
    pause_read = 0;
    CHECK(xbox_Nv2aIntrRead(PTIMER) == 2);
    CHECK(reg_read(PMC) == (CRTC_SUMMARY | TIMER_SUMMARY | GRAPH_SUMMARY));
    xbox_Nv2aIntrAck(PTIMER, 2);
    xbox_Nv2aIntrAck(PGRAPH, 0x100000u);

    /* Pause a refresh with an obsolete summary in hand. It must finish
     * before an acknowledgement and another unit's raise publish theirs. */
    xbox_Nv2aIntrRaise(PTIMER, 1);
    pause_write = PMC;
    overlap(refresh_summary, ack_and_raise);
    pause_write = 0;
    CHECK(xbox_Nv2aIntrRead(PTIMER) == 0);
    CHECK(reg_read(PMC) == (CRTC_SUMMARY | GRAPH_SUMMARY));

    /* Masking suppresses the summary without clearing pending status. A
     * partial enable write preserves other bits, and re-enabling asserts it. */
    xbox_Nv2aIntrEnable(PTIMER + ENABLE, 2, 0);
    xbox_Nv2aIntrRaise(PTIMER, 2);
    CHECK(xbox_Nv2aIntrRead(PTIMER) == 2);
    CHECK(xbox_Nv2aIntrRead(PTIMER + ENABLE) == 1);
    CHECK(reg_read(PMC) == (CRTC_SUMMARY | GRAPH_SUMMARY));
    xbox_Nv2aIntrEnable(PTIMER + ENABLE, 2, 2);
    CHECK(reg_read(PMC) == (CRTC_SUMMARY | TIMER_SUMMARY | GRAPH_SUMMARY));
    xbox_Nv2aIntrAck(PTIMER, 2);
    xbox_Nv2aIntrAck(PGRAPH, 0x100000u);
    xbox_Nv2aIntrAck(PCRTC, 1);
    CHECK(reg_read(PMC) == 0);

    CloseHandle(concurrent_start);
    CloseHandle(resume);
    CloseHandle(paused);
    puts("Overlapping raises, repeated acknowledgements, enable changes and PMC publication passed.");
    return 0;
}
