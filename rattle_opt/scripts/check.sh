#!/usr/bin/env bash
# End-to-end reproducible verification script for DAQP rattlecage workflow.
# Runs on branch `rattle-opt` and checks both proved Rattle crates (`rattle_opt/`)
# and the clean native backport branch (`perf/factorization-dot-simd`).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
REPO_DIR="$(cd "$RO_DIR/.." && pwd)"

CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
TOPIC_REF="${DAQP_TOPIC_REF:-perf/factorization-dot-simd}"
UPSTREAM_REF="${DAQP_UPSTREAM_REF:-upstream/master}"
WORK_BASE="${HOME}/scratch/daqp-check-$$"
mkdir -p "$WORK_BASE/up_src" "$WORK_BASE/opt_src"
trap 'rm -rf "$WORK_BASE"' EXIT

echo "=== [1/8] Portable Rattle proofs, 0-axiom check, dup_scan, libdaqp_rattle.so ==="
(
    cd "$RO_DIR"
    bazel test --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$CACHE" @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
    bazel build --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$CACHE" //:daqp_bridge //:libdaqp_rattle.so
    mkdir -p build
    cp -f bazel-bin/libdaqp_rattle.so build/
    bazel shutdown
)
if grep -rnE '^[[:space:]]*(axiom|unproved)\b|proved[[:space:]]*=[[:space:]]*False|\badmit\b' \
    "$RO_DIR/base" "$RO_DIR/opt" "$RO_DIR/src" "$RO_DIR/proofs" \
    ${RATTLE_DSP:-$HOME/rattle}/proofs/dsp_core/specs \
    ${RATTLE_DSP:-$HOME/rattle}/proofs/dsp_core/lemmas \
    ${RATTLE_DSP:-$HOME/rattle}/proofs/dsp_core/proofs \
    ${RATTLE_DSP:-$HOME/rattle}/proofs/dsp_core/src; then
    echo "FAIL: found forbidden axiom/unproved token"
    exit 1
fi
echo "0-axiom check: PASS"
DUP_OUT="$(python3 ${RATTLE_DSP:-$HOME/rattle}/docs/dsp/tools/dup_scan.py --min 2 --extra "$RO_DIR")"
echo "$DUP_OUT"
if echo "$DUP_OUT" | grep -q "daqp_"; then
    echo "FAIL: duplicate declaration detected"
    exit 1
fi
UD2_COUNT="$(objdump -d "$RO_DIR/build/libdaqp_rattle.so" | awk '/<.*daqp_.*>:/,/^$/' | grep -c "ud2" || true)"
test "$UD2_COUNT" -eq 0
echo "libdaqp_rattle.so codegen: 0 ud2 traps"

echo "=== [2/8] Direct C FFI parity (strict upstream C vs rattle-base & rattle-opt) ==="
git -C "$REPO_DIR" archive "$UPSTREAM_REF" | tar -x -C "$WORK_BASE/up_src"
git -C "$REPO_DIR" archive "$TOPIC_REF"    | tar -x -C "$WORK_BASE/opt_src"

gcc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra \
    -I"$WORK_BASE/up_src/include" -I"$RO_DIR/include" \
    "$RO_DIR/harness/test_rattle_ffi.c" \
    -L"$RO_DIR/build" -Wl,-rpath,"$RO_DIR/build" -ldaqp_rattle -lm \
    -o "$WORK_BASE/test_ffi_strict"
"$WORK_BASE/test_ffi_strict" --strict-base

gcc -O3 -std=c11 -fassociative-math -fno-signed-zeros -fno-trapping-math -Wall -Wextra \
    -I"$WORK_BASE/opt_src/include" -I"$RO_DIR/include" \
    "$RO_DIR/harness/test_rattle_ffi.c" \
    -L"$RO_DIR/build" -Wl,-rpath,"$RO_DIR/build" -ldaqp_rattle -lm \
    -o "$WORK_BASE/test_ffi_backport"
"$WORK_BASE/test_ffi_backport"

echo "=== [3/8] Topic branch zero-Rattle leakage check ==="
if git -C "$REPO_DIR" ls-tree -r --name-only "$TOPIC_REF" | grep -E 'rattle_opt|\.rt$|\.antt$|BUILD\.bazel|MODULE\.bazel'; then
    echo "FAIL: Rattle/Bazel files leaked onto $TOPIC_REF"
    exit 1
fi
echo "Zero-Rattle leakage on $TOPIC_REF: PASS"

echo "=== [4/8] CTest matrix (GCC & Clang; default, native, strict, single-precision) ==="
run_cmake_ctest() {
    local name="$1"; shift
    cmake -S "$WORK_BASE/opt_src" -B "$WORK_BASE/b_$name" -DCMAKE_BUILD_TYPE=Release -DTEST=ON -DEIGEN=OFF "$@" >/dev/null
    cmake --build "$WORK_BASE/b_$name" -j"$(nproc)" >/dev/null
    ctest --test-dir "$WORK_BASE/b_$name" --output-on-failure | tail -n 2
}
run_cmake_ctest gcc_def   -DCMAKE_C_COMPILER=gcc
run_cmake_ctest gcc_nat   -DCMAKE_C_COMPILER=gcc   -DNATIVE_OPTIMIZATION=ON
run_cmake_ctest gcc_str   -DCMAKE_C_COMPILER=gcc   -DFASTER_MATH=OFF
run_cmake_ctest clang_def -DCMAKE_C_COMPILER=clang
run_cmake_ctest clang_nat -DCMAKE_C_COMPILER=clang -DNATIVE_OPTIMIZATION=ON

for cc in gcc clang; do
    cmake -S "$WORK_BASE/opt_src" -B "$WORK_BASE/b_${cc}_f32" -DCMAKE_BUILD_TYPE=Release -DTEST=ON -DEIGEN=OFF \
        -DCMAKE_C_COMPILER="$cc" -DCMAKE_C_FLAGS="-DDAQP_SINGLE_PRECISION" >/dev/null
    cmake --build "$WORK_BASE/b_${cc}_f32" --target daqp daqpstat factorization_dot_test -j"$(nproc)" >/dev/null
    ctest --test-dir "$WORK_BASE/b_${cc}_f32" -R FactorizationDot --output-on-failure | tail -n 2
done

echo "=== [5/8] ASan + UBSan (GCC & Clang) ==="
run_cmake_ctest gcc_san   -DCMAKE_C_COMPILER=gcc   -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
run_cmake_ctest clang_san -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"

echo "=== [6/8] Stack frame budget audit (gcc -O3 -fstack-usage) ==="
mkdir -p "$WORK_BASE/su_up" "$WORK_BASE/su_opt"
for f in src/factorization.c src/auxiliary.c src/utils.c src/api.c; do
    gcc -O3 -fassociative-math -fno-signed-zeros -fno-trapping-math -Wall -Wextra \
        -I"$WORK_BASE/up_src/include" -I"$WORK_BASE/up_src/codegen" -fstack-usage \
        -c "$WORK_BASE/up_src/$f" -o "$WORK_BASE/su_up/$(basename "$f" .c).o"
    gcc -O3 -fassociative-math -fno-signed-zeros -fno-trapping-math -Wall -Wextra \
        -I"$WORK_BASE/opt_src/include" -I"$WORK_BASE/opt_src/codegen" -fstack-usage \
        -c "$WORK_BASE/opt_src/$f" -o "$WORK_BASE/su_opt/$(basename "$f" .c).o"
done
python3 - "$WORK_BASE/su_up" "$WORK_BASE/su_opt" << 'PY'
import sys, pathlib
def read_su(d):
    out = {}
    for p in pathlib.Path(d).glob("*.su"):
        for line in p.read_text().splitlines():
            parts = line.split("\t")
            fn = parts[0].split(":")[-1]
            out[fn] = max(out.get(fn, 0), int(parts[1]))
    return out
u = read_su(sys.argv[1])
o = read_su(sys.argv[2])
for fn in sorted(set(u) | set(o)):
    du = u.get(fn, 0); do = o.get(fn, 0); delta = do - du
    if delta > 8192:
        print(f"FAIL stack budget exceeded: {fn} {du} -> {do} (+{delta})")
        sys.exit(1)
    if fn in ("daqp_compute_Mu", "daqp_add_infeasible", "daqp_update_d", "daqp_M_times_avx2_fma", "daqp_dot_avx2_fma"):
        print(f"  {fn:26s}: {du:4d} B -> {do:4d} B (delta {delta:+d} B)")
print("Stack frame audit: PASS")
PY

echo "=== [7/8] ARM64 cross-compile + QEMU emulation (default & -ffp-contract=off) ==="
SRCS="$WORK_BASE/opt_src/src/api.c $WORK_BASE/opt_src/src/auxiliary.c $WORK_BASE/opt_src/src/avi.c $WORK_BASE/opt_src/src/bnb.c $WORK_BASE/opt_src/src/daqp.c $WORK_BASE/opt_src/src/daqp_prox.c $WORK_BASE/opt_src/src/eq_elim.c $WORK_BASE/opt_src/src/factorization.c $WORK_BASE/opt_src/src/hierarchical.c $WORK_BASE/opt_src/src/presolve.c $WORK_BASE/opt_src/src/utils.c"
zig cc -target aarch64-linux-musl -O3 -std=c11 -fno-fast-math -I"$WORK_BASE/opt_src/include" \
    "$WORK_BASE/opt_src/test/factorization_dot_test.c" $SRCS -lm -o "$WORK_BASE/arm64_def"
zig cc -target aarch64-linux-musl -O3 -std=c11 -fno-fast-math -ffp-contract=off -I"$WORK_BASE/opt_src/include" \
    "$WORK_BASE/opt_src/test/factorization_dot_test.c" $SRCS -lm -o "$WORK_BASE/arm64_nc"
qemu-aarch64-static "$WORK_BASE/arm64_def"
qemu-aarch64-static "$WORK_BASE/arm64_nc"

echo "=== [8/8] Pinned CPU-0 multi-arm benchmark ==="
bash "$RO_DIR/scripts/bench.sh"
echo "ALL CHECKS PASSED."
