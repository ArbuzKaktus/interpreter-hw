.text
.globl _main
.p2align 2
_main:
  stp x29, x30, [sp, #-16]!
  mov x29, sp
  sub sp, sp, #16
  movz w8, #0
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #4] // ST "x"
  b L9 // JMP
L3:
  ldr w8, [sp, #4] // LD "x"
  str w8, [sp, #0]
  ldr w8, [sp, #0]
  str w8, [sp, #-16]!
  adrp x0, Lformat@PAGE
  add x0, x0, Lformat@PAGEOFF
  bl _printf
  add sp, sp, #16
  ldr w8, [sp, #4] // LD "x"
  str w8, [sp, #0]
  movz w8, #1
  str w8, [sp, #8]
  ldr w9, [sp, #8]
  ldr w8, [sp, #0]
  add w8, w8, w9
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #4] // ST "x"
L9:
  ldr w8, [sp, #4] // LD "x"
  str w8, [sp, #0]
  movz w8, #10
  str w8, [sp, #8]
  ldr w9, [sp, #8]
  ldr w8, [sp, #0]
  cmp w8, w9
  cset w8, lt
  str w8, [sp, #0]
  ldr w8, [sp, #0]
  cmp w8, #0
  b.ne L3
  mov w0, #0
  mov sp, x29
  ldp x29, x30, [sp], #16
  ret
.cstring
Lformat:
  .asciz "%d\n"
