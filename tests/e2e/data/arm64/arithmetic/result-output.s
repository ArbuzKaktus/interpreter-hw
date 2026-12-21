.text
.globl _main
.p2align 2
_main:
  stp x29, x30, [sp, #-16]!
  mov x29, sp
  sub sp, sp, #32
  movz w8, #0
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #4]
  movz w8, #0
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #8]
  movz w8, #0
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #12]
  movz w8, #3
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #4]
  movz w8, #4
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #8]
  ldr w8, [sp, #4]
  str w8, [sp, #0]
  ldr w8, [sp, #8]
  str w8, [sp, #16]
  ldr w9, [sp, #16]
  ldr w8, [sp, #0]
  add w8, w8, w9
  str w8, [sp, #0]
  movz w8, #6
  str w8, [sp, #16]
  ldr w9, [sp, #16]
  ldr w8, [sp, #0]
  mul w8, w8, w9
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #12]
  mov sp, x29
  ldp x29, x30, [sp], #16
  ret
