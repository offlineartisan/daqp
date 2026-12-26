# DAQP Target Sheet (`rattle_opt/TARGET_SHEET.md`)

Complete execution-environment, numerical-contract, and upstream-policy specification for `darnstrom/daqp`.
Every claim, verification gate, and benchmark in `rattle_opt/` traces directly to a configuration recorded here.

## 1. Repository & Upstream Policy

| Field | Value | Source |
|---|---|---|
| **Upstream repository** | `https://github.com/darnstrom/daqp` | `git remote -v` |
| **Scratchpad fork** | `https://github.com/offlineartisan/daqp` (`origin`) | `git remote -v` |
| **License (root & per-file)** | **MIT License** (Copyright (c) 2022 Daniel Arnström). No copyleft dependencies; optional `DAQP_MULTISTAGE` links BLASFEO (BSD-2-Clause, OFF by default). `rattle-opt` is permissive-compatible. | `LICENSE`, `CMakeLists.txt` |
| **PR base branch** | `master` (`upstream/master` at `512bda31ac10e77bc723dff024b886df6c01485c`) | `git branch -r`, `.github/workflows/*.yml` |
| **AI policy** | AI-friendly; `.github/copilot-instructions.md` is present and actively maintained. No issue-first gate. | `.github/copilot-instructions.md` |
| **C standard & conventions** | C99/C11 library-free C (C++ compatible via `extern "C"` in headers); `c_float` (`double` by default, `float` under `-DDAQP_SINGLE_PRECISION`); `daqp_` snake_case functions, `DAQP_` UPPER_CASE macros, `DAQP` PascalCase types. | `.github/copilot-instructions.md`, `include/types.h` |
| **Warning flags** | `-O3 -Wall -Wextra` (CMake default) | `CMakeLists.txt:102` |
| **Formatter** | No `.clang-format` enforced in CI; match surrounding 4-space indentation and compact style of `include/factorization.h` and `src/factorization.c`. | `include/factorization.h`, `src/factorization.c` |
| **Scratchpad isolation** | All Rattle `.rt`, `.antt`, Bazel, harness, and ledger files stay strictly on local branch `rattle-opt` under `rattle_opt/`. Upstream PR topic branch `perf/factorization-dot-simd` off `upstream/master` contains zero Rattle/Bazel files. | Workflow policy |

### Work in Flight (Open & Recently Merged PRs)

Checked via `gh pr list --repo darnstrom/daqp --state all --limit 15`:
- **Open PRs:** `#304` (Python strided copy), `#303` (soft constraints warm start), `#302` (Python LP `H=None`), `#301` (CI triggers), `#300` (LP violated solutions), `#296` (proximal unbounded), `#294` (shared slacks in `src/factorization.c`), `#290` (verbose mode). **Zero open PRs touch `include/factorization.h`.**
- **Recently merged relevant PRs:**
  - `#286` (`83d5d53`, Dec 16 2026): "Faster triangular solves and violation scan" — added 4-row blocked `daqp_solve_L` in `src/factorization.c` and early exit in `daqp_add_infeasible`.
  - `#298` (`3b7f83e`, Dec 22 2026): "Faster removal in the LDL factorization" — optimized `daqp_update_LDL_remove` in `src/factorization.c`.
  - `#299` (`512bda3`, Dec 25 2026): "Multistage: add several violated constraints per iteration".
  - Optimizing `daqp_dot_inline` and `daqp_M_times` in `include/factorization.h` is directly aligned with the maintainer's active performance series and avoids conflict with `#294` on `src/factorization.c`.

## 2. Intended Execution Environments & Build Matrix

| Target / Build | Hot-Path Backend | Compiler / Arch | Default FP Contraction | Stack Constraints | Verification Method |
|---|---|---|---|---|---|
| **Default CMake Release (`NATIVE_OPTIMIZATION=OFF`, `FASTER_MATH=ON`, `double`)** | `include/factorization.h` (`daqp_M_times`, `daqp_dot_inline`) | GCC 16.2.1 & Clang 23.1.5 / x86-64 (generic SSE2 baseline) | OFF on generic x86-64; ON inside `target("avx2,fma")` dispatched helper | Embedded-friendly; `daqp_compute_Mu` baseline 56 B | **Run natively** (CTest, ASan+UBSan, FFI parity, pinned CPU-0 benchmark) |
| **Native CMake Release (`NATIVE_OPTIMIZATION=ON`, `FASTER_MATH=ON`, `double`)** | `include/factorization.h` (`-march=native`, AVX-512 on Zen 4 / AVX2+FMA on Haswell–Zen 3) | GCC 16.2.1 & Clang 23.1.5 / x86-64 | ON (`-march=native` enables FMA) | Same (`< 1 KB`) | **Run natively** (CTest, pinned CPU-0 benchmark) |
| **Single precision (`-DDAQP_SINGLE_PRECISION`)** | `include/factorization.h` (`c_float = float`) | GCC 16.2.1 & Clang 23.1.5 / x86-64 | Same as above | Same | **Run natively** (CTest + unit tests) |
| **Strict IEEE-754 (`-DFASTER_MATH=OFF`, `-ffp-contract=off`)** | `include/factorization.h` | GCC 16.2.1 / x86-64 | OFF | Same | **Run natively** (CTest + parity) |
| **Python wheels (`interfaces/daqp-python/setup.py`) & Julia JLL** | `include/factorization.h` (`-O3 -fassociative-math -fno-signed-zeros -fno-trapping-math`, NO `-march=native`) | GCC/Clang/MSVC across x86-64 & aarch64 | Target-dependent | Same | Covered by default x86-64 build + ARM64 emulation |
| **ARM64 Linux / macOS (`aarch64`)** | Portable C path in `include/factorization.h` | `zig cc -target aarch64-linux-musl -O3` (default FMA ON & `-ffp-contract=off`) | ON by default on ARM64 Clang/LLVM | Embedded/desktop | **Run under `qemu-aarch64-static`** (correctness & FP-contraction parity only; no ARM speed claims) |
| **Codegen / Embedded (`codegen/codegen.c`)** | Self-contained C library | Cross compilers | Target-dependent | Tight (`< 1 KB` per frame) | `gcc -O3 -fstack-usage` audit |

## 3. Configuration Options

| Option | Default | Effect on Output | Effect on Speed / Memory | Upstream Tests |
|---|---|---|---|---|
| `FASTER_MATH` | `ON` | Enables `-fassociative-math -fno-signed-zeros -fno-trapping-math` (allows FP reassociation) | Allows auto-vectorization of reductions | Default CI builds |
| `NATIVE_OPTIMIZATION` | `OFF` | Enables `-march=native` / `-mcpu=native` (enables FMA & wider SIMD) | Unlocks AVX2/AVX-512/FMA when ON | Optional; OFF in default CMake & wheels |
| `DAQP_SINGLE_PRECISION` | `OFF` (`double`) | Switches `c_float` from `double` to `float` | Halves memory traffic, doubles SIMD lane count | Compile-time macro (`include/types.h`) |
| `PROFILING` | `ON` | Populates `DAQPResult.solve_time`/`setup_time` | Minor timer overhead around solves | Default CI builds |
| `SOFT_WEIGHTS` | `ON` | Per-constraint soft weights | Small workspace arrays when allocated | `SoftDuplicates`, `ZeroRow` |
| `DAQP_MULTISTAGE` | `OFF` (unless `blasfeo` target exists) | Uses `DAQPMOperator` implicit `M` via BLASFEO | Bypasses dense `daqp_M_times` when `Mop != NULL` | `ci_multistage.yml` |

## 4. Shipped-Build Impact Truth Table

| Function (`include/factorization.h`) | Callers | Executes in Shipped Builds? | Bypassed When? |
|---|---|---|---|
| `daqp_M_times` | `daqp_compute_Mu` (`src/auxiliary.c:369`, called every dual active-set iteration in `daqp_add_infeasible`); `daqp_update_d` (`src/utils.c:772`, called on setup & bound updates) | **YES — all dense QP / MIQP / HiQP / AVI builds** (C, C++/Eigen, Python, Julia, MATLAB) | Bypassed only when `work->Mop != NULL` (multistage BLASFEO) or `work->Mu == NULL` |
| `daqp_dot_inline` | `daqp_M_times` tail rows (`include/factorization.h:54`); `daqp_add_infeasible` simple bounds (`src/auxiliary.c:260`) & unbatched fallback (`src/auxiliary.c:287`); `daqp_solve_Lt` (`src/auxiliary.c:540`); `daqp_extract_result` / constraint eval (`src/api.c:783`) | **YES — all builds** | None (always compiled inline) |

## 5. Numerical Contract (Regime C)

- **Regime:** **Regime C** (IEEE-754 binary64/binary32 floating-point reassociation + fused multiply-add).
- **Rationale:** Upstream DAQP compiles with `-fassociative-math -fno-signed-zeros -fno-trapping-math` (`FASTER_MATH=ON`) by default, already uses 4-way reassociated dot products in `src/factorization.c:dot_row`, and uses iterative dual active-set tolerances (`primal_tol = 1e-6`, `dual_tol = 1e-12`).
- **Two references:**
  1. **Compatibility reference (frozen oracle):** Unmodified upstream `512bda3` `daqp_dot_inline`, `daqp_M_times`, and full QP solves (`daqp_solve`). Under Regime C, AVX2+FMA and 4-way unrolling match upstream within expected IEEE-754 rounding error ($\le O(n \cdot \varepsilon_{\text{mach}} \cdot \|a\|_2 \|b\|_2)$).
  2. **Independent accuracy reference:** Exact rational arithmetic (`fractions.Fraction` in Python) computed on the exact same binary64 inputs. FMA reduces rounding steps per term from 2 to 1, generally matching or improving accuracy relative to the exact rational dot product.
- **Rattle proof contract (`rattle_opt/`):**
  - `daqp_base`: exact IEEE-754 binary64 model (`fir_mac64`, `dot_seq64`) tied to exact rational `dsp_core::dot_seq_q`.
  - `daqp_opt`: lane-exact AVX2+FMA `f64x4` model (`load_f64x4`, `store_f64x4`, `fir_mac_fma_f64x4`, `fir_mac_fma64`, `dot4_fma64`, `dot4_fma_f64x4`), proved algebraically equivalent over $\mathbb{Q}$ to `dot_seq_q` via `dsp_core::dot_4way_eq_seq_q` (including tail $n = 4b + r, r < 4$), plus `Near`/`Estimate` forward-error bound (`dot4_fma64_near`).

## 6. Stack Frame Budget

Measured baseline with `gcc -O3 -fassociative-math -fno-signed-zeros -fno-trapping-math -Iinclude -Icodegen -fstack-usage`:
- `daqp_compute_Mu`: **56 B** (static)
- `daqp_add_infeasible`: **112 B** (static)
- `daqp_update_d`: **56 B** (static)
- `daqp_solve_L`: **56 B** (static)
- `daqp_update_LDL_add`: **112 B** (static)
- `dot_row`: **8 B** (static)

**Gate:** Zero heap allocations, zero large stack scratch buffers; target delta $\le 256\text{ B}$ (well below the 8 KB warn / 32 KB hard fail thresholds).

## 7. Role of Rattle on Each Target

- **x86-64 Linux (this host):** Proved Rattle kernels (`daqp_base`, `daqp_opt`, `daqp_bridge` -> `libdaqp_rattle.so`) with 0 axioms and direct C FFI harness verifying parity and measuring the AVX2+FMA performance reference.
- **Native C backport (`perf/factorization-dot-simd`):** Zero Rattle dependencies; ships in `include/factorization.h` across x86-64, ARM64, and all compilers. Never described as "formally verified".
