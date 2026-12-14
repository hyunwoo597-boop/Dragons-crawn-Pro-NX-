// Shared body of the nx_guest_fn thunks: x16 = the guest function, AAPCS64 arguments still in x0..x5 / q0..q7.
// SysV and AAPCS64 hand out integer and vector registers in the same order, so they map one to one:
//   x0..x5 -> rdi, rsi, rdx, rcx, r8, r9      q0..q7 -> xmm0..7
// The guest's rax comes back in x0 and its xmm0 in q0, which covers every scalar return type.
    .text
    .global nx_guest_fn_entry
    .type nx_guest_fn_entry, %function
    .balign 16
nx_guest_fn_entry:
    stp     x29, x30, [sp, #-192]!
    mov     x29, sp
    stp     x0, x1, [sp, #16]
    stp     x2, x3, [sp, #32]
    stp     x4, x5, [sp, #48]
    stp     q0, q1, [sp, #64]
    stp     q2, q3, [sp, #96]
    stp     q4, q5, [sp, #128]
    stp     q6, q7, [sp, #160]
    mov     x0, x16
    add     x1, sp, #16
    add     x2, sp, #64
    bl      nx_x64_call_regs
    ldr     q0, [sp, #64]
    ldp     x29, x30, [sp], #192
    ret
    .size nx_guest_fn_entry, . - nx_guest_fn_entry
