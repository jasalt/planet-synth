#ifdef __APPLE__
  .section __TEXT,__const
  .macro tile name
  .globl _\name, _\name\()_end
  .private_extern _\name
  .private_extern _\name\()_end
_\name:
  .incbin "maps/\name\().png"
_\name\()_end:
  .endm
#else
  .section .rodata
  .macro tile name
  .globl \name, \name\()_end
  .hidden \name, \name\()_end
\name:
  .incbin "maps/\name\().png"
\name\()_end:
  .endm
#endif
  tile earth
  tile canyon
  tile everest
  tile fjords
#ifndef __APPLE__
  .section .note.GNU-stack,"",@progbits
#endif
