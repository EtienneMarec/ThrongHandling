# Compiler flags shared by every target of the project.
#
# The same flags apply to every simulation version, so that no version gets an unfair advantage.
# Floating-point flags are part of the determinism contract (see docs/steps.md):
#   - MSVC: /fp:precise without /fp:contract, so no FMA contraction and no reassociation.
#   - GCC/Clang: -ffp-contract=off, and never -ffast-math.

add_library(throng_flags INTERFACE)

if(MSVC)
    target_compile_options(throng_flags INTERFACE
        /W4 /permissive- /utf-8 /fp:precise /arch:AVX2 /Zc:__cplusplus
        /wd4324) # "structure padded because of alignas": intended, it keeps per-thread data on separate cache lines
    target_compile_definitions(throng_flags INTERFACE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    target_compile_options(throng_flags INTERFACE
        -Wall -Wextra -Wpedantic -ffp-contract=off -fno-fast-math -mavx2)
    if(EMSCRIPTEN) # the AVX2 code runs on the 128-bit vectors of WebAssembly, half a register at a time
        target_compile_options(throng_flags INTERFACE -msimd128)
    endif()
endif()
