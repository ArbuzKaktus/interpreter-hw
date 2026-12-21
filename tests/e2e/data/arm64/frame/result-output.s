.text
.globl _main
.p2align 2
_main:
  stp x29, x30, [sp, #-16]!
  mov x29, sp
  sub sp, sp, #32
  movz w8, #11
  str w8, [sp, #0]
  ldr w0, [sp, #0]
  str w0, [sp, #4]
  movz w8, #100
  str w8, [sp, #0]
  movz w8, #7
  str w8, [sp, #8]
  movz w8, #2
  str w8, [sp, #12]
  ldr w8, [sp, #8]
  str w8, [sp, #20]
  ldr w8, [sp, #12]
  str w8, [sp, #24]
  ldr w9, [sp, #24]
  ldr w8, [sp, #20]
  sub w8, w8, w9
  str w8, [sp, #20]
  ldr w0, [sp, #20]
  str w0, [sp, #16]
  movz w8, #42
  str w8, [sp, #20]
  ldr w0, [sp, #20]
  str w0, [sp, #8]
  ldr w8, [sp, #16]
  str w8, [sp, #20]
  ldr w8, [sp, #20]
  str w8, [sp, #-16]!
  adrp x0, Lformat@PAGE
  add x0, x0, Lformat@PAGEOFF
  bl _printf
  add sp, sp, #16
  ldr w8, [sp, #4]
  str w8, [sp, #20]
  ldr w8, [sp, #20]
  str w8, [sp, #-16]!
  adrp x0, Lformat@PAGE
  add x0, x0, Lformat@PAGEOFF
  bl _printf
  add sp, sp, #16
  ldr w8, [sp, #0]
  str w8, [sp, #-16]!
  adrp x0, Lformat@PAGE
  add x0, x0, Lformat@PAGEOFF
  bl _printf
  add sp, sp, #16
  ldr w8, [sp, #8]
  str w8, [sp, #0]
  ldr w8, [sp, #0]
  str w8, [sp, #-16]!
  adrp x0, Lformat@PAGE
  add x0, x0, Lformat@PAGEOFF
  bl _printf
  add sp, sp, #16
  mov w0, #0
  mov sp, x29
  ldp x29, x30, [sp], #16
  ret
.cstring
Lformat:
  .asciz "%d\n"
