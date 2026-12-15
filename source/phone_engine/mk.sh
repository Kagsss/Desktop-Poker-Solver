#!/bin/bash
# build both phone engines into the folder given as $1 (default: build)
set -e; D=${1:-build}; W=/home/claude/tc/wasi-sdk-24.0-x86_64-linux/bin; cd /home/claude/app; mkdir -p $D
$W/clang++ --target=wasm32-wasip1 -O3 -msimd128 -fno-exceptions -fopenmp-simd -DNOTHREADS -mexec-model=reactor -std=c++17 eng/engine.cpp -o $D/st.wasm -Wl,-z,stack-size=2097152 -Wl,--max-memory=4294901760 -Wl,--strip-all
$W/clang++ --target=wasm32-wasip1-threads -pthread -O3 -msimd128 -fno-exceptions -fopenmp-simd -mexec-model=reactor -std=c++17 eng/engine.cpp -o $D/mt.wasm -Wl,-z,stack-size=2097152 -Wl,--import-memory,--export-memory,--shared-memory,--initial-memory=67108864,--max-memory=4294901760 -Wl,--strip-all
