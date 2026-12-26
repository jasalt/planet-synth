// planet/earth_data.S in WebAssembly's syntax, where every symbol needs a size.
  .macro tile name
  .section .rodata.\name,"",@
  .globl \name
  .type \name,@object
\name:
  .incbin "maps/\name\().png"
  .size \name, .-\name
  .globl \name\()_end
  .type \name\()_end,@object
\name\()_end:
  .int8 0
  .size \name\()_end, 1
  .endm
  tile earth
  tile canyon
  tile everest
  tile fjords
