/*
 * Win32ForthWin — Windows 11 ARM64 loader for a Win32ForthZ tkernel image.
 * Public domain.
 *
 * The Forth is not forked. tkernel.fth, the metacompiler, and the library
 * stay in the Win32ForthZ tree. This file is the host: it maps the image,
 * plants the same HOST_* slots the Mac loader plants, and enters COLD.
 *
 * Forth addresses are 32-bit offsets. On ARM64, x25 is the writable view
 * and x27 is the executable view. On x64 those origins are r15 and r14,
 * and the host slots point at trampolines in win_enter_x64.asm. CELL is
 * 4. The process is 64-bit. The default image is tkernel.img on ARM64
 * and tkernel-x64.img on x64.
 *
 * Link with /GUARD:NO. Image NEXT is BR into the mapped code, and Control
 * Flow Guard does not know those targets.
 *
 * DIR, CHDIR, the ANSI file words, and EDIT enter through a stub planted
 * at origin 0x190. The function pointer is at 0x1D8. A Windows HANDLE
 * does not fit in a Forth cell, so file ids are small integers.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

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

/* 0x190..0x1FF is the header gap before POCKET. The stub is code.
 * 0x1D8 is the dispatcher pointer. 0x1E0 is the stack result. */
#define HOST_STUB          0x190
#define HOST_FN            0x1D8
#define HOST_SP            0x1E0
#define HOST_TOS           0x1E8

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

#ifdef _M_X64
#define W32F_IMAGE_NAME    "tkernel-x64.img"
#define W32F_BANNER \
    "=== Win32ForthWin 0.7.0 x64 === Dec 17, 2026 07:27 AM ==="
#else
#define W32F_IMAGE_NAME    "tkernel.img"
#define W32F_BANNER \
    "=== Win32ForthWin 0.7.0 === Dec 17, 2026 07:27 AM ==="
#endif

/* Saved by win_enter.asm across COLD / (EVAL-LINE). */
uint64_t w32f_saved_fp;
uint64_t w32f_enter_dbg[5];
uint64_t w32f_saved_dsp;
uint64_t w32f_saved_rsp;
uint64_t w32f_saved_tos;

extern int w32f_img_enter(void *rw, void *rx, uint32_t entry_cfa);
extern void w32f_img_retc(void);

#ifdef _M_X64
extern void w32f_tramp_emit(void);
extern void w32f_tramp_key(void);
extern void w32f_tramp_keyq(void);
extern void w32f_tramp_open(void);
extern void w32f_tramp_refill(void);
extern void w32f_tramp_close(void);
extern void w32f_tramp_save2(void);
extern void w32f_tramp_appsave(void);
extern void w32f_host_stub(void);
#endif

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

static int absolute_path(const char *in, char *out, size_t n);
static int ends_with_ci(const char *s, const char *suf);

static uint16_t rd16(const uint8_t *p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}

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

/* The running program plus the dictionary appended after the PE.
 * A saved program is larger than this. */
#define FILE_CAP (MAP_SIZE + (2u * 1024u * 1024u))

static int exe_module(char *out, size_t n) {
    DWORD got = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (got == 0 || got >= n) {
        if (n) out[0] = 0;
        return -1;
    }
    return 0;
}

/* First byte after the PE sections. An APPSAVE dictionary starts there. */
static int pe_payload_off(const uint8_t *file, size_t flen, size_t *off) {
    uint32_t lfanew, nsec, opt_size, i;
    uint64_t end, sec;

    if (flen < 0x40) return -1;
    if (rd16(file) != 0x5A4D) return -1;
    lfanew = rd32(file + 0x3C);
    if ((uint64_t)lfanew + 24u > flen) return -1;
    if (rd32(file + lfanew) != 0x00004550u) return -1;
    nsec = rd16(file + lfanew + 6);
    opt_size = rd16(file + lfanew + 20);
    if (nsec > 96) return -1;
    if ((uint64_t)lfanew + 24u + opt_size + (uint64_t)nsec * 40u > flen)
        return -1;
    if (rd16(file + lfanew + 24) != 0x20B) return -1;
    end = rd32(file + lfanew + 24 + 60);
    sec = (uint64_t)lfanew + 24u + opt_size;
    for (i = 0; i < nsec; i++) {
        uint64_t raw = rd32(file + sec + 20);
        uint64_t rsz = rd32(file + sec + 16);
        if (raw + rsz > end) end = raw + rsz;
        sec += 40;
    }
    if (end > flen) return -1;
    *off = (size_t)end;
    return 0;
}

static int image_at(const uint8_t *file, size_t flen, size_t off) {
    if (off + 32 > flen) return 0;
    return rd32(file + off + HDR_MAGIC) == MAGICN;
}

/* 0 ok, -2 too large, -1 unreadable. */
static int read_whole(const char *path, uint8_t **out, size_t *out_n) {
    FILE *fp;
    long flen;
    uint8_t *file;

    *out = NULL;
    fp = fopen(path, "rb");
    if (!fp) return -1;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    flen = ftell(fp);
    rewind(fp);
    if (flen < 32) {
        fclose(fp);
        return -1;
    }
    if ((unsigned long)flen > FILE_CAP) {
        fclose(fp);
        return -2;
    }
    file = (uint8_t *)malloc((size_t)flen);
    if (!file || fread(file, 1, (size_t)flen, fp) != (size_t)flen) {
        fclose(fp);
        free(file);
        return -1;
    }
    fclose(fp);
    *out = file;
    *out_n = (size_t)flen;
    return 0;
}

static int resolve_exe_dest(const char *in, char *out, size_t n) {
    char abs[PATH_N];
    size_t len;

    if (!in || !in[0]) return -1;
    if (absolute_path(in, abs, sizeof abs) != 0) return -1;
    len = strlen(abs);
    if (!ends_with_ci(abs, ".exe")) {
        if (len + 4 >= sizeof abs) return -1;
        memcpy(abs + len, ".exe", 5);
        len += 4;
    }
    if (len + 1 > n) return -1;
    memcpy(out, abs, len + 1);
    return 0;
}

static int same_file(const char *a, const char *b) {
    HANDLE ha, hb;
    BY_HANDLE_FILE_INFORMATION ia, ib;
    int same;

    if (_stricmp(a, b) == 0) return 1;
    ha = CreateFileA(a, FILE_READ_ATTRIBUTES,
                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                     NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (ha == INVALID_HANDLE_VALUE) return 0;
    hb = CreateFileA(b, FILE_READ_ATTRIBUTES,
                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                     NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hb == INVALID_HANDLE_VALUE) {
        CloseHandle(ha);
        return 0;
    }
    same = GetFileInformationByHandle(ha, &ia) &&
           GetFileInformationByHandle(hb, &ib) &&
           ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber &&
           ia.nFileIndexHigh == ib.nFileIndexHigh &&
           ia.nFileIndexLow == ib.nFileIndexLow;
    CloseHandle(ha);
    CloseHandle(hb);
    return same;
}

/* Copy this program and append the dictionary. A name with no .exe
 * suffix gets one. APPSAVE turns APP-TURNKEY on before this call, so
 * the saved program skips AUTOLOAD. The running image restores the
 * flag after we return. The previous overlay, if this program was
 * itself saved, is not copied. */
static int host_appsave(const char *path) {
    char dest[PATH_N];
    char tmp[PATH_N];
    char self[PATH_N];
    uint8_t *pe = NULL;
    size_t pe_n = 0, pe_end = 0;
    uint32_t aactual, sactual, ssep;
    FILE *fp;
    int rd, bad;

    if (!g_rw || !path || !path[0]) return -1;
    aactual = rd32(g_rw + HDR_APP_ACTUAL);
    sactual = rd32(g_rw + HDR_SYS_ACTUAL);
    ssep = rd32(g_rw + HDR_SYS_SEPARATION);
    if (aactual < 32 || (uint64_t)aactual > MAP_SIZE) return -1;
    if ((uint64_t)ssep + sactual > MAP_SIZE) return -1;
    if (resolve_exe_dest(path, dest, sizeof dest) != 0) {
        fprintf(stderr, "w32fwin: cannot use that filename\n");
        return -1;
    }
    if (strlen(dest) + strlen(".building") >= sizeof tmp) {
        fprintf(stderr, "w32fwin: filename is too long\n");
        return -1;
    }
    if (exe_module(self, sizeof self) != 0) {
        fprintf(stderr, "w32fwin: cannot find the running program\n");
        return -1;
    }
    if (same_file(self, dest)) {
        fprintf(stderr, "w32fwin: cannot replace the running program\n");
        return -1;
    }
    rd = read_whole(self, &pe, &pe_n);
    if (rd != 0 || pe_payload_off(pe, pe_n, &pe_end) != 0) {
        free(pe);
        fprintf(stderr, "w32fwin: cannot read the running program\n");
        return -1;
    }
    snprintf(tmp, sizeof tmp, "%s.building", dest);
    fp = fopen(tmp, "wb");
    if (!fp) {
        free(pe);
        fprintf(stderr, "w32fwin: cannot write %s\n", dest);
        return -1;
    }
    bad = 0;
    if (fwrite(pe, 1, pe_end, fp) != pe_end) bad = 1;
    else if (fwrite(g_rw, 1, aactual, fp) != aactual) bad = 1;
    else if (sactual && fwrite(g_rw + ssep, 1, sactual, fp) != sactual) bad = 1;
    if (fclose(fp) != 0) bad = 1;
    free(pe);
    if (bad) {
        remove(tmp);
        fprintf(stderr, "w32fwin: cannot write %s\n", dest);
        return -1;
    }
    if (!MoveFileExA(tmp, dest,
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(tmp);
        fprintf(stderr, "w32fwin: cannot write %s\n", dest);
        return -1;
    }
    fprintf(stderr, "w32fwin: wrote %s\n", dest);
    return 0;
}

/* Selectors for (HOST). files-win.fth passes the same numbers. */
enum {
    OP_GETCWD = 0,
    OP_CHDIR  = 1,
    OP_DIR    = 2,
    OP_EDIT   = 3,
    OP_OPEN   = 4,
    OP_CREATE = 5,
    OP_CLOSE  = 6,
    OP_READ   = 7,
    OP_WRITE  = 8,
    OP_DELETE = 9,
    OP_RENAME = 10,
    OP_FPOS   = 11,
    OP_REPOS  = 12,
    OP_FSIZE  = 13,
    OP_STATUS = 14,
    OP_FLUSH  = 15,
    OP_RESIZE = 16,
    OP_APPEND = 17,
    OP_RLINE  = 18,
    OP_WLINE  = 19
};

#define FORTH_FILES 32
#define EDIT_CAP    (1024u * 1024u)
#define EDIT_SAVE   1001
#define EDIT_CLOSE  1002

#ifndef _M_X64
/* Assembled by armasm64. Origin 0x190, 64 bytes, ends before 0x1D8.
 *   stp x29, x30, [sp, #-16]!
 *   mov x0, x22
 *   mov w1, w20
 *   ldr x5, [x25, #0x1D8]
 *   cbz x5, fail
 *   blr x5
 *   b   done
 * fail: mov w20, #-1 / b next
 * done: ldr x22, [x25, #0x1E0] / ldr w20, [x25, #0x1E8]
 * next: the image NEXT sequence
 */
static const uint32_t host_stub_insns[] = {
    0xA9BF7BFDu, 0xAA1603E0u, 0x2A1403E1u, 0xF940EF25u,
    0xB4000065u, 0xD63F00A0u, 0x14000003u, 0x12800014u,
    0x14000003u, 0xF940F336u, 0xB941EB34u, 0xB8404660u,
    0x8B204335u, 0xB94002A0u, 0x8B204361u, 0xD61F0020u
};
#endif

static HANDLE g_file[FORTH_FILES];
static HWND g_ed_text, g_ed_save, g_ed_close;
static int g_ed_dirty, g_ed_load;
static char g_ed_path[PATH_N];

static void host_say(const char *s) {
    if (!s) return;
    while (*s) img_emit((unsigned char)*s++);
}

static void host_fmt(const char *fmt, ...) {
    char buf[1200];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    buf[sizeof buf - 1] = 0;
    host_say(buf);
}

static int in_map(uint32_t addr, uint32_t len) {
    if (!g_rw) return 0;
    if ((uint64_t)addr + (uint64_t)len > MAP_SIZE) return 0;
    return 1;
}

static int cell_ok(uint64_t sp) {
    uintptr_t base, p;

    if (!g_rw) return 0;
    base = (uintptr_t)g_rw;
    p = (uintptr_t)sp;
    return p >= base && p + 4u <= base + MAP_SIZE;
}

static uint32_t cell_pop(uint64_t *sp) {
    uint32_t v = 0;

    if (cell_ok(*sp)) memcpy(&v, (void *)(uintptr_t)*sp, 4);
    *sp += 4;
    return v;
}

static void cell_push(uint64_t *sp, uint32_t v) {
    *sp -= 4;
    if (cell_ok(*sp)) memcpy((void *)(uintptr_t)*sp, &v, 4);
}

static void host_done(uint64_t sp, uint32_t tos) {
    memcpy(g_rw + HOST_SP, &sp, 8);
    wr32(g_rw + HOST_TOS, tos);
}

static int copy_forth(uint32_t addr, uint32_t len, char *dst, size_t cap) {
    size_t n;

    if (!dst || cap == 0 || !in_map(addr, len)) return -1;
    n = len;
    if (n >= cap) n = cap - 1;
    memcpy(dst, g_rw + addr, n);
    dst[n] = 0;
    return 0;
}

static int copy_z(uint32_t addr, char *dst, size_t cap) {
    size_t i;

    if (!dst || cap == 0 || !in_map(addr, 1)) return -1;
    for (i = 0; i + 1 < cap; i++) {
        if (!in_map(addr + (uint32_t)i, 1)) {
            dst[0] = 0;
            return -1;
        }
        dst[i] = (char)g_rw[addr + i];
        if (dst[i] == 0) return 0;
    }
    dst[cap - 1] = 0;
    return 0;
}

static HANDLE file_handle(uint32_t id) {
    if (id == 0 || id >= FORTH_FILES) return NULL;
    return g_file[id];
}

static uint32_t file_alloc(HANDLE h) {
    uint32_t i;

    for (i = 1; i < FORTH_FILES; i++) {
        if (!g_file[i]) {
            g_file[i] = h;
            return i;
        }
    }
    CloseHandle(h);
    return 0;
}

static void op_getcwd(uint32_t addr) {
    char tmp[1024];
    DWORD n;

    if (!in_map(addr, 258)) return;
    n = GetCurrentDirectoryA((DWORD)sizeof tmp, tmp);
    if (n == 0 || n >= sizeof tmp) n = 0;
    if (n > 255) n = 255;
    g_rw[addr] = (uint8_t)n;
    if (n) memcpy(g_rw + addr + 1, tmp, n);
    g_rw[addr + 1 + n] = 0;
}

static void op_dir(uint32_t addr, uint32_t len) {
    char spec[PATH_N];
    char pat[PATH_N];
    WIN32_FIND_DATAA fd;
    HANDLE find;
    unsigned files = 0;
    unsigned long long bytes = 0;
    const char *use = spec;
    DWORD attr;
    size_t n;

    if (copy_forth(addr, len, spec, sizeof spec) != 0 || spec[0] == 0)
        snprintf(spec, sizeof spec, "*.*");
    if (!strchr(spec, '*') && !strchr(spec, '?')) {
        attr = GetFileAttributesA(spec);
        if (attr != INVALID_FILE_ATTRIBUTES &&
            (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            n = strlen(spec);
            if (n && (spec[n - 1] == '\\' || spec[n - 1] == '/'))
                snprintf(pat, sizeof pat, "%s*.*", spec);
            else
                snprintf(pat, sizeof pat, "%s\\*.*", spec);
            use = pat;
        }
    }
    host_say("\nDirectory of: ");
    host_say(use);
    find = FindFirstFileA(use, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            unsigned long long sz;

            if (strcmp(fd.cFileName, ".") == 0 ||
                strcmp(fd.cFileName, "..") == 0)
                continue;
            files++;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                host_say("\n         dir ");
            } else {
                sz = ((unsigned long long)fd.nFileSizeHigh << 32) |
                     fd.nFileSizeLow;
                bytes += sz;
                host_fmt("\n%12u ", fd.nFileSizeLow);
            }
            host_say(fd.cFileName);
        } while (FindNextFileA(find, &fd));
        FindClose(find);
    }
    host_fmt("\n%u Files displayed, using %llu bytes of disk.", files, bytes);
}

static int edit_save(HWND owner) {
    int n;
    char *buf;
    HANDLE h;
    DWORD wrote = 0;
    char title[PATH_N + 40];

    if (!g_ed_text || !g_ed_path[0]) return 0;
    n = GetWindowTextLengthA(g_ed_text);
    if (n < 0) n = 0;
    if ((unsigned)n > EDIT_CAP) n = (int)EDIT_CAP;
    buf = (char *)malloc((size_t)n + 1u);
    if (!buf) {
        MessageBoxA(owner, "Out of memory.", "Win32Forth EDIT",
                    MB_OK | MB_ICONERROR);
        return 0;
    }
    GetWindowTextA(g_ed_text, buf, n + 1);
    h = CreateFileA(g_ed_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        free(buf);
        MessageBoxA(owner, "Cannot write that file.", "Win32Forth EDIT",
                    MB_OK | MB_ICONERROR);
        return 0;
    }
    if (n && (!WriteFile(h, buf, (DWORD)n, &wrote, NULL) || wrote != (DWORD)n)) {
        CloseHandle(h);
        free(buf);
        MessageBoxA(owner, "Cannot write that file.", "Win32Forth EDIT",
                    MB_OK | MB_ICONERROR);
        return 0;
    }
    CloseHandle(h);
    free(buf);
    g_ed_dirty = 0;
    snprintf(title, sizeof title, "Win32Forth EDIT %s", g_ed_path);
    SetWindowTextA(owner, title);
    return 1;
}

static void edit_try_close(HWND hwnd) {
    int r;

    if (g_ed_dirty) {
        r = MessageBoxA(hwnd, "Save changes?", "Win32Forth EDIT",
                        MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return;
        if (r == IDYES && !edit_save(hwnd)) return;
    }
    DestroyWindow(hwnd);
}

static LRESULT CALLBACK edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE: {
        int w = (int)(short)LOWORD(lp);
        int h = (int)(short)HIWORD(lp);
        int top;

        if (w < 0) w = 0;
        if (h < 0) h = 0;
        top = h - 36;
        if (top < 0) top = 0;
        if (g_ed_text) MoveWindow(g_ed_text, 0, 0, w, top, TRUE);
        if (g_ed_save) MoveWindow(g_ed_save, 8, top + 4, 80, 28, TRUE);
        if (g_ed_close) MoveWindow(g_ed_close, 96, top + 4, 80, 28, TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == EDIT_SAVE && HIWORD(wp) == BN_CLICKED) {
            edit_save(hwnd);
            return 0;
        }
        if (LOWORD(wp) == EDIT_CLOSE && HIWORD(wp) == BN_CLICKED) {
            edit_try_close(hwnd);
            return 0;
        }
        if (HIWORD(wp) == EN_CHANGE && !g_ed_load) g_ed_dirty = 1;
        return 0;
    case WM_CLOSE:
        edit_try_close(hwnd);
        return 0;
    case WM_DESTROY:
        g_ed_text = NULL;
        g_ed_save = NULL;
        g_ed_close = NULL;
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

static int edit_read(const char *path, char **out) {
    HANDLE h;
    DWORD attr, got = 0;
    LARGE_INTEGER sz;
    uint8_t *raw;
    char *text;
    size_t i, j, n;

    *out = NULL;
    attr = GetFileAttributesA(path);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        host_say("\nEDIT: that is a directory");
        return -1;
    }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        *out = (char *)calloc(1, 1);
        return *out ? 0 : -1;
    }
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 ||
        (unsigned long long)sz.QuadPart > EDIT_CAP) {
        CloseHandle(h);
        host_say("\nEDIT: file is too large");
        return -1;
    }
    n = (size_t)sz.QuadPart;
    raw = (uint8_t *)malloc(n ? n : 1u);
    if (!raw) {
        CloseHandle(h);
        host_say("\nEDIT: out of memory");
        return -1;
    }
    if (n && (!ReadFile(h, raw, (DWORD)n, &got, NULL) || got != (DWORD)n)) {
        free(raw);
        CloseHandle(h);
        host_say("\nEDIT: cannot read that file");
        return -1;
    }
    CloseHandle(h);
    text = (char *)malloc(n * 2u + 1u);
    if (!text) {
        free(raw);
        host_say("\nEDIT: out of memory");
        return -1;
    }
    for (i = 0, j = 0; i < n; i++) {
        if (raw[i] == 0) break;
        if (raw[i] == '\r') {
            text[j++] = '\r';
            text[j++] = '\n';
            if (i + 1 < n && raw[i + 1] == '\n') i++;
        } else if (raw[i] == '\n') {
            text[j++] = '\r';
            text[j++] = '\n';
        } else {
            text[j++] = (char)raw[i];
        }
    }
    text[j] = 0;
    free(raw);
    *out = text;
    return 0;
}

static int edit_open(const char *path) {
    static int registered;
    WNDCLASSA wc;
    HWND hwnd;
    char *text = NULL;
    char title[PATH_N + 40];
    MSG msg;
    HINSTANCE inst;
    RECT rc;

    if (edit_read(path, &text) != 0) return 0;
    inst = GetModuleHandleA(NULL);
    if (!registered) {
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = edit_proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "w32fedit";
        if (!RegisterClassA(&wc) &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            free(text);
            host_say("\nEDIT: cannot open a window");
            return 0;
        }
        registered = 1;
    }
    snprintf(g_ed_path, sizeof g_ed_path, "%s", path);
    snprintf(title, sizeof title, "Win32Forth EDIT %s", path);
    hwnd = CreateWindowExA(0, "w32fedit", title, WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, 900, 700,
                           NULL, NULL, inst, NULL);
    if (!hwnd) {
        free(text);
        host_say("\nEDIT: cannot open a window");
        return 0;
    }
    g_ed_text = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE |
            ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN,
        0, 0, 10, 10, hwnd, (HMENU)1, inst, NULL);
    g_ed_save = CreateWindowA(
        "BUTTON", "Save", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)EDIT_SAVE, inst, NULL);
    g_ed_close = CreateWindowA(
        "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)EDIT_CLOSE, inst, NULL);
    if (!g_ed_text || !g_ed_save || !g_ed_close) {
        DestroyWindow(hwnd);
        free(text);
        host_say("\nEDIT: cannot open a window");
        return 0;
    }
    SendMessageA(g_ed_text, WM_SETFONT,
                 (WPARAM)GetStockObject(ANSI_FIXED_FONT), 0);
    SendMessageA(g_ed_text, EM_SETLIMITTEXT, EDIT_CAP, 0);
    g_ed_load = 1;
    SetWindowTextA(g_ed_text, text ? text : "");
    g_ed_load = 0;
    g_ed_dirty = 0;
    free(text);
    GetClientRect(hwnd, &rc);
    SendMessageA(hwnd, WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    while (IsWindow(hwnd)) {
        if (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) continue;
            if (msg.message == WM_KEYDOWN && msg.wParam == 'S' &&
                (GetKeyState(VK_CONTROL) & 0x8000)) {
                edit_save(hwnd);
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        } else {
            WaitMessage();
        }
    }
    return 0;
}

static int seek_to(HANDLE h, int64_t pos, DWORD method, int64_t *out) {
    LARGE_INTEGER in, got;

    in.QuadPart = pos;
    got.QuadPart = 0;
    if (!SetFilePointerEx(h, in, &got, method)) return -1;
    if (out) *out = got.QuadPart;
    return 0;
}

static uint32_t op_open(uint64_t *sp, int create) {
    uint32_t fam = cell_pop(sp);
    uint32_t len = cell_pop(sp);
    uint32_t addr = cell_pop(sp);
    char path[PATH_N];
    HANDLE h;
    uint32_t id;

    if (copy_forth(addr, len, path, sizeof path) != 0 || path[0] == 0) {
        cell_push(sp, 0);
        return (uint32_t)-1;
    }
    h = CreateFileA(path, fam ? fam : GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    create ? CREATE_ALWAYS : OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        cell_push(sp, 0);
        return (uint32_t)-1;
    }
    id = file_alloc(h);
    cell_push(sp, id);
    return id ? 0 : (uint32_t)-1;
}

static uint32_t op_read_line(uint64_t *sp) {
    uint32_t id = cell_pop(sp);
    uint32_t u1 = cell_pop(sp);
    uint32_t addr = cell_pop(sp);
    HANDLE h = file_handle(id);
    uint32_t n = 0;
    uint32_t flag = 0;
    char ch;
    DWORD got;
    int64_t back;

    if (!h || !in_map(addr, u1)) {
        cell_push(sp, 0);
        cell_push(sp, 0);
        return (uint32_t)-1;
    }
    for (;;) {
        if (!ReadFile(h, &ch, 1, &got, NULL)) {
            cell_push(sp, n);
            cell_push(sp, 0);
            return (uint32_t)-1;
        }
        if (got == 0) {
            flag = n ? (uint32_t)-1 : 0;
            break;
        }
        if (ch == '\n') {
            flag = (uint32_t)-1;
            break;
        }
        if (ch == '\r') {
            if (!ReadFile(h, &ch, 1, &got, NULL)) {
                cell_push(sp, n);
                cell_push(sp, 0);
                return (uint32_t)-1;
            }
            if (got == 1 && ch != '\n') {
                if (seek_to(h, -1, FILE_CURRENT, &back) != 0) {
                    cell_push(sp, n);
                    cell_push(sp, 0);
                    return (uint32_t)-1;
                }
            }
            flag = (uint32_t)-1;
            break;
        }
        if (n >= u1) {
            if (seek_to(h, -1, FILE_CURRENT, &back) != 0) {
                cell_push(sp, n);
                cell_push(sp, 0);
                return (uint32_t)-1;
            }
            flag = (uint32_t)-1;
            break;
        }
        g_rw[addr + n] = (uint8_t)ch;
        n++;
    }
    cell_push(sp, n);
    cell_push(sp, flag);
    return 0;
}

/* ( args... sel -- result ). x0 is the absolute data-stack pointer.
 * The selector was TOS and is not on that stack. The new stack pointer
 * is written at origin 0x1E0 and the new TOS at 0x1E8. */
static void host_dispatch(uint64_t sp, uint32_t sel) {
    uint32_t a, u, a2, u2, id, lo, hi, x, tos;
    char path[PATH_N], path2[PATH_N];
    HANDLE h;
    DWORD got, attr;
    int64_t pos;
    char crlf[2];

    if (!g_rw) return;
    tos = (uint32_t)-1;
    switch (sel) {
    case OP_GETCWD:
        op_getcwd(cell_pop(&sp));
        tos = 0;
        break;
    case OP_CHDIR:
        a = cell_pop(&sp);
        tos = 0;
        if (copy_z(a, path, sizeof path) == 0 && path[0] &&
            SetCurrentDirectoryA(path))
            tos = (uint32_t)-1;
        break;
    case OP_DIR:
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        op_dir(a, u);
        tos = 0;
        break;
    case OP_EDIT:
        a = cell_pop(&sp);
        tos = 0;
        if (copy_z(a, path, sizeof path) != 0 || path[0] == 0)
            host_say("\nEDIT needs a filename");
        else
            edit_open(path);
        break;
    case OP_OPEN:
        tos = op_open(&sp, 0);
        break;
    case OP_CREATE:
        tos = op_open(&sp, 1);
        break;
    case OP_CLOSE:
        id = cell_pop(&sp);
        h = file_handle(id);
        tos = (uint32_t)-1;
        if (h) {
            g_file[id] = NULL;
            tos = CloseHandle(h) ? 0 : (uint32_t)-1;
        }
        break;
    case OP_READ:
        id = cell_pop(&sp);
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        h = file_handle(id);
        got = 0;
        if (!h || !in_map(a, u) ||
            (u && !ReadFile(h, g_rw + a, u, &got, NULL))) {
            cell_push(&sp, 0);
            tos = (uint32_t)-1;
        } else {
            cell_push(&sp, got);
            tos = 0;
        }
        break;
    case OP_WRITE:
        id = cell_pop(&sp);
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        h = file_handle(id);
        got = 0;
        if (!h || (u && !in_map(a, u)) ||
            (u && (!WriteFile(h, g_rw + a, u, &got, NULL) || got != u)))
            tos = (uint32_t)-1;
        else
            tos = 0;
        break;
    case OP_DELETE:
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        if (copy_forth(a, u, path, sizeof path) != 0 || path[0] == 0 ||
            !DeleteFileA(path))
            tos = (uint32_t)-1;
        else
            tos = 0;
        break;
    case OP_RENAME:
        u2 = cell_pop(&sp);
        a2 = cell_pop(&sp);
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        if (copy_forth(a, u, path, sizeof path) != 0 ||
            copy_forth(a2, u2, path2, sizeof path2) != 0 ||
            !MoveFileA(path, path2))
            tos = (uint32_t)-1;
        else
            tos = 0;
        break;
    case OP_FPOS:
        id = cell_pop(&sp);
        h = file_handle(id);
        pos = 0;
        if (!h || seek_to(h, 0, FILE_CURRENT, &pos) != 0) {
            cell_push(&sp, 0);
            cell_push(&sp, 0);
            tos = (uint32_t)-1;
        } else {
            cell_push(&sp, (uint32_t)pos);
            cell_push(&sp, (uint32_t)((uint64_t)pos >> 32));
            tos = 0;
        }
        break;
    case OP_REPOS:
        id = cell_pop(&sp);
        hi = cell_pop(&sp);
        lo = cell_pop(&sp);
        h = file_handle(id);
        pos = ((int64_t)(uint64_t)hi << 32) | lo;
        tos = (!h || seek_to(h, pos, FILE_BEGIN, NULL) != 0) ?
              (uint32_t)-1 : 0;
        break;
    case OP_FSIZE:
        id = cell_pop(&sp);
        h = file_handle(id);
        {
            LARGE_INTEGER sz;
            sz.QuadPart = 0;
            if (!h || !GetFileSizeEx(h, &sz)) {
                cell_push(&sp, 0);
                cell_push(&sp, 0);
                tos = (uint32_t)-1;
            } else {
                cell_push(&sp, (uint32_t)sz.QuadPart);
                cell_push(&sp, (uint32_t)((uint64_t)sz.QuadPart >> 32));
                tos = 0;
            }
        }
        break;
    case OP_STATUS:
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        x = 0;
        tos = (uint32_t)-1;
        if (copy_forth(a, u, path, sizeof path) == 0 && path[0]) {
            attr = GetFileAttributesA(path);
            if (attr != INVALID_FILE_ATTRIBUTES) {
                x = attr;
                tos = 0;
            }
        }
        cell_push(&sp, x);
        break;
    case OP_FLUSH:
        h = file_handle(cell_pop(&sp));
        tos = (h && FlushFileBuffers(h)) ? 0 : (uint32_t)-1;
        break;
    case OP_RESIZE:
        id = cell_pop(&sp);
        hi = cell_pop(&sp);
        lo = cell_pop(&sp);
        h = file_handle(id);
        pos = ((int64_t)(uint64_t)hi << 32) | lo;
        tos = (!h || seek_to(h, pos, FILE_BEGIN, NULL) != 0 ||
               !SetEndOfFile(h)) ? (uint32_t)-1 : 0;
        break;
    case OP_APPEND:
        h = file_handle(cell_pop(&sp));
        tos = (!h || seek_to(h, 0, FILE_END, NULL) != 0) ?
              (uint32_t)-1 : 0;
        break;
    case OP_RLINE:
        tos = op_read_line(&sp);
        break;
    case OP_WLINE:
        id = cell_pop(&sp);
        u = cell_pop(&sp);
        a = cell_pop(&sp);
        h = file_handle(id);
        got = 0;
        crlf[0] = '\r';
        crlf[1] = '\n';
        if (!h || (u && !in_map(a, u)) ||
            (u && (!WriteFile(h, g_rw + a, u, &got, NULL) || got != u)) ||
            !WriteFile(h, crlf, 2, &got, NULL) || got != 2)
            tos = (uint32_t)-1;
        else
            tos = 0;
        break;
    default:
        tos = (uint32_t)-1;
        break;
    }
    host_done(sp, tos);
}

#ifdef _M_X64
/* ml64 calls these. Non-static so the names stay undecorated.
 * The ARM64 build keeps calling the static functions directly. */
void w32f_c_emit(int c) { img_emit(c); }
int w32f_c_key(void) { return img_key(); }
int w32f_c_keyq(void) { return img_keyq(); }
int w32f_c_open(const char *path) { return img_open_inc(path); }
int w32f_c_refill(void) { return img_refill(); }
void w32f_c_close(void) { img_close_inc(); }
int w32f_c_save2(uint32_t haddr, uint32_t hlen, uint32_t daddr,
                 uint32_t dlen, const char *path) {
    return host_save2(haddr, hlen, daddr, dlen, path);
}
int w32f_c_appsave(const char *path) { return host_appsave(path); }
void w32f_c_dispatch(uint64_t sp, uint32_t sel) { host_dispatch(sp, sel); }
#endif

static void plant_stub(void) {
#ifdef _M_X64
    /* mov rax, imm64 / jmp rax. The first cell is nonzero, so files-win
     * loads. The jmp is not a call. The stub ends with NEXT. */
    uint8_t stub[12];
    uint64_t target = (uint64_t)(uintptr_t)w32f_host_stub;
    void *fn = (void *)(uintptr_t)w32f_c_dispatch;

    stub[0] = 0x48;
    stub[1] = 0xB8;
    memcpy(stub + 2, &target, 8);
    stub[10] = 0xFF;
    stub[11] = 0xE0;
    memcpy(g_rw + HOST_STUB, stub, sizeof stub);
    memcpy(g_rw + HOST_FN, &fn, sizeof fn);
#else
    void *fn = (void *)(uintptr_t)host_dispatch;

    memcpy(g_rw + HOST_STUB, host_stub_insns, sizeof host_stub_insns);
    memcpy(g_rw + HOST_FN, &fn, sizeof fn);
#endif
}

static void plant_ptr(unsigned off, void *fn) {
    memcpy(g_rw + off, &fn, sizeof fn);
}

static void plant_hosts(void) {
    plant_stub();
#ifdef _M_X64
    plant_ptr(HOST_EMIT, (void *)(uintptr_t)w32f_tramp_emit);
    plant_ptr(HOST_KEY, (void *)(uintptr_t)w32f_tramp_key);
    plant_ptr(HOST_KEYQ, (void *)(uintptr_t)w32f_tramp_keyq);
    plant_ptr(HOST_RETC, (void *)(uintptr_t)w32f_img_retc);
    plant_ptr(HOST_INCLUDED, (void *)(uintptr_t)w32f_tramp_open);
    plant_ptr(HOST_REFILL, (void *)(uintptr_t)w32f_tramp_refill);
    plant_ptr(HOST_CLOSE, (void *)(uintptr_t)w32f_tramp_close);
    plant_ptr(HOST_SAVE2, (void *)(uintptr_t)w32f_tramp_save2);
    plant_ptr(HOST_APPSAVE, (void *)(uintptr_t)w32f_tramp_appsave);
#else
    plant_ptr(HOST_EMIT, (void *)(uintptr_t)img_emit);
    plant_ptr(HOST_KEY, (void *)(uintptr_t)img_key);
    plant_ptr(HOST_KEYQ, (void *)(uintptr_t)img_keyq);
    plant_ptr(HOST_RETC, (void *)(uintptr_t)w32f_img_retc);
    plant_ptr(HOST_INCLUDED, (void *)(uintptr_t)img_open_inc);
    plant_ptr(HOST_REFILL, (void *)(uintptr_t)img_refill);
    plant_ptr(HOST_CLOSE, (void *)(uintptr_t)img_close_inc);
    plant_ptr(HOST_SAVE2, (void *)(uintptr_t)host_save2);
    plant_ptr(HOST_APPSAVE, (void *)(uintptr_t)host_appsave);
#endif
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
#ifdef _M_X64
    fprintf(stderr, "  r15=%I64x r14=%I64x entry=%I64x cfa=%I64x br=%I64x\n",
#else
    fprintf(stderr, "  x25=%I64x x27=%I64x entry=%I64x cfa=%I64x br=%I64x\n",
#endif
            (unsigned long long)w32f_enter_dbg[0],
            (unsigned long long)w32f_enter_dbg[1],
            (unsigned long long)w32f_enter_dbg[2],
            (unsigned long long)w32f_enter_dbg[3],
            (unsigned long long)w32f_enter_dbg[4]);
    p = (uint8_t *)pc;
#ifdef _M_X64
    {
        int i;
        CONTEXT *cx = ep->ContextRecord;
        if (cx) {
            fprintf(stderr,
                    "  rax=%I64x rcx=%I64x rdx=%I64x rbx=%I64x\n"
                    "  rsi=%I64x rdi=%I64x rbp=%I64x rsp=%I64x\n"
                    "  r12=%I64x r13=%I64x rip=%I64x\n",
                    (unsigned long long)cx->Rax, (unsigned long long)cx->Rcx,
                    (unsigned long long)cx->Rdx, (unsigned long long)cx->Rbx,
                    (unsigned long long)cx->Rsi, (unsigned long long)cx->Rdi,
                    (unsigned long long)cx->Rbp, (unsigned long long)cx->Rsp,
                    (unsigned long long)cx->R12, (unsigned long long)cx->R13,
                    (unsigned long long)cx->Rip);
            if (g_rw) {
                uint32_t cell;
                int k;
                uintptr_t rsp = (uintptr_t)cx->Rdi;
                uintptr_t base = (uintptr_t)g_rw;
                fprintf(stderr, "  hostsp=%I64x\n",
                        (unsigned long long)*(uint64_t *)(g_rw + HOST_SP));
                for (k = 0; k < 6; k++) {
                    if (rsp + (unsigned)k * 4u < base ||
                        rsp + (unsigned)k * 4u + 4u > base + MAP_SIZE)
                        break;
                    memcpy(&cell, (void *)(rsp + (unsigned)k * 4u), 4);
                    fprintf(stderr, "  rs%d=%u\n", k, cell);
                }
            }
        }
        if (g_rx && p >= g_rx && p + 16 <= g_rx + MAP_SIZE) {
            fprintf(stderr, "  rx off=%I64u bytes=",
                    (unsigned long long)(p - g_rx));
            for (i = 0; i < 16; i++) fprintf(stderr, "%02x", p[i]);
            fprintf(stderr, "\n");
        } else if (g_rw && p >= g_rw && p + 16 <= g_rw + MAP_SIZE) {
            fprintf(stderr, "  rw off=%I64u bytes=",
                    (unsigned long long)(p - g_rw));
            for (i = 0; i < 16; i++) fprintf(stderr, "%02x", p[i]);
            fprintf(stderr, "\n");
        }
    }
#else
    if (g_rx && p >= g_rx && p + 4 <= g_rx + MAP_SIZE) {
        fprintf(stderr, "  rx off=%I64u insn=%08x\n",
                (unsigned long long)(p - g_rx), rd32(p));
    } else if (g_rw && p >= g_rw && p + 4 <= g_rw + MAP_SIZE) {
        fprintf(stderr, "  rw off=%I64u insn=%08x\n",
                (unsigned long long)(p - g_rw), rd32(p));
    }
#endif
    fflush(stderr);
    ExitProcess(1);
    return EXCEPTION_EXECUTE_HANDLER;
}

static int boot_bytes(uint8_t *file, size_t flen) {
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
    if (aactual == 0 || (size_t)aactual > flen) aactual = (uint32_t)flen;
    if (sactual && (size_t)aactual + (size_t)sactual > flen) {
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
    uint8_t *file = NULL;
    size_t flen = 0, off = 0;
    int rc, rd;

    rd = read_whole(path, &file, &flen);
    if (rd != 0) {
        fprintf(stderr, rd == -2 ? "w32fwin: %s is too large\n"
                                 : "w32fwin: cannot open %s\n",
                path);
        return -1;
    }
    if (pe_payload_off(file, flen, &off) == 0 && image_at(file, flen, off))
        rc = boot_bytes(file + off, flen - off);
    else if (flen > MAP_SIZE) {
        fprintf(stderr, "w32fwin: %s is not a tkernel image\n", path);
        rc = -1;
    } else {
        rc = boot_bytes(file, flen);
    }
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
    char *slash;

    if (exe_module(out, n) != 0) return;
    slash = strrchr(out, '\\');
    if (!slash) slash = strrchr(out, '/');
    if (slash) *slash = 0;
    else out[0] = 0;
}

/* Path of this program when it carries an APPSAVE dictionary. */
static int self_embedded(char *out, size_t n) {
    char self[PATH_N];
    uint8_t *file = NULL;
    size_t flen = 0, off = 0;

    if (exe_module(self, sizeof self) != 0) return -1;
    if (read_whole(self, &file, &flen) != 0) return -1;
    if (pe_payload_off(file, flen, &off) != 0 || !image_at(file, flen, off)) {
        free(file);
        return -1;
    }
    free(file);
    if (strlen(self) + 1 > n) return -1;
    memcpy(out, self, strlen(self) + 1);
    return 0;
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
    const char *suf = "\\build\\" W32F_IMAGE_NAME;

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
    if (self_embedded(out, n) == 0) return 0;
    env = getenv("W32F_IMAGE");
    if (env && env[0]) {
        if (!file_exists(env)) {
            fprintf(stderr, "w32fwin: cannot open %s\n", env);
            return -1;
        }
        snprintf(out, n, "%s", env);
        return 0;
    }
    if (file_exists("build\\" W32F_IMAGE_NAME)) {
        snprintf(out, n, "build\\" W32F_IMAGE_NAME);
        g_auto_chdir = 1;
        return 0;
    }
    if (file_exists("..\\Win32ForthZ\\build\\" W32F_IMAGE_NAME)) {
        snprintf(out, n, "..\\Win32ForthZ\\build\\" W32F_IMAGE_NAME);
        g_auto_chdir = 1;
        return 0;
    }
    exe_dir(dir, sizeof dir);
    if (dir[0]) {
        snprintf(candidate, sizeof candidate,
                 "%s\\..\\..\\Win32ForthZ\\build\\" W32F_IMAGE_NAME, dir);
        if (file_exists(candidate)) {
            snprintf(out, n, "%s", candidate);
            g_auto_chdir = 1;
            return 0;
        }
    }
    fprintf(stderr, "w32fwin: no %s. Pass the image path, or set W32F_IMAGE.\n",
            W32F_IMAGE_NAME);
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
    SetConsoleTitleA(W32F_BANNER);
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
            "Boots a Win32ForthZ tkernel image. With no image, a program\n"
            "written by APPSAVE boots the dictionary stored in itself.\n"
            "Otherwise the search is build\\" W32F_IMAGE_NAME ", then\n"
            "..\\Win32ForthZ\\build\\" W32F_IMAGE_NAME ", then the image beside this\n"
            "project. W32F_IMAGE is used when this program has no stored\n"
            "dictionary.\n"
            "\n"
            "With no --eval, COLD runs. AUTOLOAD includes\n"
            "Win32ForthZ/Resources/AutoLoad/autoload.fth from the Win32ForthZ\n"
            "git root when the image is not a turnkey snapshot. --eval runs\n"
            "one line and does not AUTOLOAD.\n");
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
    if (!eval)
        fputs(W32F_BANNER "\n", stdout);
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
