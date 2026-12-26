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
#elif defined(_WIN32)
  .section .rdata,"dr"
  .macro tile name
  .globl \name, \name\()_end
\name:
  .incbin "maps/\name\().png"
\name\()_end:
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
#if !defined(__APPLE__) && !defined(_WIN32)
  .section .note.GNU-stack,"",@progbits
#endif
