# Win32ForthWin

https://github.com/Win32Forth/Win32ForthWin

Windows 11 host for the Win32ForthZ kernel. Public domain. 32-bit
Forth cells (CELL=4) inside a 64-bit process. There are two programs:
`build\w32fwin.exe` (ARM64) and `build\w32fwin-x64.exe` (x64, PE machine
`0x8664`). On this ARM64 guest, `PROCESSOR_ARCHITECTURE` is `ARM64` and
Windows runs the x64 program under emulation.

The Forth is not in this tree. `tkernel.fth`, the metacompiler, and the
library stay in Win32ForthZ. This project is the loader and a first
console. It maps the kernel image, plants the host callbacks, and enters
the image.

This source was written on the Mac. It has since been built and run on
the Windows 11 ARM64 guest.

`build.bat` produced `build\w32fwin.exe`. The image was
`Win32ForthZ\build\tkernel.img`. The banner was `dual`, `entry=24232`,
`cfa=4096`, `SP0=4186112`, `RP0=4190208`. `--eval "2 3 + . CR"` printed
`5` and exited 0. Interactive COLD from the Win32ForthZ git root printed
`files-win loaded` and `extend-mac loaded`.

`build-x64.bat` produced `build\w32fwin-x64.exe`. The image was
`Win32ForthZ\build\tkernel-x64.img`. That file does not replace
`tkernel.img`. The banner was `dual`, `entry=62396`, `cfa=4096`,
`SP0=4186112`, `RP0=4190208`, `eval=61452`. The same eval printed `5`
and exited 0. Interactive COLD printed `files-win loaded` and
`extend-mac loaded`. INCLUDE, WORDS, SEE, `ENVIRONMENT?`, DIR, CHDIR,
and APPSAVE were run on that image. A program saved from it boots with
the x64 exe and skips AUTOLOAD.

This host is **0.7.0** (build 6), the same marketing version as
Win32ForthZ. Interactive COLD prints a host line before the kernel
banner. `--eval` does not print it.

```
=== Win32ForthWin 0.7.0 === Dec 17, 2026 07:27 AM ===
=== Win32ForthWin 0.7.0 x64 === Dec 17, 2026 07:27 AM ===
```

The window title is that same line. Per-user installers are
`dist\Win32ForthWin-0.7.0-arm64.exe` and
`dist\Win32ForthWin-0.7.0-x64.exe`. There is no new Mac disk image.

## What this is

- `host/win_load.c` loads the image and is the console. One file builds
  both programs. `_M_X64` selects the x64 image name and the trampolines.
- `host/win_enter.asm` is the ARM64 enter/return stub. The registers match
  Win32ForthZ `Kernel/tkernel_enter.s`: x25 writable origin, x27 executable
  origin, x20 TOS, x19 IP, x21 W, x22 data stack, x23 return stack.
- `host/win_enter_x64.asm` is the x64 stub. r15 is the writable origin,
  r14 the executable origin, rbx TOS, r13 IP, r12 W, rsi the data stack,
  and rdi the return stack.
- `build.bat` assembles and links `build\w32fwin.exe` with the ARM64
  Build Tools. The vcvarsall path is the one EditForthWin uses.
- `build-x64.bat` assembles with `ml64` and links `build\w32fwin-x64.exe`.
  It calls `vcvarsall arm64_x64`, the ARM64-hosted tools that emit x64.

COLD is the interactive console. EMIT, KEY, INCLUDE, REFILL, and SAVE2
call back into this host. APPSAVE copies the running program and appends
the dictionary, so the file Windows launches is one console executable.
A name that does not end in `.exe` gets that suffix. The snapshot has
turnkey set, so the saved program does not AUTOLOAD again. It still
refuses to replace the program that is running.

## What this is not

- Not a copy of `tkernel.fth`. Do not fork the kernel into this tree.
- Not the original WinEd sources. `wined.F` is 32-bit Win32 `Call`.
  `EDIT filename` opens a window in this host instead.
- Not EditForth's translator. `GrokTools\arm64_to_ml64.py` reads EditForth
  armasm. It was not run on `tkernel.fth`. The x64 CODE bytes come from
  `Win32ForthZ\Kernel\asmx64.fth` during the metacompile.

## Build

On a Windows 11 ARM64 machine, from this directory:

```
build.bat
```

That runs `armasm64` and `cl /std:c11`, then links with `/GUARD:NO`.
Control Flow Guard has to stay off. The image's NEXT is an indirect
branch into the mapped dictionary, and those addresses are not CFG
call targets.

If `armasm64` is not on PATH, `build.bat` calls:

```
C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat arm64
```

Edit that line if your Visual Studio install is somewhere else. The
toolset for `build.bat` has to be ARM64, not x64.

The x64 program, from this same directory:

```
build-x64.bat
```

That runs `ml64` and `cl`, then links with `/GUARD:NO`. On this ARM64
guest the batch calls `vcvarsall.bat arm64_x64`. `vcvarsall x64` is the
wrong toolset here: it asks for an x64-hosted compiler. The exe is still
a 64-bit x64 PE, machine `0x8664`.

`Install\build-installers.bat` reads those two programs, the matching
kernel image, and `Win32ForthZ\Resources`. It writes the two installers
with Inno Setup 6. Each one is per user. It does not ask for an
administrator password. The program lands in
`%LOCALAPPDATA%\Programs\Win32Forth-ARM64` or
`%LOCALAPPDATA%\Programs\Win32Forth-x64`, with the exe, `build\` image,
and `Win32ForthZ\Resources` so COLD can load the library. A Start menu
shortcut sets that folder as the working directory. The desktop icon
task is offered and left unchecked. Uninstall removes that folder.

## Run

Build the image on the Mac first (`make test-img` in Win32ForthZ). Copy
both trees onto the Windows machine as siblings, or use the image path
you already have.

Interactive console, from the Win32ForthZ git root (the directory that
contains `build\` and the inner `Win32ForthZ\` sources):

```
..\Win32ForthWin\build\w32fwin.exe build\tkernel.img
```

The x64 console uses the other image. From the same git root:

```
..\Win32ForthWin\build\w32fwin-x64.exe build\tkernel-x64.img
```

COLD prints `Win32ForthZ tkernel` and includes
`Win32ForthZ/Resources/AutoLoad/autoload.fth`. That path is relative to
the Win32ForthZ git root. If the file is missing, Forth prints the name
and `?`, then still reaches `ok`.

With no image argument, a program written by APPSAVE boots the dictionary
stored after its own PE. A development exe has no stored dictionary, so
it looks for `build\tkernel.img` (ARM64) or `build\tkernel-x64.img` (x64),
then `..\Win32ForthZ\build\` of that same name, then the same image
relative to the exe. When it finds one of those itself, it sets the
current directory to that Win32ForthZ repo so AUTOLOAD can see the
library. `W32F_IMAGE` is used only when the running program has no
stored dictionary. An image argument does not change the directory, and
it wins over the stored dictionary. An argument that is itself an
APPSAVE program boots the dictionary inside that file. Do not boot
`tkernel-x64.img` with `w32fwin.exe`, or `tkernel.img` with
`w32fwin-x64.exe`.

One line, and then exit. This does not enter COLD and does not AUTOLOAD.
`5` and a space is the kernel smoke test:

```
w32fwin.exe build\tkernel.img --eval "2 3 + . CR"
w32fwin-x64.exe build\tkernel-x64.img --eval "2 3 + . CR"
```

The stderr banner prints `entry=` and `cfa=`. Those should match the
Mac loader's banner for the same file. `SP0` is 4186112 and `RP0` is
4190208 for this 4 MB map. `dual` means two views of one mapping.
`rwx` means the executable-and-writable fallback. A fault prints the
exception code, the PC, and the enter registers, then exits.

## Host slots

The loader writes these after the image bytes are copied. They are
64-bit pointers, not Forth cells.

| Offset | Slot | Role |
| --- | --- | --- |
| 0x80 | HOST_EMIT | one byte, argument in w0 |
| 0x88 | HOST_KEY | returns the byte in w0 |
| 0x90 | HOST_KEYQ | -1 if a key is waiting, else 0 |
| 0x98 | HOST_RETC | BYE branches here and C returns |
| 0xA0 | HOST_INCLUDED | path in x0, -1 or 0 |
| 0xA8 | HOST_SAVE2 | haddr, hlen, daddr, dlen, path |
| 0xB0 | HOST_REFILL | -1 or 0 |
| 0xB8 | HOST_CLOSE | pop the include file |
| 0xE0 | HOST_APPSAVE | path in x0, writes a console executable |
| 0xE8 | console x, y, cols, rows | four Forth cells |
| 0x190 | `(HOST)` stub | code planted before COLD |
| 0x1D8 | dispatcher | 64-bit pointer, argument is the data stack |

CODE in the image does `BLR` to those pointers. On ARM64 that is a
direct call with the Windows ARM64 convention: the first argument is
x0, and x19–x28 stay live across the call. On x64 the slots point at
trampolines in `win_enter_x64.asm`. A trampoline moves the ARM argument
registers into rcx, rdx, r8, r9, and the stack, allocates shadow space,
calls the C function, and returns the result in rax. The `(HOST)` stub
at 0x190 is 64 bytes on ARM64. On x64 it is 12 bytes, `mov rax, imm64`
/ `jmp rax`, into `w32f_host_stub`. The first cell is nonzero on both,
which is what makes `files-win.fth` load.

## Image map

Writable view and executable view are two `MapViewOfFile` mappings of
one `PAGE_EXECUTE_READWRITE` section. If that cannot be created, the
loader allocates one read/write/execute region and uses it for both
x25 and x27. Either way the offsets in the image are the same numbers.

## Directory, files, and EDIT

`extend-mac.fth` includes `files-win.fth` only when origin `$190` is
nonzero. The Windows loader plants a `(HOST)` stub there, and
the dispatcher pointer at `$1D8`, before COLD and before `--eval`.
The new stack pointer and TOS come back through `$1E0` and `$1E8`.
The Mac loader leaves `$190` at 0, so the Mac dictionary is unchanged.
`ANSFILE.F`, `REGISTRY.F`, `Utils.f`, and `wined.F` are not loaded.
The words below are the same names, implemented in this host.

`CHDIR` and `CD` take an optional directory and print
`Current directory:`. `DIR` takes an optional name. An empty name is
`*.*`. A name that is a directory lists that directory. `EDIT name`
opens a window on that file. Save writes it. Close asks when the text
has changed. A missing file starts empty and Save creates it.

`OPEN-FILE`, `CREATE-FILE`, `CLOSE-FILE`, `READ-FILE`, `WRITE-FILE`,
`READ-LINE`, `WRITE-LINE`, `FILE-POSITION`, `REPOSITION-FILE`,
`FILE-SIZE`, `FILE-STATUS`, `FLUSH-FILE`, `RESIZE-FILE`,
`DELETE-FILE`, `RENAME-FILE`, and `FILE-APPEND` use small integer
file ids. `R/O`, `W/O`, `R/W`, and `BIN` match the old names. A
Windows handle is never a file id. `DIR` passes the pocket address
and the count. `PLACE` updates that count and does not write a new
null, so the host copies only those bytes.

A program saved before these words existed does not contain them.
COLD the development exe and `APPSAVE` again to keep them. The saved
program still receives a fresh stub on each boot.
