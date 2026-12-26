# DAQP Flow Ledger (`rattle_opt/FLOW_LEDGER.md`)

- **Upstream repo:** `https://github.com/darnstrom/daqp` (MIT License)
- **Fork remote (`origin`):** `https://github.com/offlineartisan/daqp`
- **Base commit:** `upstream/master` @ `512bda31ac10e77bc723dff024b886df6c01485c`
- **Branches:**
  - `rattle-opt`: Rattle proofs, Bazel workspace, FFI harness, scripts, ledger, PR draft
  - `perf/factorization-dot-simd`: Clean zero-Rattle native C optimization + tests off `upstream/master`
- **Target sheet:** [`TARGET_SHEET.md`](TARGET_SHEET.md)
- **Contract:** Regime C (IEEE-754 binary64/binary32 reassociation + FMA; algebraic equivalence over $\mathbb{Q}$ via `dsp_core::dot_4way_eq_seq_q` + `Near`/`Estimate` forward-error bounds)
- **Host measured:** Linux x86-64, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, FMA, AVX-512), GCC 16.2.1, Clang 23.1.5, Zig 0.17.1 (`aarch64-linux-musl`), QEMU 11.1.3 (`qemu-aarch64-static`).

## 1. Step 1: Baseline Oracle, Policy & Shipped Measurements (`512bda3`)

- **Policy check (`rattlecage-pr` §1):**
  - Effective license: MIT (repo root `LICENSE` + all headers/sources; no copyleft files). `rattle-opt` is permissive-compatible.
  - AI policy: `.github/copilot-instructions.md` present ("DAQP – Copilot Instructions"); AI-friendly repository.
  - Issue-first rule: None.
  - Base branch: `master`. No PR template file in `.github/`.
  - Required tests: CTest C suites (`6/6` pass in `0.15s` on baseline) + Eigen/Python/Julia CI workflows.
  - Open PR conflicts: None on `include/factorization.h` (PR #294 touches `src/factorization.c` for shared slacks).
- **Baseline oracle hashes (`512bda3`, deterministic LCG inputs `0..33` and `256x64`):**
  - Default (`-O3 -fassociative-math -fno-signed-zeros -fno-trapping-math`, `NATIVE_OPTIMIZATION=OFF`): `dot=2c8f925d3eebf6c1`, `mv_assign=9c7a5febfa3be66c`, `mv_accum=bfa51010bd3af571`
  - Strict (`-O3 -fno-fast-math -ffp-contract=off`): `dot=15ec1e4e0b3eb9b0`, `mv_assign=0346249443985b85`, `mv_accum=81fcddfdf65e93ff`
  - Native (`-O3 -march=native -fassociative-math -fno-signed-zeros -fno-trapping-math`): `dot=c7a9ff7cef015323`, `mv_assign=12a24ee06e68a826`, `mv_accum=e9cc3c3a0bcb63be`
- **Baseline pinned CPU-0 microbenchmark (`taskset -c 0`, 25 rounds median, GCC 16.2.1):**
  - Default (`NATIVE_OPTIMIZATION=OFF`, SSE2): `M_times(256x64)` = `1756.0 ns`, `M_times(64x32)` = `177.2 ns`, `dot(64)` = `10.92 ns`
  - Native (`NATIVE_OPTIMIZATION=ON`, AVX-512): `M_times(256x64)` = `1011.4 ns`, `M_times(64x32)` = `104.1 ns`, `dot(64)` = `3.90 ns`
  - Strict (`FASTER_MATH=OFF`, `-ffp-contract=off`): `M_times(256x64)` = `2563.5 ns`, `M_times(64x32)` = `297.7 ns`, `dot(64)` = `22.23 ns`
- **Jev proof match:** Live scout score `cov=1.56` (`csr_dot_linalg`, `p=0.93`, `head=2.69`); matched `@rattle_dsp_proofs//dsp_core` primitives: `fir_mac64`, `fir_mac_fma64`, `fir_mac_fma_f64x4`, `dot4_fma64`, `dot4_fma_f64x4`, `load_f64x4`, `store_f64x4`, `dot_seq_q`, `dot_lane4_q`, `dot_4way_eq_seq_q`, `Near`/`Estimate`. Local CLI run hit a body-lookup parser error on `pub fn load_f64x4`, so `@rattle_dsp_proofs//dsp_core` was also inspected directly.

## 2. Step 2 & 3: Portable Rattle Proofs (`rattle_opt/base`, `rattle_opt/opt`, `daqp_bridge`)

_(To be populated after Bazel verification, dup scan, planted-bug check, and FFI parity.)_

## 3. Step 4: Native C Backport & Multi-Target Verification (`perf/factorization-dot-simd`)

_(To be populated after implementation, test matrix, sanitizers, stack audit, QEMU, planted-bug check, cost, and pinned benchmarks.)_
