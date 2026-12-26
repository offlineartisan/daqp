> **AI disclosure:** AI agents wrote this patch, its tests and this description, working under my direction.

Portable x86-64 builds (`NATIVE_OPTIMIZATION=OFF`, Python wheels, and Julia binaries) run `daqp_M_times` and `daqp_dot_inline` with 128-bit SSE2 instructions and no FMA. On an AMD Ryzen 9 7900X3D with GCC 16.2.1 (default Release), this patch speeds up `daqp_M_times` by 1.93x to 2.26x, `daqp_dot_inline` by 2.05x, and dense QP solves by 1.14x to 1.22x.

## What users get

Measured on Linux x86-64 (`AMD Ryzen 9 7900X3D`), pinned to CPU 0 (`taskset -c 0`), median over 25 rounds against `master` (`512bda3`). Default flags are `-O3 -fassociative-math -fno-signed-zeros -fno-trapping-math`.

| Configuration | `dot(64)` | `M_times(64x32)` | `M_times(256x64)` | `M_times_acc(256x64)` | `QP(32x128)` | `QP(64x256)` |
|---|---:|---:|---:|---:|---:|---:|
| GCC 16.2.1 default (`NATIVE_OPTIMIZATION=OFF`) | 11.85 -> 5.78 ns (**2.05x**) | 194.5 -> 100.8 ns (**1.93x**) | 1864.1 -> 891.5 ns (**2.09x**) | 2079.0 -> 921.6 ns (**2.26x**) | 52.89 -> 43.33 us (**1.22x**) | 260.35 -> 227.41 us (**1.14x**) |
| Clang 23.1.5 default (`NATIVE_OPTIMIZATION=OFF`) | 7.69 -> 5.75 ns (**1.34x**) | 200.2 -> 126.5 ns (**1.58x**) | 1893.4 -> 1060.5 ns (**1.79x**) | 1993.0 -> 1072.4 ns (**1.86x**) | 53.96 -> 39.54 us (**1.36x**) | 283.94 -> 232.08 us (**1.22x**) |
| GCC 16.2.1 `-DNATIVE_OPTIMIZATION=ON` (AVX-512) | 5.94 -> 5.86 ns (1.01x) | 120.9 -> 114.5 ns (1.06x) | 1221.1 -> 999.8 ns (1.22x) | 1206.2 -> 1031.1 ns (1.17x) | 45.26 -> 42.01 us (1.08x) | 196.38 -> 192.01 us (1.02x) |
| Clang 23.1.5 `-DNATIVE_OPTIMIZATION=ON` (AVX-512) | 23.31 -> 5.88 ns (3.96x) | 151.6 -> 120.8 ns (1.25x) | 1249.3 -> 995.3 ns (1.26x) | 1186.2 -> 1020.7 ns (1.16x) | 50.40 -> 44.02 us (1.14x) | 208.10 -> 217.62 us (0.96x) |

- **Clang `-DNATIVE_OPTIMIZATION=ON` note:** `QP(64x256)` measured 217.62 us vs 208.10 us (0.96x, within run-to-run noise). `QP(32x128)` and all kernel microbenchmarks sped up.
- **Who sees no change:** Multistage solves (`DAQP_MULTISTAGE`, where `work->Mop != NULL` delegates products to BLASFEO) bypass `daqp_M_times`. CPUs without AVX2 and FMA use the portable scalar path.
- **Cost (GCC 16.2.1 default Release build):**
  - Linked code size: `libdaqp.so` `.text` grows from 232,346 B to 244,154 B (+11,808 B, +5.1%). A minimal linked program calling both helpers grows from 2,068 B to 11,888 B (+9,820 B).
  - Runtime helpers: `nm -u` adds zero external symbols. GCC links `__cpu_indicator_init`, `__cpu_model`, and `__cpu_features2` statically from `libgcc` for CPU feature detection.
  - Stack frames (`gcc -O3 -fstack-usage`): `daqp_compute_Mu` grows from 56 B to 112 B (+56 B). `daqp_add_infeasible` grows from 112 B to 144 B (+32 B). `daqp_update_d` grows from 56 B to 128 B (+72 B). All frames are static with zero heap allocations.
  - Code size: +317/-31 lines in `include/factorization.h`, +265 lines in `test/factorization_dot_test.c`, and +3 lines in `CMakeLists.txt`. No new build options or dependencies are added.

## What changed

- `include/factorization.h`:
  - Replaced the single accumulator in `daqp_dot_inline` with a 4-way unrolled portable fallback (`daqp_dot_scalar`, matching `dot_row` in `src/factorization.c`).
  - Hoisted the `y2 == NULL` check out of the row loop and added `DAQP_RESTRICT` pointers in `daqp_M_times`. This removes redundant alias checks.
  - Added AVX2+FMA kernels for `double` (`__m256d`) and `float` (`__m256`, under `DAQP_SINGLE_PRECISION`) in `daqp_dot_inline` and `daqp_M_times`.
  - When compiled with `-mavx2 -mfma` (without `-mavx512f`), the kernels compile inline. In portable x86-64 GCC and Clang builds (`NATIVE_OPTIMIZATION=OFF`), they dispatch via `__attribute__((target("avx2,fma")))` and a cached atomic `__builtin_cpu_supports` check.
  - When `__AVX512F__` is enabled (`-DNATIVE_OPTIMIZATION=ON` on AVX-512 CPUs), the portable restricted loops run directly. That lets the compiler keep 512-bit AVX-512 auto-vectorization.
  - Callers reaching this code: `daqp_compute_Mu` and `daqp_add_infeasible` (`src/auxiliary.c`), `daqp_update_d` (`src/utils.c`), `daqp_solve_Lt` (`src/auxiliary.c`), and `src/api.c`.
- `test/factorization_dot_test.c` and `CMakeLists.txt`:
  - Added the `FactorizationDot` CTest target. It tests `daqp_dot_inline` for lengths `0..33` and `47..129`, `daqp_M_times` across 14x16 shapes in assign and accumulate modes with sentinel checks, and dense QP KKT optimality.

## Testing

- **Numerical comparison against upstream and exact rationals:** Over 98 deterministic `double` outputs (`daqp_dot_inline` for `n = 0..33` and `daqp_M_times` for `64x33`), 56 outputs differ from `master` by at most `8.882e-16` (1 ULP at magnitude ~4.09). Against exact rational arithmetic (`fractions.Fraction`), 25 differing outputs moved closer and 31 moved farther. Maximum error against exact rationals dropped from `1.001e-15` (upstream) to `9.475e-16` (this patch).
- **x86-64 Linux (run natively):**
  - GCC 16.2.1 default (`NATIVE_OPTIMIZATION=OFF`), `-DNATIVE_OPTIMIZATION=ON`, and `-DFASTER_MATH=OFF`: 7/7 CTest passed.
  - Clang 23.1.5 default (`NATIVE_OPTIMIZATION=OFF`) and `-DNATIVE_OPTIMIZATION=ON`: 7/7 CTest passed.
  - ASan and UBSan (`-fsanitize=address,undefined -fno-sanitize-recover=all`) on GCC 16.2.1 and Clang 23.1.5: 7/7 CTest passed.
  - `DAQP_SINGLE_PRECISION` on GCC 16.2.1 (default and native) and Clang 23.1.5: `libdaqp` and `libdaqpstat` built cleanly and `FactorizationDot` passed.
  - C++17 header check (`g++` 16.2.1 and `clang++` 23.1.5 `-Wall -Wextra`): passed with zero warnings.
- **ARM64 Linux (`aarch64-linux-musl`, run under `qemu-aarch64-static`):** Built with `zig cc 0.17.1 -target aarch64-linux-musl -O3 -fno-fast-math`, both default FP contraction and `-ffp-contract=off`. `factorization_dot_test` passed on both (correctness only, no ARM timing measured).
- **macOS, Windows MSVC, and real ARM hardware:** Not tested.

Rerun locally with:
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DTEST=ON -DEIGEN=OFF
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Proof

> **Proof scope:** the proofs cover our separate Rattle kernels, not this patch.

Separate Rattle kernels (`daqp_base` and `daqp_opt`, kept on local branch `rattle-opt` and not published here) model sequential and 4-row blocked AVX2+FMA dot product and GEMV over `f64x4` with 0 axioms. They prove lane-wise IEEE-754 postconditions, exact rational equivalence (`dot_4way_eq_seq_q`), and a forward rounding-error bound for 4-term FMA dot products via `Near` and `Estimate`. Checked locally with `bazel test @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...`.
