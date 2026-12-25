# cpp/raw: some C++ errors hang the process or break later valid code

Draft, not filed. jank-0.1-alpha from the commit pinned in `flake.lock`, with
LLVM 23 on x86_64 Linux. Run `./run.sh` in `nix develop`.

- `leftover.jank`: after one failed `cpp/raw`, valid code is refused with
  `Symbols not found`. Clang keeps code generated before the error.
- `hang.jank`: `int x = }` in a function body never returns. It prints
  `expected expression` until stopped.

Both look like Clang incremental parser bugs, so they may only need an LLVM
update or a patch in jank:

| llvm-project | State on 2026-12-25 | About |
|---|---|---|
| 226252 | open | code before an error still reaches the module |
| 226285 | open | proposed fix for 226252 |
| 206808 | closed as completed | endless loop in error recovery |
| 206670 | open | assertion on an invalid declaration in a namespace |

That these are the same bugs is inferred from their descriptions; no patched
LLVM was tried. A few keyword searches of jank's issues found no duplicate.

planet-synth works around the hang by checking syntax in another process first
(`scripts/check-cpp`).
