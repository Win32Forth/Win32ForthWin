# Win32ForthWin

https://github.com/Win32Forth/Win32ForthWin

Windows 11 ARM64 host for the Win32ForthZ kernel. Public domain. 32-bit
Forth cells (CELL=4) inside a 64-bit process.

The Forth is not in this tree. `tkernel.fth`, the metacompiler, and the
library stay in Win32ForthZ. This project is the loader and a first
console. It maps `tkernel.img`, plants the host callbacks, and enters
the image.

This source was written on the Mac. It has not been compiled here, and
it has not been run on Windows.

## What this is

- `host/win_load.c` loads the image and is the console.
- `host/win_enter.asm` is the ARM64 enter/return stub. The registers match
  Win32ForthZ `Kernel/tkernel_enter.s`: x25 writable origin, x27 executable
  origin, x20 TOS, x19 IP, x21 W, x22 data stack, x23 return stack.
- `build.bat` assembles and links `build\w32fwin.exe` with the ARM64
  Build Tools. The vcvarsall path is the one EditForthWin uses.

COLD is the interactive console. EMIT, KEY, INCLUDE, REFILL, and SAVE2
call back into this host. APPSAVE writes a dictionary image to the name
you give it. That file is another `tkernel.img`, not a `.exe` and not a
Mac `.app`. Boot it with `w32fwin saved.img`. The snapshot has turnkey
set, so it does not AUTOLOAD again.

## What this is not

- Not a copy of `tkernel.fth`. Do not fork the kernel into this tree.
- Not WinEd, and not the Win32 `Call` words.
- Not the x86 host. That waits until this ARM64 console has actually run.
  The translator has to learn this kernel's infix CODE assembler. It is
  not EditForth's `arm64_to_ml64.py`.
- Not a claim that Windows booted the image.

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
toolset has to be ARM64, not x64.

## Run

Build the image on the Mac first (`make test-img` in Win32ForthZ). Copy
both trees onto the Windows machine as siblings, or use the image path
you already have.

Interactive console, from the Win32ForthZ git root (the directory that
contains `build\` and the inner `Win32ForthZ\` sources):

```
..\Win32ForthWin\build\w32fwin.exe build\tkernel.img
```

COLD prints `Win32ForthZ tkernel` and includes
`Win32ForthZ/Resources/AutoLoad/autoload.fth`. That path is relative to
the Win32ForthZ git root. If the file is missing, Forth prints the name
and `?`, then still reaches `ok`.

With no image argument, the loader looks for `build\tkernel.img`, then
`..\Win32ForthZ\build\tkernel.img`, then the same image relative to the
exe. When it finds one of those itself, it sets the current directory
to that Win32ForthZ repo so AUTOLOAD can see the library. `W32F_IMAGE`
names an image and does not change the directory. An image argument
does not change the directory either.

One line, and then exit. This does not enter COLD and does not AUTOLOAD.
`5` and a space is the kernel smoke test:

```
w32fwin.exe build\tkernel.img --eval "2 3 + . CR"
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
| 0xE0 | HOST_APPSAVE | path in x0, writes a dictionary image |
| 0xE8 | console x, y, cols, rows | four Forth cells |

CODE in the image does `BLR` to those pointers with the Windows ARM64
calling convention. x19–x28 stay live across the call. The Mac and
Windows conventions agree on that, and on the argument registers.

## Image map

Writable view and executable view are two `MapViewOfFile` mappings of
one `PAGE_EXECUTE_READWRITE` section. If that cannot be created, the
loader allocates one read/write/execute region and uses it for both
x25 and x27. Either way the offsets in the image are the same numbers.
