/*
 * What a failed open returns, on every host.
 *
 * The console, and the Win32 backend through ERROR_PATH_NOT_FOUND, tell a
 * missing file (STATUS_OBJECT_NAME_NOT_FOUND) from a file under a missing
 * directory (STATUS_OBJECT_PATH_NOT_FOUND). The POSIX backend used to answer
 * NAME_NOT_FOUND for both, since ENOENT covers both, and left the Win32 error
 * the bridge prints at 0. A title can branch on the status, so the two hosts
 * must agree. Attribute queries answer NAME_NOT_FOUND for both on both
 * backends today, and stay that way.
 *
 * Cross-platform: Win32 backend on Windows and Proton, POSIX elsewhere.
 */
#include "kernel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xbox_memory_layout.h"
#include <sys/stat.h>
#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

/* Provided by the generated title; nothing here calls a guest function. */
typedef void (*recomp_func_t)(void);
recomp_func_t recomp_lookup(uint32_t xbox_va);
recomp_func_t recomp_lookup(uint32_t xbox_va) { (void)xbox_va; return NULL; }
recomp_func_t recomp_lookup_manual(uint32_t xbox_va);
recomp_func_t recomp_lookup_manual(uint32_t xbox_va) { (void)xbox_va; return NULL; }

/* kernel_file.c; the bridge declares it the same way. */
uint32_t xbox_LastFileError(void);

static int failures;

static void check(int ok, const char *what, unsigned got)
{
    printf("  %-62s %s", what, ok ? "PASS" : "FAIL");
    if (!ok) printf(" -- got 0x%08X", got);
    putchar('\n');
    if (!ok) failures++;
}

static void ansi(XBOX_ANSI_STRING *s, XBOX_OBJECT_ATTRIBUTES *oa, const char *path)
{
    s->Length = (USHORT)strlen(path);
    s->MaximumLength = (USHORT)(s->Length + 1);
    s->Buffer = (PCHAR)path;
    oa->RootDirectory = NULL;
    oa->ObjectName = s;
    oa->Attributes = 0x40;
}

static NTSTATUS open_read(const char *path)
{
    XBOX_ANSI_STRING name;
    XBOX_OBJECT_ATTRIBUTES oa;
    XBOX_IO_STATUS_BLOCK ios;
    HANDLE h = NULL;
    ansi(&name, &oa, path);
    return xbox_NtCreateFile(&h, 0x80100080u /* GENERIC_READ|SYNC|READ_ATTR */, &oa, &ios,
                             NULL, 0, 1 /* share read */, XBOX_FILE_OPEN, 0x60);
}

static NTSTATUS query(const char *path)
{
    XBOX_ANSI_STRING name;
    XBOX_OBJECT_ATTRIBUTES oa;
    XBOX_FILE_NETWORK_OPEN_INFORMATION info;
    ansi(&name, &oa, path);
    return xbox_NtQueryFullAttributesFile(&oa, &info);
}

extern RECOMP_TLS uint32_t g_eax, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
recomp_func_t recomp_lookup_kernel(uint32_t xbox_va);
int xbox_kernel_close_current_file_checked(uint32_t xbox_va);

static uint32_t open_guest_file_for_close(uint8_t *memory, uint32_t access)
{
    uint32_t *stack = (uint32_t *)(memory+0x20000);
    const char path[] = "D:\\adx\\native-close";
    uint16_t *name = (uint16_t *)(memory+0x40100);
    name[0]=sizeof path-1;
    name[1]=sizeof path;
    *(uint32_t *)(memory+0x40104)=0x40200;
    memcpy(memory+0x40200,path,sizeof path);
    *(uint32_t *)(memory+0x40004)=0x40100;
    uint32_t args[] = {0,0x40500,access,0x40000,0x40600,1,0x60};
    memcpy(stack,args,sizeof args);
    g_esp=0x20000;
    recomp_lookup_kernel(*(uint32_t *)(memory+0x10000))();
    if (g_eax || g_esp!=0x20000+sizeof args)
        return 0;
    return *(uint32_t *)(memory+0x40500);
}

static void check_guest_checked_close(const char *path)
{
    const size_t extent=16*1024*1024;
    uint8_t *memory=VirtualAlloc(NULL,extent,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    struct stat wanted;
    if (!memory || stat(path,&wanted)!=0) {
        check(0,"prepare guest checked-close fixture",0);
        if (memory) VirtualFree(memory,0,MEM_RELEASE);
        return;
    }
    g_xbox_mem_offset=(ptrdiff_t)memory;
    g_xbox_map_size=extent;
    *(uint32_t *)(memory+0x10000)=0x800000CAu; /* NtOpenFile */
    *(uint32_t *)(memory+0x10004)=0x800000BBu; /* NtClose */
    xbox_kernel_set_thunk_address(0x10000,2);
    xbox_kernel_bridge_init();
    const uint32_t close_va=*(uint32_t *)(memory+0x10004);

    for (int fault=0;fault<2;++fault) {
        uint32_t access = 0x40100000; /* GENERIC_WRITE | SYNCHRONIZE */
#if defined(_WIN32)
        /* A read-only handle can close but cannot flush. */
        if (fault) access = 0x80100000;
#endif
        uint32_t handle=open_guest_file_for_close(memory, access);
        if (!handle) {
            check(0,"open real file through guest thunk",g_eax);
            break;
        }
#if !defined(_WIN32)
        if (fault) {
            int detached=0;
            for (int fd=3;fd<256;++fd) {
                struct stat current;
                if (fstat(fd,&current)==0 && current.st_dev==wanted.st_dev &&
                        current.st_ino==wanted.st_ino && close(fd)==0)
                    ++detached;
            }
            check(detached==1,"invalidate the native descriptor behind the guest token",(unsigned)detached);
        }
#endif
        *(uint32_t *)(memory+0x20004)=handle;
        g_esp=0x20000;
        int called=xbox_kernel_close_current_file_checked(close_va);
        uint32_t expected=fault?(uint32_t)STATUS_UNSUCCESSFUL:STATUS_SUCCESS;
        check(called && g_eax==expected && g_esp==0x20008,
              fault?"checked dispatch reports flush or close failure":"checked dispatch flushes and closes a real file",g_eax);
    }
    g_xbox_mem_offset=0;
    g_xbox_map_size=0;
    VirtualFree(memory,0,MEM_RELEASE);
}

static void check_host_file_close(const char *directory)
{
    char path[700];
    snprintf(path, sizeof path, "%s/native-close", directory);
#if defined(_WIN32)
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE || !CloseHandle(file)) {
        check(0, "prepare host file", GetLastError());
        return;
    }
    check_guest_checked_close(path);
    check(DeleteFileA(path), "checked close releases file after flush failure", 0);
#else
    int fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        check(0, "prepare real host file for close failure", 0);
        return;
    }
    HANDLE file = w32_open_handle(fd, path);
    close(fd); /* The live host handle now refers to a closed descriptor. */
    NTSTATUS status = xbox_NtClose(file);
    check(status == STATUS_UNSUCCESSFUL, "host close EBADF propagates", (unsigned)status);
    fd = open(path, O_RDWR);
    if (fd >= 0) {
        status = xbox_NtClose(w32_open_handle(fd, path));
        check(status == STATUS_SUCCESS, "valid host file closes successfully", (unsigned)status);
    } else {
        check(0, "reopen real host file", 0);
    }
    check_guest_checked_close(path);
    unlink(path);
#endif
}

int main(int argc, char **argv)
{
    char root[512], adx[600];
    NTSTATUS st;

    /* argv[1]: write the report there (Proton drops a console exe's stdout) */
    if (argc > 1 && !freopen(argv[1], "w", stdout)) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
#if defined(_WIN32)
    {
        char tmp[MAX_PATH];
        GetTempPathA(MAX_PATH, tmp);
        unsigned n = 0;
        /* Wine reuses process ids from one run to the next, so the id
         * alone can name a directory an earlier run left behind. */
        do snprintf(root, sizeof root, "%sfilestatus-%lu-%u", tmp, (unsigned long)GetCurrentProcessId(), n);
        while (!CreateDirectoryA(root, NULL) && ++n < 1000);
        if (n == 1000) return 2;
        snprintf(adx, sizeof adx, "%s\\adx", root);
        CreateDirectoryA(adx, NULL);
    }
#else
    {
        char tmpl[] = "/tmp/filestatusXXXXXX";
        if (!mkdtemp(tmpl)) return 2;
        snprintf(root, sizeof root, "%s", tmpl);
        snprintf(adx, sizeof adx, "%s/adx", root);
        mkdir(adx, 0755);
    }
#endif
    xbox_path_init(root, root);

    printf("failed open status\n");
    st = open_read("D:\\adx\\music_TITLE.adx");
    check((uint32_t)st == 0xC0000034u, "missing file, directory present: NAME_NOT_FOUND", (unsigned)st);
    check(xbox_LastFileError() == 2u, "... and win32 err 2 (ERROR_FILE_NOT_FOUND)", xbox_LastFileError());
    st = open_read("D:\\media\\event\\CLIP0001.BIN");
    check((uint32_t)st == 0xC000003Au, "missing directory: PATH_NOT_FOUND", (unsigned)st);
    check(xbox_LastFileError() == 3u, "... and win32 err 3 (ERROR_PATH_NOT_FOUND)", xbox_LastFileError());

    printf("attribute query status (unchanged)\n");
    st = query("D:\\adx\\music_TITLE.adx");
    check((uint32_t)st == 0xC0000034u, "missing file: NAME_NOT_FOUND", (unsigned)st);
    st = query("D:\\media\\event\\CLIP0001.BIN");
    check((uint32_t)st == 0xC0000034u, "missing directory: NAME_NOT_FOUND too", (unsigned)st);

    check_host_file_close(adx);

    printf("%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
