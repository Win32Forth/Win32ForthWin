; Win32ForthWin — enter a meta-compiled x64 tkernel image.
; Public domain.
;
; 32-bit ITC inside an x64 process. CELL is 4.
;   r15  RW origin     r14  RX origin
;   r13  IP            r12  W
;   rbx  TOS (low 32)  rsi  data stack   rdi  return stack
; rbp is Forth X7. Trampolines and the host stub save and restore it.
;
; On entry RSP is 8 mod 16. Eight pushes leave it 8 mod 16 during Forth.
; A Forth call enters a trampoline at 0 mod 16. Each trampoline realigns
; before the Windows call. BYE jumps to w32f_img_retc. It is not a call.
; Link with /GUARD:NO.

        .code

        EXTERN w32f_saved_fp:QWORD
        EXTERN w32f_enter_dbg:QWORD
        EXTERN w32f_saved_dsp:QWORD
        EXTERN w32f_saved_rsp:QWORD
        EXTERN w32f_saved_tos:QWORD
        EXTERN w32f_c_emit:PROC
        EXTERN w32f_c_key:PROC
        EXTERN w32f_c_keyq:PROC
        EXTERN w32f_c_open:PROC
        EXTERN w32f_c_refill:PROC
        EXTERN w32f_c_close:PROC
        EXTERN w32f_c_save2:PROC
        EXTERN w32f_c_appsave:PROC
        EXTERN w32f_c_dispatch:PROC

V_SP0   EQU 184h
V_RP0   EQU 188h
SCRATCH EQU 800h

; rcx = rw, rdx = rx, r8d = cfa, or 0 to load ENTRY at origin+28.
w32f_img_enter PROC
        push    rbp
        push    rbx
        push    rsi
        push    rdi
        push    r12
        push    r13
        push    r14
        push    r15
        mov     QWORD PTR w32f_saved_fp, rsp

        mov     r15, rcx
        mov     r14, rdx
        mov     r11d, r8d
        test    r11d, r11d
        jnz     got_cfa
        mov     r11d, DWORD PTR [r15+28]
got_cfa:
        mov     rax, QWORD PTR w32f_saved_dsp
        test    rax, rax
        jnz     restore_vm
        mov     eax, DWORD PTR [r15+V_SP0]
        lea     rsi, [r15+rax]
        mov     eax, DWORD PTR [r15+V_RP0]
        lea     rdi, [r15+rax]
        xor     ebx, ebx
        jmp     go_cfa
restore_vm:
        mov     rsi, rax
        mov     rdi, QWORD PTR w32f_saved_rsp
        mov     ebx, DWORD PTR w32f_saved_tos
go_cfa:
        lea     r13, [r15+SCRATCH]
        mov     eax, r11d
        lea     r12, [r15+rax]
        mov     eax, DWORD PTR [r12]
        lea     r10, [r14+rax]
        mov     QWORD PTR w32f_enter_dbg, r15
        mov     QWORD PTR [w32f_enter_dbg+8], r14
        mov     QWORD PTR [w32f_enter_dbg+16], r11
        mov     QWORD PTR [w32f_enter_dbg+24], rax
        mov     QWORD PTR [w32f_enter_dbg+32], r10
        jmp     r10
w32f_img_enter ENDP

w32f_img_retc PROC
        mov     QWORD PTR w32f_saved_dsp, rsi
        mov     QWORD PTR w32f_saved_rsp, rdi
        mov     DWORD PTR w32f_saved_tos, ebx
        mov     rsp, QWORD PTR w32f_saved_fp
        pop     r15
        pop     r14
        pop     r13
        pop     r12
        pop     rdi
        pop     rsi
        pop     rbx
        pop     rbp
        xor     eax, eax
        ret
w32f_img_retc ENDP

; Planted at origin 0x190 as mov rax,imm64 / jmp rax.
; rsi is the data stack, ebx is the selector. Ends with NEXT.
w32f_host_stub PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        mov     rcx, rsi
        mov     edx, ebx
        call    w32f_c_dispatch
        mov     rsp, rbp
        pop     rbp
        mov     rsi, QWORD PTR [r15+1E0h]
        mov     ebx, DWORD PTR [r15+1E8h]
        mov     eax, DWORD PTR [r13]
        add     r13, 4
        lea     r12, [r15+rax]
        mov     eax, DWORD PTR [r12]
        lea     r11, [r14+rax]
        jmp     r11
w32f_host_stub ENDP

w32f_tramp_emit PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        mov     ecx, eax
        call    w32f_c_emit
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_emit ENDP

w32f_tramp_key PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        call    w32f_c_key
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_key ENDP

w32f_tramp_keyq PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        call    w32f_c_keyq
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_keyq ENDP

w32f_tramp_open PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        mov     rcx, rax
        call    w32f_c_open
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_open ENDP

w32f_tramp_refill PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        call    w32f_c_refill
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_refill ENDP

w32f_tramp_close PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        call    w32f_c_close
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_close ENDP

; rax, rcx, rdx, r8, r9 = haddr, hlen, daddr, dlen, path.
w32f_tramp_save2 PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 48
        mov     QWORD PTR [rsp+32], r9
        mov     r9, r8
        mov     r8, rdx
        mov     rdx, rcx
        mov     rcx, rax
        call    w32f_c_save2
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_save2 ENDP

w32f_tramp_appsave PROC
        push    rbp
        mov     rbp, rsp
        and     rsp, -16
        sub     rsp, 32
        mov     rcx, rax
        call    w32f_c_appsave
        mov     rsp, rbp
        pop     rbp
        ret
w32f_tramp_appsave ENDP

        END
