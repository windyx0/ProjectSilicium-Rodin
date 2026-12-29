_Head:
  /*
   * Immediately disable MediaTek Hardware WatchDog (TopRGU) at 0x1C00B000
   * to prevent early reset into white exception screen.
   */
  ldr   x2, =0x1C00B000
  ldr   w3, =0x22000000
  str   w3, [x2]

  adr   x1, _Payload    /* Set _Entry address */
  b     _Start          /* Jump to the real code */

#if REQUIRES_KERNEL_HEADER == 1
_StackBase:
#ifdef TEXT_OFFSET
  .quad TEXT_OFFSET     /* Text Offset */
#else
  .quad 0               /* Text Offset: 0 for MediaTek LK */
#endif

_StackSize:
  .quad FD_SIZE + 0x80000 /* Image Size */
  .quad 0               /* Flags */
  .quad 0               /* Reserved */
  .quad 0               /* Reserved */
  .quad 0               /* Reserved */
  .ascii "ARM\x64"      /* ARM64 Magic */
  .long 0               /* Reserved */
#endif

_Start:
  mov   x4, x1
  ldr   x5, =FD_BASE
  cmp   x4, x5
  beq   _Entry

  ldr   x6,  =FD_SIZE
  add   x4, x4, x6
  add   x5, x5, x6

_CopyLoop:
  ldp   x2, x3, [x4, #-16]!
  stp   x2, x3, [x5, #-16]!
  subs  x6, x6, #16
  b.ne  _CopyLoop

_Entry:
  dsb   sy
  isb
  ic    iallu
  dsb   sy
  isb

  ldr   x5, =FD_BASE
  br    x5

_Dead:
  b     _Dead

/* Emit all literal pools BEFORE _Payload so _Payload is at the exact end of binary */
.ltorg

.align 4
_Payload:
