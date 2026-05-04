# llvm-gif
`llvm-gif` is a small LLVM obfuscation pass for CTF-style license checkers.
It replaces selected `i32` equality comparisons with comparisons against an
embedded GIF-like blob.

The protected binary no longer stores the checked constant as a plain integer.
Instead, the pass renders the constant into a deterministic multi-frame visual
encoding, embeds that blob as private data, and rewrites the comparison to call
a runtime comparator.

## What It Builds

```text
source.c
  -> LLVM IR
  -> llvm-gif pass
  -> linked runtime
  -> stripped challenge binary
```
## Encoding Model

Each 32-bit value is split into four bytes and drawn as a 2x2 grid. Each grid
cell encodes one byte using eight visible segments. A bit value of `1` extends
the segment; a bit value of `0` folds it back.

The renderer creates several frames for each value. Frame-to-frame motion,
rotation, color variation, and outline color are derived from the complete
32-bit value, so the four bytes are not rendered as independent assets.

The embedded container format is intentionally small:

```text
MGIF
u32 version
u32 frame_count
repeat frame_count:
  u32 png_size
  png_bytes
```

The PNG frames are encoded with LodePNG.

## Build

Requirements:

- LLVM tools with new pass manager support
- `clang`
- `clang++`
- `opt`
- `llvm-link`
- `strip`

Build and test the stripped challenge artifact:

```bash
make clean
make challenge
```

Output:

```text
dist/llvm-gif-checker
```

Run:

```bash
./dist/llvm-gif-checker MOTION-A7F09C3D
```

## Manual Usage

```bash
clang -O0 -emit-llvm -S -o code.ll code.c
make llvm-gif.so gif_runtime.bc lodepng.bc
opt -load-pass-plugin=./llvm-gif.so -passes=llvm-gif -o obfuscated.bc code.ll
llvm-link obfuscated.bc lodepng.bc gif_runtime.bc -o linked.bc
clang++ -O2 linked.bc -o protected
```

## Scope

This project is not a
production software protection system. A determined reverser can still recover
the embedded blob, inspect the runtime comparator, or reconstruct the renderer.

## Inspiration

This project is inspired by
[`llvm-jutsu`](https://github.com/thebabush/llvm-jutsu) by
[`thebabush`](https://github.com/thebabush).

The original idea is excellent: take a plain integer comparison, move the
constant out of normal scalar form, and force the reverser to reason about a
visual encoding instead of grepping for an immediate value. It is a clever
concept because it creates a clear "aha" moment without needing heavyweight
cryptography or VM obfuscation.
## License

Project code is MIT licensed. LodePNG is bundled under its own permissive
license notice in `lodepng.h` and `lodepng.cpp`.
