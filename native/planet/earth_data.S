  .section .rodata
  .macro tile name
  .globl \name, \name\()_end
  .hidden \name, \name\()_end
\name:
  .incbin "maps/\name\().png"
\name\()_end:
  .endm
  tile earth
  tile canyon
  .section .note.GNU-stack,"",@progbits
