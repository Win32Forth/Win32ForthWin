# Remaining work for Win32ForthWin

Handoff for a session on the Windows 11 virtual machine. The Documents
folder is shared, so both project trees are already on disk. This file
is the work list. The Mac session that wrote the first Windows host did
not compile it and did not run it.

Public domain. Forth cells are 4 bytes. The process is 64-bit on both
ARM64 and x64.

## Where the files are

On the Mac the trees are siblings:

```
/Users/thomaszimmer/Documents/XCodeProjects/Win32ForthZ
/Users/thomaszimmer/Documents/XCodeProjects/Win32ForthWin
```

On the VM, find those two folders under the shared Documents directory.
Parallels often shows that share as `\\Mac\Home\Documents\XCodeProjects`
or as a mapped drive. Do not assume `C:\Users\...\Documents`. Search for
`Win32ForthWin\build.bat` and `Win32ForthZ\build\tkernel.img`.

Win32ForthZ is the git repo. Its git root is the folder that contains
`Makefile`, `build\`, and the inner `Win32ForthZ\` sources. The
image-header address names (`&ORIGIN`, `&APP-ACTUAL`,
`&SYS-SEPARATION`, and the vector cells) are committed in `0b3a93e`.
Do not revert them. Version 0.7.0 (build 6) is the x64 Windows console.
0.6.1 (build 5) is the Windows directory, file, and EDIT words. Do not
commit either tree unless asked.

Win32ForthWin is its own git repo, https://github.com/Win32Forth/Win32ForthWin.
A git directory also exists on the parent `XCodeProjects` folder. Do not
`git add` from that parent.

There is a second copy of some projects under a lowercase `documents`
path. It has no Makefile. Use the capital `Documents` tree.

## What is already done

The Forth is Win32ForthZ. It is a 32-bit ITC kernel, meta-compiled to
`Win32ForthZ\build\tkernel.img`. The Mac app loads that image. Colon
words, headers, wordlists, classes, SEE, WORDS, and ENVIRONMENT are in
the image and in the library sources. They are not copied into
Win32ForthWin.

Win32ForthWin is only the Windows host:

| File | Role |
| --- | --- |
| `host\win_load.c` | Map the image, plant host callbacks, console, INCLUDE, APPSAVE |
| `host\win_enter.asm` | ARM64 enter and return. armasm64 syntax |
| `build.bat` | `vcvarsall arm64`, `armasm64`, `cl /std:c11`, link `/GUARD:NO` |
| `README.md` | Short build and run notes |
| `COPYING` | Public domain |

`build.bat` calls the same Visual Studio path EditForthWin uses:

```
C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat arm64
```

The enter instructions were assembled on the Mac with clang, as a syntax
check of the ARM64 opcodes. `build.bat` has since assembled and linked
them on the Windows 11 ARM64 guest. `build\w32fwin.exe` runs.

## Rules

- Do not fork `tkernel.fth` into Win32ForthWin. One kernel, two hosts.
- Do not edit `tkernel.fth` to make the Windows loader start. Fix the host.
- A Windows-only bug in the shared contract is the exception. Change the
  smallest line, remeta on the Mac or from a booted image, and say so.
- CELL stays 4. Do not build a 32-bit PE. Windows on ARM64 has no useful
  32-bit process for this, and the Mac design is 32-bit offsets inside a
  64-bit process. The x86 version is the same shape: an x64 process.
- Do not FLOAD the original x86 kernel or the Win32 `Call` sources.
  That includes `Fkernel.f`, `wined.F`, `GENERIC.F`, `FLOAT.F`,
  `ANSFILE.F`, `REGISTRY.F`, `Utils.f`, `SCRNCTRL.F`, the 486 assembler
  files, `LINEEDIT.F`, `BLOCK.F`, `Hyper.f`, `dfc.F`, `DBGSRC2.F`,
  `xdebug.f`, `ARGS.F`, `Winlib.f`. Leave them on disk, untrimmed.
- `WORDS.F` is the live WORDS. The kernel definition in `tkernel.fth`
  is commented on purpose. Leave that comment in place.
- Do not change PFIND, the FIND search, or INTERPRET unless a new bug
  forces it. The old 512 leak is fixed. Do not put `DUP>R` / `NIP` back
  into kernel FIND.
- CHDIR, CD, DIR, the ANSI file words, and EDIT are Windows host words
  in `files-win.fth`. Do not FLOAD `ANSFILE.F`, `REGISTRY.F`, `Utils.f`,
  or `wined.F` to get them. Do not start a disassembler unless asked.
- `FLOAT.F` stays out. It is x86 FPU code.
- Kernel `WORDS` stays commented. `?DUP` in high-level library code is
  not available as a general word to reach for. There is a CODE `?DUP`
  in the kernel. Do not add a second one.
- Locals are already correct. The first parsed name is under TOS. Do
  not reverse them.
- Compat `2@` is Win32Forth order, not ANS order: TOS is the low cell
  at `addr`, NOS is the high cell at `addr+4`.
- The Mac version is 0.7.0 build 6. No new DMG unless asked. The
  published disk image is still `Win32ForthZ-0.5.1.dmg`. The Windows
  0.7.0 release is the two per-user installers.
- Git author, if a commit is requested later: `Win32Forth <win32forth@mac.com>`.
- The ARM64 console and the x64 console have both run (v0.7.0). Do not
  start a second kernel.

## Image the host must boot

`Win32ForthZ\build\tkernel.img` is 32976 bytes. Little-endian. Read these
cells from the file. If `tkernel.fth` is meta-compiled again, the sizes
and entry change. Trust the file, not this table.

| Offset | Name | Value in this file |
| --- | --- | --- |
| 0 | ORIGIN | 0 |
| 4 | MAGIC | 26350037 |
| 8 | APP-SIZE | 716800 |
| 12 | APP-ACTUAL | 24300 |
| 16 | SYS-SIZE | 409600 |
| 20 | SYS-ACTUAL | 8676 |
| 24 | SYS-SEPARATION | 786432 |
| 28 | ENTRY | 24232 |
| 0xC0 | xt of (DODOES-GO) | planted by the metacompiler |
| 0xC8 | WARM | planted by the metacompiler |
| 0xD0 | (EVAL-LINE) | 23288 |
| 0xD8 | BYE | 6772 |

The file is dictionary bytes, then head bytes. Copy the first
APP-ACTUAL bytes to origin+0. Copy the next SYS-ACTUAL bytes to
origin+SYS-SEPARATION. Then plant the host pointers. Planting before
the copy would be overwritten. The Mac loader does the same in
`Win32ForthZ\Kernel\tkernel_load.c`.

ENTRY 24232 is the CFA of COLD. The code field at that CFA is 4096
(`0x1000`), which is where CODE starts. `w32fwin` prints `entry=` and
`cfa=` on stderr. For this file those numbers are 24232 and 4096.
`SP0` must print 4186112 and `RP0` 4190208. Those two come from the
loader, not from the file: `MAP_SIZE - 0x2000` and `MAP_SIZE - 0x1000`,
with `MAP_SIZE` = 4 MB.

User variables the console and INCLUDE share:

| Offset | Name |
| --- | --- |
| 0x100 | DP |
| 0x104 | SDP |
| 0x108 | >IN |
| 0x10C | STATE |
| 0x110 | BASE (the image stores 10 here) |
| 0x11C | CURRENT |
| 0x120 | CONTEXT, 16 cells |
| 0x160 | SOURCE-A |
| 0x164 | SOURCE-L |
| 0x168 | DOUBLE? |
| 0x16C | DOUBLE-HI |
| 0x170 | OP |
| 0x174 | VOC-LINK |
| 0x184 | SP0 |
| 0x188 | RP0 |
| 0x18C | LP |
| 0x200 | POCKET |
| 0x320 | TIB, 1024 bytes |
| 0x800 | SCRATCH, one cell |

Forth addresses are offsets from x25. A CFA cell holds a 32-bit offset
from x27. On the Mac, x27 is another virtual address for the same
physical pages. The Windows loader creates that with two views of one
`PAGE_EXECUTE_READWRITE` section. If the section cannot be created, it
falls back to one read/write/execute allocation and sets x25 = x27.
Both are valid. The banner says `dual` or `rwx`.

After the image bytes are copied, call `FlushInstructionCache` on the
executable view before entering. Colon words compiled later are token
lists, not new ARM64 instructions, so that one flush is enough until
someone assembles new CODE at run time.

Empty data stack: DSP = SP0 and TOS = 0. DEPTH is `(SP0 - DSP) / 4`.
It does not add 1 for the register. A DEPTH of 0 with TOS holding a
value is the normal empty stack after a word that ate its inputs.

`NEXT`, from `Kernel\asmarm.fth`, is the whole inner interpreter:

```
LDR  W0 , [X19] , # 4
ADD  X21 , X25 , W0 , UXTW
LDR  W0 , [X21]
ADD  X1 , X27 , W0 , UXTW
BR   X1
```

X19 is IP, X21 is W, X25 is the writable origin, X27 is the executable
origin. Return addresses on the Forth return stack are 32-bit offsets
from x25. A write to a W register zeros the top half of the matching X
register. The Windows enter stub relies on that.

## Host callbacks

The loader writes 64-bit pointers at these offsets after the copy.
They are not Forth cells. CODE in the image does `BLR` to them.

| Offset | C function in win_load.c | ARM64 call |
| --- | --- | --- |
| 0x80 | `img_emit` | w0 = character. No return value. |
| 0x88 | `img_key` | returns the byte in w0. EOF exits the process. |
| 0x90 | `img_keyq` | -1 if a character is waiting, else 0. |
| 0x98 | `w32f_img_retc` | BYE branches here with `BR`, not `BLR`. |
| 0xA0 | `img_open_inc` | x0 = C string. Returns -1 or 0. |
| 0xA8 | `host_save2` | w0 haddr, w1 hlen, w2 daddr, w3 dlen, x4 path. Returns ior. |
| 0xB0 | `img_refill` | returns -1 or 0. |
| 0xB8 | `img_close_inc` | no arguments. |
| 0xE0 | `host_appsave` | x0 = path. Returns ior. Copies this exe and appends the dictionary. |

x19 through x28 are live across every `BLR`. The C compiler preserves
them. EMIT, KEY, REFILL, and CLOSE do not save x30. That is safe because
`NEXT` does not use x30. `(OPEN-INC)`, `SAVE2`, and `(APPSAVE)` copy the
path onto the CPU stack (272 or 1024 bytes) before the `BLR`, because
SCRATCH must stay intact.

Forth true is -1, not 1. `INCLUDED` treats 0 from `(OPEN-INC)` as
failure, prints the name and `?`, and returns.

`w32f_img_retc` is not a C function you can call. It reloads the frame
`w32f_img_enter` saved and returns to `main`. The first enter sees
`w32f_saved_dsp == 0` and loads SP0/RP0. A later enter restores DSP, the
Forth RSP, and TOS. `--eval` uses that second path only if something
entered before it. One `--eval` is a first enter.

`--eval` plants BYE's xt at SCRATCH, points IP at SCRATCH, and enters
`(EVAL-LINE)`. That word runs INTERPRET and UNNESTs to SCRATCH, so BYE
runs and `w32f_img_retc` returns to C. `--eval` does not call COLD and
does not AUTOLOAD. `2 3 + . CR` must work from the kernel alone.

COLD calls WARM, prints `Win32ForthZ tkernel`, includes

```
Win32ForthZ/Resources/AutoLoad/autoload.fth
```

and then runs `(QUIT-LOOP)`. The path is relative to the Win32ForthZ
git root, the directory that contains `build\` and the inner
`Win32ForthZ\` folder. Forward slashes are fine for `fopen` on Windows.
If that file is missing, Forth prints the name and `?`, then still
reaches `ok`.

`autoload.fth` is one line:

```
INCLUDE Win32ForthZ/Resources/Library/extend-mac.fth
```

`extend-mac.fth` includes Compat, Version, Primutil, the class files,
SEE, WORDS, ENVIRON, and the other portable library files. It prints
`extend-mac loaded`. `FLOAT.F` and `LINEEDIT.F` are not in that list.

Passing an image on the command line does not change the current
directory. With no image argument, the loader looks for
`build\tkernel.img`, then `..\Win32ForthZ\build\tkernel.img`, then the
same file relative to the exe. If it finds one of those itself, it sets
the current directory to the folder that contains that `build\`
directory, so AUTOLOAD can see the sources. `W32F_IMAGE` names an image
and does not change the directory.

APPSAVE in the kernel turns `APP-TURNKEY` on, calls `(APPSAVE)`, then
restores the flag in the running image. The file is written while the
flag is on, so booting the saved image skips AUTOLOAD. The Windows host
copies the running exe, without any older overlay, and appends the
dictionary bytes and the head bytes. A name that does not end in `.exe`
gets that suffix. Launching that program with no image argument boots
the appended dictionary. It does not add `.app`.

Link with `/GUARD:NO`. `NEXT` is a raw `BR` into the mapped image.
Control Flow Guard does not know those targets. Do not add `/GUARD:CF`.

x18 is the TEB on Windows ARM64. The kernel does not use x18. Do not
start using it.

## Part 1. Finish the ARM64 Windows console

Do this whole part before Part 2.

### 1. Confirm the VM

```
echo %PROCESSOR_ARCHITECTURE%
```

This work expects `ARM64`. An M5 Mac running Windows 11 in Parallels or
VMware is an ARM64 guest. x64 programs run on that guest under
emulation, which is how Part 2 is tested. If the value is `AMD64`, this
VM cannot execute the ARM64 image. Stop and say so. Do not describe an
ARM64 run that did not happen.

### 2. Confirm the image

From the Win32ForthZ git root, the file is `build\tkernel.img`. If the
share does not contain it, the Mac `build\` directory was not shared.
Do not invent a new kernel. Copy that file, or build it on the Mac with
`make test-img` from the git root and let the share update.

Check the banner values in Part 1 step 4 against the table above.

### 3. Build

```
cd <shared>\XCodeProjects\Win32ForthWin
build.bat
```

The product is `build\w32fwin.exe`.

If `vcvarsall.bat` is not at the path in `build.bat`, change that one
line. The toolset must be ARM64. `vcvarsall x64` produces an exe that
cannot enter this image.

Likely first assembler errors, and what they mean:

- `armasm64` is not recognized. The VS path is wrong, or the prompt is
  not the ARM64 toolset. EditForthWin's `build.bat` on this machine is
  the working example.
- A mnemonic or directive is rejected. `host\win_enter.asm` uses the
  syntax EditForthWin's ARM64 files use: `AREA`, `PROC` / `ENDP`,
  `EXPORT`, `EXTERN`, `adrp` then `add` of the same symbol, `stp` with
  writeback, `;` comments. EQU names are used as immediates (`#V_SP0`,
  `#SCRATCH`). If an immediate EQU fails, substitute the number from
  the EQU and leave the EQU in the comment.
- `cl` cannot find `windows.h`. The toolset did not initialize. Re-run
  `vcvarsall.bat arm64` in that shell.
- The link warns about `/GUARD:NO` or CFG. Keep the flag. A CFG-enabled
  exe that dies on the first `NEXT` is this bug.

### 4. First run

Kernel only, no library. Run from `Win32ForthWin\build` or pass a full
path. Quote the shared path if it contains spaces.

```
w32fwin.exe <Win32ForthZ git root>\build\tkernel.img --eval "2 3 + . CR"
```

Stderr should include:

```
entry=24232 cfa=4096
SP0=4186112 RP0=4190208
```

Stdout should be `5`, a space, and a newline from `CR`. The process
exits 0. There is no `ok` prompt on this path.

Then the interactive console, from the Win32ForthZ git root:

```
cd <Win32ForthZ git root>
<Win32ForthWin>\build\w32fwin.exe build\tkernel.img
```

Expect `Win32ForthZ tkernel`, the library compiling, `extend-mac loaded`,
and `ok`. Type:

```
2 3 + .
WORDS
BYE
```

`WORDS` is the library word: names in columns, 20 characters per field,
a new line when the next name does not fit. One blank line before the
`Displayed N of M` footer is the original behavior. The count is
CONTEXT versus every vocabulary. Do not "fix" that, and do not edit
`WORDS.F`.

### 5. When the first run faults

`w32fwin` installs a vectored handler. A real fault prints the exception
code, the PC, and five numbers: x25, x27, the CFA, the code-field
offset, and the branch target. Then it exits. Read that block before
changing the kernel.

| What you see | What it usually means |
| --- | --- |
| `cannot map the image` or `dual map failed`, then no `rwx` fallback | Dynamic code is blocked. Memory Integrity or a process policy rejected both the section and `PAGE_EXECUTE_READWRITE`. Say which `GetLastError` value came back. Do not turn CFG on to "fix" this. |
| Banner says `rwx` and the first `BR` faults | The fallback allocation is not executable, or the instruction cache was not flushed. `FlushInstructionCache` must see the bytes that were just copied. |
| Banner says `dual`, `cfa=4096`, and the PC is outside both views | Enter used the wrong base. x27 must be the executable view. x25 must be the writable view. |
| `cfa=0` or `ENTRY is 0` | The file is not this image, or the copy put the header in the wrong place. |
| Fault at PC = x27 + 0 | Something executed CFA 0. A zero code field is not `NOOP`. |
| Fault with an unaligned address | A cell `@` or `!` was not 4-byte aligned. ARM64 faults on that. |
| `5` prints and then the process does not return | `--eval` did not reach BYE. SCRATCH must hold BYE's xt (6772 in this file) before enter. IP must be origin+0x800. |
| Immediate `exception` inside `img_emit` | The `BLR` to `HOST_EMIT` used a bad pointer, or the stack was not 16-byte aligned at the call. The enter prologue subtracts 96, which keeps alignment. |
| Double characters when typing | Console echo is still on. `setup_console` is supposed to clear `ENABLE_ECHO_INPUT` and `ENABLE_LINE_INPUT`. ACCEPT echoes by calling EMIT. |
| Enter does nothing until a second Enter, or KEY never returns | `ReadConsoleA` is still in line mode. `ENABLE_LINE_INPUT` must be off before COLD. |
| `Win32ForthZ/Resources/AutoLoad/autoload.fth ?` | The current directory is not the Win32ForthZ git root. An explicit image path does not `chdir`. `cd` to the git root and pass `build\tkernel.img`. |
| Library aborts with `is undefined` | An original high-level file ran a word the kernel does not have. Do not trim the library file. Add the missing word only if the Mac load already has it and the Windows image is stale. |
| `stack underflow` after a normal line | DEPTH or the saved DSP is wrong. Compare `w32f_saved_dsp` with x25+SP0. |

Exit codes from an uncaught Windows fault are the exception code, not
the Mac signal numbers. Do not treat a nonzero exit as proof of the
fault address. Read the stderr block.

### 6. Bring-up after `5` prints

Run these from the interactive console after `extend-mac loaded`. Each
one should leave `ok` and a sane stack. `DEPTH` on an empty stack is 0.

```
: STAR 42 EMIT ; STAR
SEE +
S" MAX-N" ENVIRONMENT?
2 3 + . DEPTH .
```

`ENVIRONMENT?` returns the value and a true flag, with true on top.
`MAX-N` is 2147483647.

Write a two-line file anywhere and `INCLUDE` it. A missing file prints
`?` and does not abort the console. A file that contains an unknown
word prints `<name> is undefined` and aborts that include only.

```
APPSAVE w32f-test.exe
```

Stderr from the host: `wrote` and the full path of `w32f-test.exe`.
Forth also prints `Application w32f-test.exe written`. A name with no
`.exe` suffix is saved as that name plus `.exe`. Quit, then double-click
`w32f-test.exe` or run it with no image argument.

That boot must skip AUTOLOAD because turnkey was on in the snapshot.
It should still print `Win32ForthZ tkernel` and reach `ok`. `STAR` will
not exist unless it was compiled before `APPSAVE`. Delete
`w32f-test.exe` when the check is done, or leave it out of any commit.

Undefined word:

```
NOTAWORD
```

prints `NOTAWORD is undefined` and returns to `ok` with an empty stack.
A stack underflow prints `stack underflow`.

### 7. ARM64 is complete when

- `build.bat` produces `build\w32fwin.exe` with no errors.
- `--eval "2 3 + . CR"` prints `5` and exits 0.
- Interactive COLD from the Win32ForthZ git root prints
  `extend-mac loaded` and accepts a line.
- INCLUDE, WORDS, SEE, ENVIRONMENT?, and APPSAVE behave as above.
- A planted fault still prints the PC and the five enter numbers.
- `README.md` is updated to say the exe was built and run, and to record
  the `entry=` value of the image that ran.

That is the ARM64 Windows version of this host. `DIR`, `CHDIR`, and
`EDIT` are host words. The original WinEd sources are not loaded.

## Part 2. x86 Windows, after Part 1 has run

Part 2 has run on this guest. `PROCESSOR_ARCHITECTURE` was `ARM64`.
`build\w32fwin-x64.exe` is PE machine `0x8664`. The image is
`Win32ForthZ\build\tkernel-x64.img`. `tkernel.img` was not overwritten
(32976 bytes, 2026-12-16 13:37:24). The banner was `dual`,
`entry=62396`, `cfa=4096`, `SP0=4186112`, `RP0=4190208`, `eval=61452`.
`--eval "2 3 + . CR"` printed `5` and exited 0. There was no fault.
COLD printed `extend-mac loaded` and `files-win loaded`. The Part 1
interactive checks passed under emulation, including APPSAVE of an x64
program. `arm64_to_ml64.py` was not run on `tkernel.fth`.

The x86 version is an x64 process with the same 32-bit image layout and
the same `win_load.c` console. It runs under emulation on this ARM64
VM. A second PC is not required.

The ARM64 `tkernel.img` cannot be reused. Its CODE bytes are ARM64.
Part 2 builds a second image, `tkernel-x64.img`, whose colon bodies are
the same ITC lists and whose CODE bytes are x64.

### Do not point the EditForth translator at this kernel

EditForthWin's `GrokTools\arm64_to_ml64.py` reads EditForth armasm
(`AREA`, `PROC`, `INCLUDE`, labels in `Forth\kernel\arm64\*.asm`) and
writes ml64. The generated ml64 is committed under EditForthWin.
Hand-written x64 pieces there are `identity.asm` and `vmregs.asm`.
`vmregs.asm` keeps one memory cell per ARM register, `arm_x0` through
`arm_x30`. Real RSP is the CPU stack. A call into C uses the Windows
x64 ABI.

This kernel's code is not those files. It is infix Forth inside
`CODE` / `LABEL` / `END-CODE` in `tkernel.fth`, assembled by
`Kernel\asmarm.fth`:

```
CODE DROP
        LDR     W20 , [X22] , # 4
        NEXT
        END-CODE
```

Mnemonics come first, operands are comma-separated, immediates use `#`,
local labels are `@@1`, and `NEXT` is a macro. `arm64_to_ml64.py` does
not parse that. Read the script only as a pattern for how EditForth
crosses the C boundary. Do not run it on `tkernel.fth`.

### What has to be translated

Every `LABEL` and `CODE` in `tkernel.fth`. The list starts at `DOCOL`,
`DOVAR`, `DOCON`, `DOVOC`, `DODEFER`, `DODOES`, the local words, the
class runtimes (`DOOBJ`, `DOCLASS`, `M0CFA`, `M1CFA`, `UNNESTM`,
`@(IP)`), and the primitives through `R>DROP`. High-level words are
already machine-independent. The assembler to cover is the addressing
modes those definitions actually use, not all of AArch64. Inventory
them from `tkernel.fth` before writing the emitter. `NEXT` is the one
sequence that must be short and correct.

Recommended shape, because this VM uses seven registers and not all
thirty-one:

| ARM64 | Role | x64 |
| --- | --- | --- |
| x25 | writable origin | r15 |
| x27 | executable origin | r14 |
| x19 | IP | r13 |
| x21 | W | r12 |
| x20 | TOS, low 32 bits | rbx |
| x22 | data stack | rsi |
| x23 | Forth return stack | rdi |
| x0–x17 | temps, dead across a host call | rax, rcx, rdx, r8–r11 |
| x29, x30 | frame and link, not the Forth VM | rbp, and the real return address |

These x64 registers are nonvolatile, so a Windows x64 C function
preserves the VM. Temps are volatile, which matches the ARM64 code:
EMIT does not expect x0 to survive the `BLR`.

`NEXT` in that map:

```
mov     eax, [r13]
add     r13, 4
lea     r12, [r15+rax]
mov     eax, [r12]
lea     r11, [r14+rax]
jmp     r11
```

Loads and stores of Forth cells are 32-bit (`mov eax`, `mov [rsi], eax`).
A 64-bit load of a cell would pull in the next cell. Host slots at
0x80 and above are 64-bit pointers. Those loads are `mov rax, [r15+80h]`.

Keep the image header, the user variables, TIB, SCRATCH, and the ITC
token lists. Only the bytes inside CODE change. CFA cells still hold
offsets from the executable origin.

### Host calls on x64

ARM64 Windows and the CODE agree: the first argument is x0, and there
is no shadow space. x64 Windows does not. The first four integer
arguments are rcx, rdx, r8, r9. The fifth is on the stack. The caller
allocates 32 bytes of shadow space. The stack is 16-byte aligned
immediately before the `call`. The return value is rax. There is no
red zone.

Do not compile `img_emit` as if w0 were rcx. Keep the C functions in
`win_load.c` on the real Windows ABI, and put a few executable
trampolines in the host. The image's `HOST_*` slots point at the
trampolines. Each trampoline moves the virtual x0–x4 arguments into
rcx/rdx/r8/r9/stack, allocates the shadow space, calls the C function,
and puts rax back into the TOS or the x0 slot the CODE expects.

EMIT's ARM sequence is `MOV W0, W20` / `BLR X1` / reload TOS. The
trampoline for emit sees the character in the x0 register (rax, if x0
maps to rax) and calls `img_emit` with that value in rcx.

`(OPEN-INC)`, `SAVE2`, and `(APPSAVE)` already build a C string on the
CPU stack and put the pointer in x0 or x4. The trampoline has to
account for the shadow space those sequences do not allocate. Easiest
fix: the trampoline allocates it, and the CODE is translated to call
the trampoline with the same argument registers the ARM code uses.
Then `tkernel.fth` does not grow a second copy of SAVE2.

`w32f_img_retc` becomes an ml64 label with the same protocol as
`host\win_enter.asm`: save the nonvolatile registers, remember the C
frame, `jmp` to the CFA, and on BYE restore the frame and `ret` 0.
First enter loads SP0 and RP0. SCRATCH still holds BYE's xt for
`--eval`.

### Building the x64 image

The metacompiler already runs on the Mac and, after Part 1, on ARM64
Windows. Add an x64 emitter beside `asmarm.fth` that accepts the same
infix syntax for the instructions the kernel uses, and emits x64 bytes
into the image. A Python translator that reads `CODE` blocks and writes
ml64 is the other workable route. Either way the result is one image
with x64 CODE, not a second Forth.

Name the output `tkernel-x64.img`. Do not overwrite `tkernel.img`.
The ARM64 exe and the x64 exe can share `win_load.c`. Split the enter
stub: `win_enter.asm` for armasm64, `win_enter_x64.asm` for ml64.
`build-x64.bat` calls `vcvarsall arm64_x64` (EditForthWin's
`build-x64.bat` is the pattern). Do not change that to `vcvarsall x64`
on this ARM64 guest. It assembles with `ml64` and links `/GUARD:NO`
`/SUBSYSTEM:CONSOLE`. The exe is x64, and Windows runs it under emulation.

### x64 tests

Same commands as Part 1, with `w32fwin-x64.exe` and `tkernel-x64.img`.

```
w32fwin-x64.exe tkernel-x64.img --eval "2 3 + . CR"
```

Then COLD, `extend-mac loaded`, INCLUDE, WORDS, SEE, ENVIRONMENT?,
APPSAVE, and BYE. The saved image is an x64 image. Boot it with the
x64 exe, not with `w32fwin.exe`.

`entry`, `SP0`, and `RP0` follow the same rules. The CFA of COLD will
differ because the x64 CODE bytes are a different size. Record the
banner. Do not expect 24232.

### x86 is complete when

These passed on 2026-12-16. The banner is in the Part 2 opening.

- ARM64 Part 1 is already done.
- `tkernel-x64.img` is produced without overwriting the ARM64 image.
- `w32fwin-x64.exe` prints `5` for the eval test.
- COLD loads `extend-mac.fth` and the interactive checks in Part 1
  pass under emulation.
- README says both exes were run, and records both banners.
- The EditForth script was not retargeted at `tkernel.fth`.

## Not this handoff

Leave these until both consoles have run.

- WinEd's sources (`wined.F`, `GENERIC.F`) and any word whose body is a
  Win32 `Call`. `EDIT` is a host window. The original sources stay
  untrimmed.
- Portable Utils, FLOAT.F, and an ARM64 or x64 disassembler.
  CHDIR, CD, DIR, and the ANSI file words are in `files-win.fth`.
- The Mac Swift console, code signing, and the `.app` APPSAVE path.
- A new Mac DMG. The Windows GitHub release is 0.7.0. The published
  Mac disk image is still `Win32ForthZ-0.5.1.dmg`.
- Commits. Ask first. Do not commit from the `XCodeProjects` parent.

## Report format

When a step finishes, write down:

- `PROCESSOR_ARCHITECTURE`
- the exe path and whether the banner said `dual` or `rwx`
- `entry`, `cfa`, `SP0`, `RP0`
- the stdout of `--eval "2 3 + . CR"`
- whether `extend-mac loaded` appeared
- any fault block, in full

Do not report a Windows run from a build that did not link, and do not
report an x64 run from the ARM64 image.
