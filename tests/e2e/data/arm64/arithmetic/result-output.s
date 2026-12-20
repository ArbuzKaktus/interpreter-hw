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
  str w0, [sp, #4] // ST "x"
  movz w8, #0
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #8] // ST "y"
  movz w8, #0
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #12] // ST "z"
  movz w8, #3
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #4] // ST "x"
  movz w8, #4
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #8] // ST "y"
  ldr w8, [sp, #4] // LD "x"
  str w8, [sp, #0]
  ldr w8, [sp, #8] // LD "y"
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
  str w0, [sp, #12] // ST "z"
  mov sp, x29
  ldp x29, x30, [sp], #16
  ret
