# DAQP Flow Ledger (`rattle_opt/FLOW_LEDGER.md`)

- **Upstream repo:** `https://github.com/darnstrom/daqp` (MIT License)
- **Fork remote (`origin`):** `https://github.com/offlineartisan/daqp`
- **Base commit:** `upstream/master` @ `512bda31ac10e77bc723dff024b886df6c01485c`
- **Clean PR topic branch:** `perf/factorization-dot-simd` @ `6eba927cbdd54291ab299039f9eea922d40e01ab`
- **Target sheet:** [`TARGET_SHEET.md`](TARGET_SHEET.md)
- **Contract:** Regime C (IEEE-754 binary64/binary32 reassociation + FMA; algebraic equivalence over $\mathbb{Q}$ via `dsp_core::dot_4way_eq_seq_q` + `Near`/`Estimate` forward-error bounds)
- **Host measured:** Linux x86-64 (`Linux 7.3.6-11-omarchy`), AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, FMA, AVX-512), GCC 16.2.1 (`20260810`), Clang 23.1.5, Zig 0.17.1 (`aarch64-linux-musl`), QEMU 11.1.3 (`qemu-aarch64-static`), Bazel 8.4.2.

## 1. Upstream Policy & Baseline (`512bda3`)

- **Policy audit (`rattlecage-pr` §1):**
  - Effective license: MIT (`LICENSE` at root + all source/header files; no copyleft files). `rattle-opt` is permissive-compatible.
  - AI policy: `.github/copilot-instructions.md` present ("DAQP – Copilot Instructions"); AI-friendly repo.
  - Issue-first rule: None.
  - Base branch: `master`. No `.github/PULL_REQUEST_TEMPLATE.md`.
  - Required tests: CMake CTest suite (`6/6` baseline, `7/7` with new `FactorizationDot`), Eigen/Python/Julia CI workflows.
  - Open PR conflicts: None on `include/factorization.h` (PR `#294` touches `src/factorization.c` for shared slacks).
- **Baseline oracle hashes (`512bda3`, deterministic LCG lengths `0..33` + `256x64`):**
  - Default (`-O3 -fassociative-math -fno-signed-zeros -fno-trapping-math`): `dot=2c8f925d3eebf6c1`, `mv_assign=9c7a5febfa3be66c`, `mv_accum=bfa51010bd3af571`
  - Strict (`-O3 -fno-fast-math -ffp-contract=off`): `dot=15ec1e4e0b3eb9b0`, `mv_assign=0346249443985b85`, `mv_accum=81fcddfdf65e93ff`
  - Native (`-O3 -march=native -fassociative-math -fno-signed-zeros -fno-trapping-math`): `dot=c7a9ff7cef015323`, `mv_assign=12a24ee06e68a826`, `mv_accum=e9cc3c3a0bcb63be`
- **Jev proof match:** Live scout score `cov=1.56` (`csr_dot_linalg`, `p=0.93`, `head=2.69`); matched `@rattle_dsp_proofs//dsp_core` primitives: `fir_mac64`, `fir_mac_fma64`, `fir_mac_fma_f64x4`, `dot4_fma64`, `dot4_fma_f64x4`, `load_f64x4`, `store_f64x4`, `dot_seq_q`, `dot_lane4_q`, `dot_4way_eq_seq_q`, `Near`/`Estimate`. Local CLI invocation hit a body-lookup parser error on `pub fn load_f64x4`, so `dsp_core` was inspected directly.

## 2. Portable Rattle Proofs & Direct C FFI (`rattle_opt/`)

- **Proved targets (`#![total]`, `proved = True`, 0 axioms, 0 `dsp_core` duplicates):**
  - `@rattle_dsp_proofs//dsp_core:dsp_core_test` — **PASSED**
  - `//base:daqp_base` & `//base:daqp_base_test` — **PASSED** (`daqp_dot_base`, `daqp_m_times_base`, `daqp_m_times_accum_base`; exact IEEE-754 sequential postconditions via `dsp_core::fir_mac64`)
  - `//opt:daqp_opt` & `//opt:daqp_opt_test` — **PASSED** (`daqp_dot4_scalar_opt`, `daqp_dot4_rows_opt`, `daqp_dot_opt`, `daqp_m_times_opt`, `daqp_m_times_accum_opt`; exact lane-wise postconditions reusing `dsp_core::{load_f64x4, store_f64x4, fir_mac_fma_f64x4, fir_mac_fma64, dot4_fma64, dot4_fma_f64x4, add64}` + Regime C algebraic equivalence `daqp_dot_4way_tail_eq_seq_q`, `daqp_dot_4way_n_eq_seq_q`, `daqp_m_times_row_eq_q` via `dsp_core::dot_4way_eq_seq_q` + `Near`/`Estimate` forward error `daqp_dot4_fma64_near` / `daqp_dot4_fma64_canon_near` in `opt/proofs/DotContract.antt`)
  - `//:daqp_bridge` & `//:libdaqp_rattle.so` (`134 KB`, `o3 = True`, `whole_program = True`) — **BUILT**
- **Axiom & duplicate audits:**
  - `grep` for `axiom`/`unproved`/`proved = False`/`admit` across `rattle_opt/` and `dsp_core`: **0 axioms / 0 forbidden tokens**.
  - `python3 docs/dsp/tools/dup_scan.py --min 2 --extra "$PWD/rattle_opt"`: **0 duplicates**.
  - `objdump -d libdaqp_rattle.so`: **0 `ud2` traps** in all `daqp_*` symbols; verified unrolled 256-bit AVX2+FMA `vfmadd231pd` (`%ymm`).
- **Rattle planted-bug checks:**
  1. `daqp_base`: changed `v1[i]` -> `v1[0]` in `daqp_dot_base` -> `//base:daqp_base_test` **FAILED TO BUILD** (`daqp_dot_base` goals refused). Restored.
  2. `daqp_opt`: changed `r1 + off` -> `r0 + off` in `daqp_m_times_opt` / `daqp_m_times_accum_opt` -> `//opt:daqp_opt_test` **FAILED TO BUILD** (goals refused). Restored.
- **Direct C FFI parity (`rattle_opt/harness/test_rattle_ffi.c` + `include/daqp_rattle.h`):**
  - Strict upstream C (`-fno-fast-math -ffp-contract=off`) vs `daqp_rattle_*_base`: **0 ULP (`max_ulp = 0`, `max_abs = 0.000e+00`)** across all lengths `0..33, 64, 127, 128, 255, 256` and 20 matrix shapes up to `256x64` (assign & accum).
  - `daqp_rattle_*_opt` (AVX2+FMA) vs `daqp_rattle_*_base`: **`max_abs = 1.421e-14`**.
  - Native C backport vs `daqp_rattle_*_base`: **`max_abs = 1.421e-14`**.

## 3. Native C Backport (`perf/factorization-dot-simd` @ `6eba927`)

- **Optimization triage:**
  - **Bucket A (backported cleanly to `include/factorization.h`):**
    1. 4-way striped portable scalar `daqp_dot_scalar` (breaks serial FP accumulation latency chain on all targets & `FASTER_MATH=OFF`).
    2. Hoisted `if (y2 == NULL)` branch + `DAQP_RESTRICT` pointers in `daqp_M_times` (eliminates per-block branch and aliasing barriers; speeds up AVX-512 auto-vectorization under `-DNATIVE_OPTIMIZATION=ON` by 1.16×–1.26×).
    3. x86-64 AVX2+FMA 4-row × 2×4-wide (`double`) / 2×8-wide (`float`) GEMV and 2×4-wide (`double`) / 2×8-wide (`float`) dot kernels (`daqp_M_times_avx2_fma`, `daqp_dot_avx2_fma`):
       - Compiled directly inline when `__AVX2__ && __FMA__ && !__AVX512F__`.
       - Runtime-dispatched via cached atomic `__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma")` + `__attribute__((target("avx2,fma")))` on portable x86-64 builds (`NATIVE_OPTIMIZATION=OFF`, matching default CMake, PyPI wheels, and Julia JLL).
       - Automatically bypassed when `__AVX512F__` is enabled (`-DNATIVE_OPTIMIZATION=ON` on AVX-512 CPUs) so the compiler preserves 512-bit AVX-512 `zmm` auto-vectorization.
  - **Bucket B (Rattle-only, kept on `rattle-opt`):**
    - Machine-checked `#![total]` memory-safety/functional-refinement proofs (`daqp_base`, `daqp_opt`), `DotContract.antt` rational & `Near`/`Estimate` proofs.
- **Files changed on `perf/factorization-dot-simd`:** `include/factorization.h` (+317/-31), `test/factorization_dot_test.c` (+265), `CMakeLists.txt` (+3). Zero Rattle/Bazel files.

### Multi-Target Verification Matrix

| Configuration | Compiler | Result | Status |
|---|---|---|---|
| Default (`NATIVE_OPTIMIZATION=OFF`, `FASTER_MATH=ON`, `double`) | GCC 16.2.1 | `7/7` CTest (`0.15s`), 0 warnings | **Run** |
| Native (`NATIVE_OPTIMIZATION=ON`, `-march=native`, `double`) | GCC 16.2.1 | `7/7` CTest (`0.14s`), 0 warnings | **Run** |
| Strict (`FASTER_MATH=OFF`, `double`) | GCC 16.2.1 | `7/7` CTest (`0.15s`), 0 warnings | **Run** |
| Default (`NATIVE_OPTIMIZATION=OFF`, `FASTER_MATH=ON`, `double`) | Clang 23.1.5 | `7/7` CTest (`0.14s`), 0 warnings | **Run** |
| Native (`NATIVE_OPTIMIZATION=ON`, `-march=native`, `double`) | Clang 23.1.5 | `7/7` CTest (`0.14s`), 0 warnings | **Run** |
| Single precision (`-DDAQP_SINGLE_PRECISION`) | GCC 16.2.1 (def + nat) & Clang 23.1.5 | `libdaqp`/`libdaqpstat` built; `FactorizationDot` **PASS** (0 warnings in touched files; pre-existing upstream `BoundsUpdate`/`ZeroRow` use double tolerances/literals) | **Run** |
| ASan + UBSan (`-fsanitize=address,undefined -fno-sanitize-recover=all`) | GCC 16.2.1 & Clang 23.1.5 | `7/7` CTest (`0.67s` GCC, `0.64s` Clang), 0 errors | **Run** |
| C++ header check (`-std=c++17 -Wall -Wextra`) | `g++` 16.2.1 & `clang++` 23.1.5 | **PASS**, 0 warnings | **Run** |
| ARM64 Linux (`aarch64-linux-musl`, default FMA & `-ffp-contract=off`) | Zig 0.17.1 + `qemu-aarch64-static` | `factorization_dot_test` **PASS** on both; parity vs upstream `max_abs = 3.331e-16` (correctness only, no ARM speed claims) | **Run (emulated)** |
| macOS / Windows MSVC / ARM real hardware | — | — | **Not tested** |

### Two-Reference Compatibility & Accuracy Audit (98 outputs: `dot` `0..33` + `M_times` `64x33`)

- **Independent reference:** Exact rational arithmetic (`fractions.Fraction` in Python) on identical IEEE-754 binary64 inputs.
- **Max error vs exact $\mathbb{Q}$:** upstream `1.001e-15` -> native backport **`9.475e-16`**.
- **Compatibility vs upstream:** `56/98` outputs differ (`25` closer to exact $\mathbb{Q}$, `31` farther); max difference **`8.882e-16`** (1 ULP at `M_times` row `4`: exact `4.088841761463236`, upstream `4.088841761463235`, backport `4.088841761463236`). Worst backport error vs exact $\mathbb{Q}$ at `M_times` row `5`: exact `4.123630003266468`, upstream `4.123630003266468`, backport `4.123630003266469` (`9.475e-16`).

### Native Planted-Bug Checks (6/6 Caught RED by `FactorizationDot`)

1. `daqp_dot_scalar` 4-way loop index corruption (`n < 8`) -> **CAUGHT RED**
2. `daqp_dot_avx2_fma` double 8-wide loop second accumulator dropped -> **CAUGHT RED**
3. `daqp_dot_avx2_fma` double scalar tail zeroed -> **CAUGHT RED**
4. `daqp_M_times_avx2_fma` double row `m2` replaced by `m1` -> **CAUGHT RED**
5. `daqp_M_times_avx2_fma` double `y2` accumulate changed to overwrite -> **CAUGHT RED**
6. `daqp_M_times_avx2_fma` float (`DAQP_SINGLE_PRECISION`) 16-wide loop row `m2` corrupted -> **CAUGHT RED**

### Stack Frame Budget (`gcc -O3 -fstack-usage`, default build)

| Function | Baseline (`512bda3`) | Backport (`6eba927`) | Delta |
|---|---:|---:|---:|
| `daqp_compute_Mu` | 56 B | 112 B | +56 B |
| `daqp_add_infeasible` | 112 B | 144 B | +32 B |
| `daqp_update_d` | 56 B | 128 B | +72 B |
| `daqp_M_times_avx2_fma` | — | 64 B | +64 B |
| `daqp_dot_avx2_fma` | — | 8 B | +8 B |

All frames static, max delta `+72 B` (well under 8 KB warn / 32 KB hard fail).

### Complete Cost (GCC 16.2.1, default Release build)

- **`libdaqp.so` `.text`:** `232,346 B -> 244,154 B` (`+11,808 B`, `+5.1%`)
- **Minimal linked program (`size`):** `.text` `2,068 B -> 11,888 B` (`+9,820 B`)
- **Runtime helpers (`nm`):** `nm -u` adds **0** external undefined symbols; static `libgcc` pulls in `__cpu_indicator_init`, `__cpu_model`, `__cpu_features2` for runtime AVX2+FMA feature detection in portable x86-64 builds.
- **Maintenance:** `+317/-31` lines in `include/factorization.h`, `+265` lines in `test/factorization_dot_test.c`, `+3` lines in `CMakeLists.txt`; zero new build options or dependencies.

## 4. Pinned CPU-0 Multi-Arm Benchmark (`rattle_opt/scripts/bench.sh`, 25 rounds median)

Host: Linux x86-64, AMD Ryzen 9 7900X3D 12-Core Processor, `taskset -c 0`, dynamic-shape `noinline` calls matching `daqp_compute_Mu` + full `daqp_solve` dense QPs (`upstream/master` `512bda3` vs `perf/factorization-dot-simd` `6eba927`).

### Default Build (`NATIVE_OPTIMIZATION=OFF`, `FASTER_MATH=ON`, GCC 16.2.1 — Headline)

| Arm | `dot(64)` (ns) | `M_times(64x32)` (ns) | `M_times(256x64)` (ns) | `M_times_acc(256x64)` (ns) | `QP(32x128)` (µs) | `QP(64x256)` (µs) |
|---|---:|---:|---:|---:|---:|---:|
| `upstream-shipped` | 11.85 | 194.5 | 1864.1 | 2079.0 | 52.89 | 260.35 |
| `native-backport` | **5.78 (2.05×)** | **100.8 (1.93×)** | **891.5 (2.09×)** | **921.6 (2.26×)** | **43.33 (1.22×)** | **227.41 (1.14×)** |
| `rattle-base` (FFI) | 31.25 (0.38×) | 577.3 (0.34×) | 5711.1 (0.33×) | 5818.8 (0.36×) | N/A | N/A |
| `rattle-opt` (FFI) | 16.58 (0.71×) | 179.0 (1.09×) | 1506.7 (1.24×) | 1335.2 (1.56×) | N/A | N/A |

### Default Build (`NATIVE_OPTIMIZATION=OFF`, `FASTER_MATH=ON`, Clang 23.1.5)

| Arm | `dot(64)` (ns) | `M_times(64x32)` (ns) | `M_times(256x64)` (ns) | `M_times_acc(256x64)` (ns) | `QP(32x128)` (µs) | `QP(64x256)` (µs) |
|---|---:|---:|---:|---:|---:|---:|
| `upstream-shipped` | 7.69 | 200.2 | 1893.4 | 1993.0 | 53.96 | 283.94 |
| `native-backport` | **5.75 (1.34×)** | **126.5 (1.58×)** | **1060.5 (1.79×)** | **1072.4 (1.86×)** | **39.54 (1.36×)** | **232.08 (1.22×)** |

### Native Build (`NATIVE_OPTIMIZATION=ON`, `-march=native` AVX-512, GCC 16.2.1 & Clang 23.1.5)

| Compiler / Arm | `dot(64)` (ns) | `M_times(64x32)` (ns) | `M_times(256x64)` (ns) | `M_times_acc(256x64)` (ns) | `QP(32x128)` (µs) | `QP(64x256)` (µs) |
|---|---:|---:|---:|---:|---:|---:|
| GCC `upstream-shipped` | 5.94 | 120.9 | 1221.1 | 1206.2 | 45.26 | 196.38 |
| GCC `native-backport` | **5.86 (1.01×)** | **114.5 (1.06×)** | **999.8 (1.22×)** | **1031.1 (1.17×)** | **42.01 (1.08×)** | **192.01 (1.02×)** |
| Clang `upstream-shipped` | 23.31 | 151.6 | 1249.3 | 1186.2 | 50.40 | 208.10 |
| Clang `native-backport` | **5.88 (3.96×)** | **120.8 (1.25×)** | **995.3 (1.26×)** | **1020.7 (1.16×)** | **44.02 (1.14×)** | 217.62 (0.96×) |

## 5. End-to-End Check Script (`rattle_opt/scripts/check.sh`)

Executed `bash rattle_opt/scripts/check.sh` — **exit 0** (all 8 stages passed).
