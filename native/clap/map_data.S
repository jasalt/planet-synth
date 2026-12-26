// The plugin's map (see halve_map.cpp), as read-only data. The system shares it
// between all instances. scripts/build-clap runs this from the project root.
#ifdef __APPLE__
  .section __TEXT,__const
  .balign 64
  .globl _planet_map_data
  .private_extern _planet_map_data
_planet_map_data:
  .incbin "target/mars-64.i16"
#elif defined(_WIN32)
  .section .rdata,"dr"
  .balign 64
  .globl planet_map_data
planet_map_data:
  .incbin "target/mars-64.i16"
#else
  .section .rodata
  .balign 64
  .globl planet_map_data
  .hidden planet_map_data
planet_map_data:
  .incbin "target/mars-64.i16"
  .section .note.GNU-stack,"",@progbits
#endif
