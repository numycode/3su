#!/usr/bin/env sh
# Builds makerom and bannertool (needed by `make cia`) from source at pinned
# commits into .ciatools/bin. Needs git, make and a host C/C++ compiler.
set -eu
cd "$(dirname "$0")/.."
OUT="$PWD/.ciatools"
mkdir -p "$OUT/bin" "$OUT/src"

fetch() { # name url commit
    if [ ! -d "$OUT/src/$1/.git" ]; then
        git init -q "$OUT/src/$1"
        git -C "$OUT/src/$1" remote add origin "$2"
    fi
    git -C "$OUT/src/$1" fetch -q --depth 1 origin "$3"
    git -C "$OUT/src/$1" checkout -q --force "$3"
    git -C "$OUT/src/$1" submodule update -q --init --recursive --depth 1
}

# makerom v0.16 (3DSGuy/Project_CTR, MIT)
fetch Project_CTR https://github.com/3DSGuy/Project_CTR ce4f09ba0e77cf463eb58a84c9d416155a7adda7
make -s -C "$OUT/src/Project_CTR/makerom" -j"$(nproc)" >/dev/null
cp "$OUT/src/Project_CTR/makerom/makerom" "$OUT/bin/"

# bannertool 1.2.0 (diasurgical/bannertool, MIT)
fetch bannertool https://github.com/diasurgical/bannertool 16d8c5a0ce02a5e06e64ab42275132fca57c04a2
make -s -C "$OUT/src/bannertool" -j"$(nproc)" >/dev/null
cp "$OUT/src/bannertool/output/linux-x86_64/bannertool" "$OUT/bin/"

echo "built $OUT/bin/makerom and $OUT/bin/bannertool"
