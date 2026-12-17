; Win32ForthWin — enter a meta-compiled tkernel image.
; Public domain.
;
; Register contract, same as Win32ForthZ Kernel/tkernel_enter.s:
;   x25  RW origin (dictionary, stacks, TIB, HOST_* pointers)
;   x27  RX origin (same offsets, executable view of those pages)
;   x20  TOS (top of stack lives in the register; DEPTH ignores it)
;   x19  IP, origin-relative cells
;   x21  W
;   x22  data stack
;   x23  return stack
;   x0   rw pointer
;   x1   rx pointer
;   w2   CFA, or 0 to load ENTRY at origin+28 (COLD)
;
; BYE branches to HOST_RETC (origin+0x98), which is w32f_img_retc.
; That restores this frame and returns to the C caller. It is not a
; normal call. Do not call w32f_img_retc from C.
;
; The first enter loads SP0/RP0 and clears TOS. A later enter restores
; DSP/RSP/TOS so one-line (EVAL-LINE) keeps the data stack. IP is
; origin+SCRATCH. The loader plants BYE's xt there so a colon word
; UNNESTs back to C.
;
; NEXT in the image is an indirect BR into the RX view. Link with
; /GUARD:NO. Control Flow Guard rejects those targets.

        AREA |.text|, CODE, READONLY, ALIGN=4

        EXPORT w32f_img_enter
        EXPORT w32f_img_retc

        EXTERN w32f_saved_fp
        EXTERN w32f_enter_dbg
        EXTERN w32f_saved_dsp
        EXTERN w32f_saved_rsp
        EXTERN w32f_saved_tos

V_SP0   EQU 0x184
V_RP0   EQU 0x188
SCRATCH EQU 0x800

        ALIGN 16
w32f_img_enter PROC
        stp     x29, x30, [sp, #-96]!
        stp     x19, x20, [sp, #16]
        stp     x21, x22, [sp, #32]
        stp     x23, x24, [sp, #48]
        stp     x25, x26, [sp, #64]
        stp     x27, x28, [sp, #80]
        mov     x29, sp
        adrp    x3, w32f_saved_fp
        add     x3, x3, w32f_saved_fp
        str     x29, [x3]

        mov     x25, x0
        mov     x27, x1
        mov     w4, w2
        cbnz    w4, got_cfa
        ldr     w4, [x25, #28]
got_cfa
        adrp    x3, w32f_saved_dsp
        add     x3, x3, w32f_saved_dsp
        ldr     x5, [x3]
        cbnz    x5, restore_vm
        ; A write to Wn zeros the top half of Xn. The cells are 32-bit.
        ldr     w3, [x25, #V_SP0]
        add     x22, x25, x3
        ldr     w3, [x25, #V_RP0]
        add     x23, x25, x3
        mov     w20, #0
        b       go_cfa
restore_vm
        mov     x22, x5
        adrp    x3, w32f_saved_rsp
        add     x3, x3, w32f_saved_rsp
        ldr     x23, [x3]
        adrp    x3, w32f_saved_tos
        add     x3, x3, w32f_saved_tos
        ldr     w20, [x3]
go_cfa
        mov     w0, #SCRATCH
        add     x19, x25, x0
        add     x21, x25, x4
        ldr     w0, [x21]
        add     x3, x27, x0
        adrp    x5, w32f_enter_dbg
        add     x5, x5, w32f_enter_dbg
        str     x25, [x5]
        str     x27, [x5, #8]
        str     x4,  [x5, #16]
        str     x0,  [x5, #24]
        str     x3,  [x5, #32]
        br      x3
        ENDP

        ALIGN 16
w32f_img_retc PROC
        adrp    x2, w32f_saved_dsp
        add     x2, x2, w32f_saved_dsp
        str     x22, [x2]
        adrp    x2, w32f_saved_rsp
        add     x2, x2, w32f_saved_rsp
        str     x23, [x2]
        adrp    x2, w32f_saved_tos
        add     x2, x2, w32f_saved_tos
        str     x20, [x2]
        adrp    x2, w32f_saved_fp
        add     x2, x2, w32f_saved_fp
        ldr     x29, [x2]
        mov     sp, x29
        ldp     x19, x20, [sp, #16]
        ldp     x21, x22, [sp, #32]
        ldp     x23, x24, [sp, #48]
        ldp     x25, x26, [sp, #64]
        ldp     x27, x28, [sp, #80]
        ldp     x29, x30, [sp], #96
        mov     w0, #0
        ret
        ENDP

        END
