/*
 * Win32ForthWin — Windows 11 ARM64 loader for a Win32ForthZ tkernel image.
 * Public domain.
 *
 * The Forth is not forked. tkernel.fth, the metacompiler, and the library
 * stay in the Win32ForthZ tree. This file is the host: it maps the image,
 * plants the same HOST_* slots the Mac loader plants, and enters COLD.
 *
 * Forth addresses are 32-bit offsets. x25 is the writable view and x27 is
 * the executable view of the same pages. CELL is 4. The process is 64-bit.
 *
 * Link with /GUARD:NO. Image NEXT is BR into the mapped code, and Control
 * Flow Guard does not know those targets.
 *
 * This host was written on the Mac. It has not been compiled or run on
 * Windows.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAGICN             26350037u
#define HDR_MAGIC          4
#define HDR_APP_ACTUAL     12
#define HDR_SYS_SIZE       16
#define HDR_SYS_ACTUAL     20
#define HDR_SYS_SEPARATION 24
#define HDR_ENTRY          28

#define HOST_EMIT          0x80
#define HOST_KEY           0x88
#define HOST_KEYQ          0x90
#define HOST_RETC          0x98
#define HOST_INCLUDED      0xA0
#define HOST_SAVE2         0xA8
#define HOST_REFILL        0xB0
#define HOST_CLOSE         0xB8
#define HOST_APPSAVE       0xE0

#define CON_X              0xE8
#define CON_Y              0xEC
#define CON_COLS           0xF0
#define CON_ROWS           0xF4

#define V_EVAL             0xD0
#define V_BYE              0xD8
#define V_TIN              0x108
#define V_SOURCEA          0x160
#define V_SOURCEL          0x164
#define V_SP0              0x184
#define V_RP0              0x188

#define TIB                0x320
#define TIB_SIZE           1024
#define SCRATCH            0x800
#define MAX_INC            8
#define MAP_SIZE           (4u * 1024u * 1024u)
#define PATH_N             1024

/* Saved by win_enter.asm across COLD / (EVAL-LINE). */
uint64_t w32f_saved_fp;
uint64_t w32f_enter_dbg[5];
uint64_t w32f_saved_dsp;
uint64_t w32f_saved_rsp;
uint64_t w32f_saved_tos;

extern int w32f_img_enter(void *rw, void *rx, uint32_t entry_cfa);
extern void w32f_img_retc(void);

static uint8_t *g_rw;
static uint8_t *g_rx;
static HANDLE g_section;
static int g_console_in;
static int g_console_out;
static DWORD g_in_mode;
static int g_in_mode_saved;

static int con_x, con_y, con_cols = 80, con_rows = 24;

static FILE *inc_fp;
static FILE *inc_stack[MAX_INC];
static uint8_t tib_stack[MAX_INC][TIB_SIZE];
static uint32_t tin_stack[MAX_INC];
static uint32_t sa_stack[MAX_INC];
static uint32_t sl_stack[MAX_INC];
static int inc_depth;

static int g_auto_chdir;

static uint32_t rd32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static void wr32(uint8_t *p, uint32_t v) {
    memcpy(p, &v, 4);
}

static void console_publish(void) {
    if (!g_rw) return;
    if (con_cols < 1) con_cols = 80;
    if (con_rows < 1) con_rows = 24;
    wr32(g_rw + CON_X, (uint32_t)con_x);
    wr32(g_rw + CON_Y, (uint32_t)con_y);
    wr32(g_rw + CON_COLS, (uint32_t)con_cols);
    wr32(g_rw + CON_ROWS, (uint32_t)con_rows);
}

static void console_sync_size(void) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    HANDLE h;
    int cols, rows;

    if (!g_console_out) return;
    h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!GetConsoleScreenBufferInfo(h, &info)) return;
    cols = (int)info.srWindow.Right - (int)info.srWindow.Left + 1;
    rows = (int)info.srWindow.Bottom - (int)info.srWindow.Top + 1;
    if (cols >= 20) con_cols = cols;
    if (rows >= 1) con_rows = rows;
}

/* Cursor cells update before the byte is written. LF returns to column 0.
 * Forth CR is 10 EMIT. The console turns that into a new line. */
static void console_note(unsigned char c) {
    console_sync_size();
    if (c == '\n' || c == '\r') {
        con_x = 0;
        if (c == '\n') con_y++;
    } else if (c == 8) {
        if (con_x > 0) con_x--;
    } else if (c != 7) {
        con_x++;
        if (con_cols > 0 && con_x >= con_cols) {
            con_x = 0;
            con_y++;
        }
    }
    console_publish();
}

static void img_emit(int c) {
    unsigned char b = (unsigned char)c;
    DWORD n = 0;

    console_note(b);
    if (g_console_out) {
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &b, 1, &n, NULL);
        return;
    }
    fwrite(&b, 1, 1, stdout);
    fflush(stdout);
}

static int img_key(void) {
    char b;
    DWORD n = 0;
    int c;

    if (g_console_in) {
        if (!ReadConsoleA(GetStdHandle(STD_INPUT_HANDLE), &b, 1, &n, NULL) || n == 0)
            exit(0);
        return (unsigned char)b;
    }
    c = getchar();
    if (c == EOF) exit(0);
    return c;
}

/* Forth true is -1. Mouse and key-up records are discarded so they
 * do not sit in front of the next character. */
static int img_keyq(void) {
    HANDLE h;
    INPUT_RECORD rec;
    DWORD n;

    if (!g_console_in) return 0;
    h = GetStdHandle(STD_INPUT_HANDLE);
    for (;;) {
        n = 0;
        if (!PeekConsoleInputA(h, &rec, 1, &n) || n == 0) return 0;
        if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown &&
            rec.Event.KeyEvent.uChar.AsciiChar != 0)
            return -1;
        if (!ReadConsoleInputA(h, &rec, 1, &n)) return 0;
    }
}

static int path_has_ext(const char *path) {
    const char *base = path;
    const char *s;

    for (s = path; *s; s++) {
        if (*s == '/' || *s == '\\') base = s + 1;
    }
    for (s = base; *s; s++) {
        if (*s == '.') return 1;
    }
    return 0;
}

static FILE *fopen_forth(const char *path) {
    FILE *fp;
    char alt[PATH_N];
    size_t n;

    fp = fopen(path, "rb");
    if (fp || path_has_ext(path)) return fp;
    n = strlen(path);
    if (n + 3 >= sizeof alt) return NULL;
    memcpy(alt, path, n);
    memcpy(alt + n, ".f", 3);
    fp = fopen(alt, "rb");
    if (fp) return fp;
    alt[n + 1] = 'F';
    return fopen(alt, "rb");
}

/* Forth true is -1. A missing file returns 0 and INCLUDED prints "?". */
static int img_open_inc(const char *path) {
    FILE *fp;

    if (!g_rw || !path || !path[0]) return 0;
    fp = fopen_forth(path);
    if (!fp) return 0;
    if (inc_depth >= MAX_INC) {
        fclose(fp);
        return 0;
    }
    memcpy(tib_stack[inc_depth], g_rw + TIB, TIB_SIZE);
    tin_stack[inc_depth] = rd32(g_rw + V_TIN);
    sa_stack[inc_depth] = rd32(g_rw + V_SOURCEA);
    sl_stack[inc_depth] = rd32(g_rw + V_SOURCEL);
    inc_stack[inc_depth] = inc_fp;
    inc_depth++;
    inc_fp = fp;
    return -1;
}

static int img_refill(void) {
    uint8_t *tib;
    size_t n;

    if (!g_rw || !inc_fp) return 0;
    tib = g_rw + TIB;
    if (!fgets((char *)tib, TIB_SIZE, inc_fp)) {
        tib[0] = 0;
        wr32(g_rw + V_SOURCEL, 0);
        wr32(g_rw + V_SOURCEA, TIB);
        wr32(g_rw + V_TIN, 0);
        return 0;
    }
    n = strlen((char *)tib);
    while (n && (tib[n - 1] == '\n' || tib[n - 1] == '\r'))
        tib[--n] = 0;
    wr32(g_rw + V_SOURCEL, (uint32_t)n);
    wr32(g_rw + V_SOURCEA, TIB);
    wr32(g_rw + V_TIN, 0);
    return -1;
}

static void img_close_inc(void) {
    if (inc_depth <= 0) {
        if (inc_fp) {
            fclose(inc_fp);
            inc_fp = NULL;
        }
        return;
    }
    if (inc_fp) fclose(inc_fp);
    inc_depth--;
    inc_fp = inc_stack[inc_depth];
    if (!g_rw) return;
    memcpy(g_rw + TIB, tib_stack[inc_depth], TIB_SIZE);
    wr32(g_rw + V_TIN, tin_stack[inc_depth]);
    wr32(g_rw + V_SOURCEA, sa_stack[inc_depth]);
    wr32(g_rw + V_SOURCEL, sl_stack[inc_depth]);
}

/* ( haddr hlen daddr dlen addr u -- ior ). The path is already a C string. */
static int host_save2(uint32_t haddr, uint32_t hlen, uint32_t daddr,
                       uint32_t dlen, const char *path) {
    FILE *fp;

    if (!g_rw || !path || !path[0]) return -1;
    if ((uint64_t)daddr + dlen > MAP_SIZE) return -1;
    if ((uint64_t)haddr + hlen > MAP_SIZE) return -1;
    fp = fopen(path, "wb");
    if (!fp) return -1;
    if (dlen && fwrite(g_rw + daddr, 1, dlen, fp) != dlen) {
        fclose(fp);
        return -1;
    }
    if (hlen && fwrite(g_rw + haddr, 1, hlen, fp) != hlen) {
        fclose(fp);
        return -1;
    }
    if (fclose(fp) != 0) return -1;
    return 0;
}

/* Dictionary snapshot. Not a Windows executable and not a Mac .app.
 * APPSAVE turns APP-TURNKEY on before this call, so the file skips AUTOLOAD.
 * The running image restores the flag after we return. */
static int host_appsave(const char *path) {
    uint32_t aactual, sactual, ssep;
    FILE *fp;

    if (!g_rw || !path || !path[0]) return -1;
    aactual = rd32(g_rw + HDR_APP_ACTUAL);
    sactual = rd32(g_rw + HDR_SYS_ACTUAL);
    ssep = rd32(g_rw + HDR_SYS_SEPARATION);
    if (aactual < 32 || (uint64_t)aactual > MAP_SIZE) return -1;
    if ((uint64_t)ssep + sactual > MAP_SIZE) return -1;
    fp = fopen(path, "wb");
    if (!fp) {
        fprintf(stderr, "w32fwin: cannot write %s\n", path);
        return -1;
    }
    if (fwrite(g_rw, 1, aactual, fp) != aactual) {
        fclose(fp);
        fprintf(stderr, "w32fwin: cannot write %s\n", path);
        return -1;
    }
    if (sactual && fwrite(g_rw + ssep, 1, sactual, fp) != sactual) {
        fclose(fp);
        fprintf(stderr, "w32fwin: cannot write %s\n", path);
        return -1;
    }
    if (fclose(fp) != 0) {
        fprintf(stderr, "w32fwin: cannot write %s\n", path);
        return -1;
    }
    fprintf(stderr, "w32fwin: wrote dictionary image %s\n", path);
    return 0;
}

static void plant_ptr(unsigned off, void *fn) {
    memcpy(g_rw + off, &fn, sizeof fn);
}

static void plant_hosts(void) {
    plant_ptr(HOST_EMIT, (void *)(uintptr_t)img_emit);
    plant_ptr(HOST_KEY, (void *)(uintptr_t)img_key);
    plant_ptr(HOST_KEYQ, (void *)(uintptr_t)img_keyq);
    plant_ptr(HOST_RETC, (void *)(uintptr_t)w32f_img_retc);
    plant_ptr(HOST_INCLUDED, (void *)(uintptr_t)img_open_inc);
    plant_ptr(HOST_REFILL, (void *)(uintptr_t)img_refill);
    plant_ptr(HOST_CLOSE, (void *)(uintptr_t)img_close_inc);
    plant_ptr(HOST_SAVE2, (void *)(uintptr_t)host_save2);
    plant_ptr(HOST_APPSAVE, (void *)(uintptr_t)host_appsave);
    console_publish();
    wr32(g_rw + V_SP0, MAP_SIZE - 0x2000u);
    wr32(g_rw + V_RP0, MAP_SIZE - 0x1000u);
}

static void unmap_image(void) {
    if (g_section) {
        if (g_rx && g_rx != g_rw) UnmapViewOfFile(g_rx);
        if (g_rw) UnmapViewOfFile(g_rw);
        CloseHandle(g_section);
    } else if (g_rw) {
        VirtualFree(g_rw, 0, MEM_RELEASE);
    }
    g_rw = NULL;
    g_rx = NULL;
    g_section = NULL;
}

/* Two views of one section: writes through RW are the bytes NEXT executes
 * through RX. A single RWX allocation is the fallback when the section
 * cannot be created. */
static int map_image(void) {
    HANDLE sec;
    void *rw;
    void *rx;

    sec = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_EXECUTE_READWRITE,
                             0, MAP_SIZE, NULL);
    if (sec) {
        rw = MapViewOfFile(sec, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, MAP_SIZE);
        rx = MapViewOfFile(sec, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, MAP_SIZE);
        if (rw && rx) {
            g_section = sec;
            g_rw = (uint8_t *)rw;
            g_rx = (uint8_t *)rx;
            return 0;
        }
        fprintf(stderr, "w32fwin: dual map failed (error %lu)\n", GetLastError());
        if (rx) UnmapViewOfFile(rx);
        if (rw) UnmapViewOfFile(rw);
        CloseHandle(sec);
    } else {
        fprintf(stderr, "w32fwin: dual map failed (error %lu)\n", GetLastError());
    }

    rw = VirtualAlloc(NULL, MAP_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!rw) {
        fprintf(stderr, "w32fwin: cannot map the image (error %lu)\n",
                GetLastError());
        fprintf(stderr, "w32fwin: dynamic code is blocked for this process\n");
        return -1;
    }
    g_section = NULL;
    g_rw = (uint8_t *)rw;
    g_rx = (uint8_t *)rw;
    return 0;
}

static LONG CALLBACK on_fault(EXCEPTION_POINTERS *ep) {
    DWORD code;
    ULONG_PTR pc;
    uint8_t *p;

    if (!ep || !ep->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;
    code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION &&
        code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_DATATYPE_MISALIGNMENT &&
        code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_PRIV_INSTRUCTION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    pc = (ULONG_PTR)ep->ExceptionRecord->ExceptionAddress;
    fprintf(stderr, "w32fwin: exception %08lx pc=%p\n", code, (void *)pc);
    fprintf(stderr, "  x25=%I64x x27=%I64x entry=%I64x cfa=%I64x br=%I64x\n",
            (unsigned long long)w32f_enter_dbg[0],
            (unsigned long long)w32f_enter_dbg[1],
            (unsigned long long)w32f_enter_dbg[2],
            (unsigned long long)w32f_enter_dbg[3],
            (unsigned long long)w32f_enter_dbg[4]);
    p = (uint8_t *)pc;
    if (g_rx && p >= g_rx && p + 4 <= g_rx + MAP_SIZE) {
        fprintf(stderr, "  rx off=%I64u insn=%08x\n",
                (unsigned long long)(p - g_rx), rd32(p));
    } else if (g_rw && p >= g_rw && p + 4 <= g_rw + MAP_SIZE) {
        fprintf(stderr, "  rw off=%I64u insn=%08x\n",
                (unsigned long long)(p - g_rw), rd32(p));
    }
    fflush(stderr);
    ExitProcess(1);
    return EXCEPTION_EXECUTE_HANDLER;
}

static int boot_bytes(uint8_t *file, long flen) {
    uint32_t magic, aactual, sactual, ssep, entry, sysize;

    if (flen < 32) return -1;
    magic = rd32(file + HDR_MAGIC);
    aactual = rd32(file + HDR_APP_ACTUAL);
    sactual = rd32(file + HDR_SYS_ACTUAL);
    ssep = rd32(file + HDR_SYS_SEPARATION);
    entry = rd32(file + HDR_ENTRY);
    if (magic != MAGICN) {
        fprintf(stderr, "w32fwin: bad MAGIC# %u\n", magic);
        return -1;
    }
    if (aactual == 0 || aactual > (uint32_t)flen) aactual = (uint32_t)flen;
    if (sactual && aactual + sactual > (uint32_t)flen) {
        fprintf(stderr, "w32fwin: truncated dual image\n");
        return -1;
    }
    if (ssep == 0) ssep = 65536;
    if (entry == 0) {
        fprintf(stderr, "w32fwin: ENTRY is 0\n");
        return -1;
    }
    sysize = rd32(file + HDR_SYS_SIZE);
    if (sysize < sactual) sysize = sactual;
    if ((uint64_t)ssep + sysize + 128u * 1024u + 0x3000u > MAP_SIZE) {
        fprintf(stderr, "w32fwin: image does not fit MAP_SIZE\n");
        return -1;
    }
    if (map_image() != 0) return -1;
    memset(g_rw, 0, MAP_SIZE);
    memcpy(g_rw, file, aactual);
    if (sactual) memcpy(g_rw + ssep, file + aactual, sactual);
    plant_hosts();
    FlushInstructionCache(GetCurrentProcess(), g_rx, MAP_SIZE);
    if (g_rw != g_rx)
        FlushInstructionCache(GetCurrentProcess(), g_rw, MAP_SIZE);
    fprintf(stderr, "w32fwin: rw=%p rx=%p %s entry=%u cfa=%u\n",
            (void *)g_rw, (void *)g_rx,
            (g_rw != g_rx) ? "dual" : "rwx",
            entry, rd32(g_rw + entry));
    fprintf(stderr, "w32fwin: SP0=%u RP0=%u eval=%u\n",
            rd32(g_rw + V_SP0), rd32(g_rw + V_RP0), rd32(g_rw + V_EVAL));
    return 0;
}

static int boot_path(const char *path) {
    FILE *fp;
    uint8_t *file;
    long flen;
    int rc;

    fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "w32fwin: cannot open %s\n", path);
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    flen = ftell(fp);
    rewind(fp);
    if (flen < 32 || (unsigned long)flen > MAP_SIZE) {
        fprintf(stderr, "w32fwin: %s is not a tkernel image\n", path);
        fclose(fp);
        return -1;
    }
    file = (uint8_t *)malloc((size_t)flen);
    if (!file || fread(file, 1, (size_t)flen, fp) != (size_t)flen) {
        fprintf(stderr, "w32fwin: read failed\n");
        fclose(fp);
        free(file);
        return -1;
    }
    fclose(fp);
    rc = boot_bytes(file, flen);
    free(file);
    return rc;
}

static int eval_line(const char *line) {
    size_t n;
    uint32_t eval_xt, bye_xt;

    if (!g_rw || !line) return -1;
    n = strlen(line);
    while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) n--;
    if (n >= TIB_SIZE - 1) n = TIB_SIZE - 1;
    memcpy(g_rw + TIB, line, n);
    g_rw[TIB + n] = 0;
    wr32(g_rw + V_SOURCEL, (uint32_t)n);
    wr32(g_rw + V_SOURCEA, TIB);
    wr32(g_rw + V_TIN, 0);
    eval_xt = rd32(g_rw + V_EVAL);
    bye_xt = rd32(g_rw + V_BYE);
    if (eval_xt == 0 || bye_xt == 0) {
        fprintf(stderr, "w32fwin: image has no (EVAL-LINE)/BYE cells\n");
        return -1;
    }
    wr32(g_rw + SCRATCH, bye_xt);
    return w32f_img_enter(g_rw, g_rx, eval_xt);
}

static int file_exists(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static void exe_dir(char *out, size_t n) {
    DWORD got;
    char *slash;

    out[0] = 0;
    got = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (got == 0 || got >= n) {
        out[0] = 0;
        return;
    }
    slash = strrchr(out, '\\');
    if (!slash) slash = strrchr(out, '/');
    if (slash) *slash = 0;
    else out[0] = 0;
}

static int ends_with_ci(const char *s, const char *suf) {
    size_t ns = strlen(s);
    size_t nu = strlen(suf);
    if (ns < nu) return 0;
    return _stricmp(s + (ns - nu), suf) == 0;
}

static int absolute_path(const char *in, char *out, size_t n) {
    DWORD got = GetFullPathNameA(in, (DWORD)n, out, NULL);
    if (got == 0 || got >= n) return -1;
    return 0;
}

/* AUTOLOAD's path is Win32ForthZ/Resources/... from the Win32ForthZ
 * git root (the directory that contains build\ and the inner sources).
 * `image` is already absolute, so the chdir does not break the open. */
static void maybe_chdir_to_repo(const char *image) {
    char dir[PATH_N];
    size_t n;
    const char *suf = "\\build\\tkernel.img";

    if (!g_auto_chdir || !ends_with_ci(image, suf)) return;
    n = strlen(image) - strlen(suf);
    if (n == 0 || n >= sizeof dir) return;
    memcpy(dir, image, n);
    dir[n] = 0;
    if (SetCurrentDirectoryA(dir))
        fprintf(stderr, "w32fwin: current directory %s\n", dir);
}

static int find_image(const char *given, char *out, size_t n) {
    char dir[PATH_N];
    char candidate[PATH_N];
    const char *env;

    g_auto_chdir = 0;
    if (given && given[0]) {
        if (!file_exists(given)) {
            fprintf(stderr, "w32fwin: cannot open %s\n", given);
            return -1;
        }
        snprintf(out, n, "%s", given);
        return 0;
    }
    env = getenv("W32F_IMAGE");
    if (env && env[0]) {
        if (!file_exists(env)) {
            fprintf(stderr, "w32fwin: cannot open %s\n", env);
            return -1;
        }
        snprintf(out, n, "%s", env);
        return 0;
    }
    if (file_exists("build\\tkernel.img")) {
        snprintf(out, n, "build\\tkernel.img");
        g_auto_chdir = 1;
        return 0;
    }
    if (file_exists("..\\Win32ForthZ\\build\\tkernel.img")) {
        snprintf(out, n, "..\\Win32ForthZ\\build\\tkernel.img");
        g_auto_chdir = 1;
        return 0;
    }
    exe_dir(dir, sizeof dir);
    if (dir[0]) {
        snprintf(candidate, sizeof candidate,
                 "%s\\..\\..\\Win32ForthZ\\build\\tkernel.img", dir);
        if (file_exists(candidate)) {
            snprintf(out, n, "%s", candidate);
            g_auto_chdir = 1;
            return 0;
        }
    }
    fprintf(stderr, "w32fwin: no tkernel.img. Pass the image path, or set W32F_IMAGE.\n");
    return -1;
}

static void setup_console(void) {
    HANDLE in, out;
    DWORD mode;

    in = GetStdHandle(STD_INPUT_HANDLE);
    out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleMode(in, &mode)) {
        g_console_in = 1;
        g_in_mode = mode;
        g_in_mode_saved = 1;
        /* ACCEPT echoes. Line mode would hide each key until Enter. */
        mode |= ENABLE_PROCESSED_INPUT;
        mode &= ~(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT);
        SetConsoleMode(in, mode);
    }
    if (GetConsoleMode(out, &mode)) g_console_out = 1;
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleA("Win32ForthWin");
}

static void restore_console(void) {
    if (g_in_mode_saved)
        SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_in_mode);
}

static BOOL WINAPI on_ctrl(DWORD kind) {
    (void)kind;
    restore_console();
    return FALSE;
}

static void usage(void) {
    fprintf(stderr,
            "w32fwin [image] [--eval \"forth line\"]\n"
            "\n"
            "Boots a Win32ForthZ tkernel.img. The default search is\n"
            "build\\tkernel.img, then ..\\Win32ForthZ\\build\\tkernel.img,\n"
            "then the image beside this project. W32F_IMAGE overrides the search.\n"
            "\n"
            "With no --eval, COLD runs. AUTOLOAD includes\n"
            "Win32ForthZ/Resources/AutoLoad/autoload.fth from the Win32ForthZ\n"
            "git root. --eval runs one line and does not AUTOLOAD.\n");
}

int main(int argc, char **argv) {
    const char *image_arg = NULL;
    const char *eval = NULL;
    char image[PATH_N];
    char full[PATH_N];
    int i, rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage();
            return 0;
        }
        if (strcmp(argv[i], "--eval") == 0) {
            if (i + 1 >= argc) {
                usage();
                return 1;
            }
            eval = argv[++i];
            continue;
        }
        if (argv[i][0] == '-') {
            fprintf(stderr, "w32fwin: unknown option %s\n", argv[i]);
            usage();
            return 1;
        }
        if (image_arg) {
            fprintf(stderr, "w32fwin: one image file\n");
            return 1;
        }
        image_arg = argv[i];
    }

    if (find_image(image_arg, image, sizeof image) != 0) return 1;
    if (absolute_path(image, full, sizeof full) != 0) {
        fprintf(stderr, "w32fwin: cannot resolve %s\n", image);
        return 1;
    }
    maybe_chdir_to_repo(full);
    AddVectoredExceptionHandler(1, on_fault);
    setup_console();
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    if (boot_path(full) != 0) {
        restore_console();
        return 1;
    }
    if (eval)
        rc = eval_line(eval);
    else
        rc = w32f_img_enter(g_rw, g_rx, 0);
    restore_console();
    unmap_image();
    return rc;
}
