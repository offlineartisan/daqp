#!/usr/bin/env bash
# Pinned CPU-0 multi-arm benchmark for DAQP:
#   upstream-shipped (upstream/master) vs native-backport (perf/factorization-dot-simd)
#   vs rattle-base (FFI) vs rattle-opt (FFI)
# Covers BOTH default (NATIVE_OPTIMIZATION=OFF) and NATIVE_OPTIMIZATION=ON on GCC & Clang.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
REPO_DIR="$(cd "$RO_DIR/.." && pwd)"

UPSTREAM_REF="${DAQP_UPSTREAM_REF:-upstream/master}"
TOPIC_REF="${DAQP_TOPIC_REF:-perf/factorization-dot-simd}"
ROUNDS="${DAQP_BENCH_ROUNDS:-25}"
CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

WORK_BASE="${HOME}/scratch/daqp-bench-$$"
mkdir -p "$WORK_BASE/up_src" "$WORK_BASE/opt_src" "$WORK_BASE/bins"
trap 'rm -rf "$WORK_BASE"' EXIT

# Export exact upstream and topic trees without switching branches
git -C "$REPO_DIR" archive "$UPSTREAM_REF" | tar -x -C "$WORK_BASE/up_src"
git -C "$REPO_DIR" archive "$TOPIC_REF"    | tar -x -C "$WORK_BASE/opt_src"

# Ensure libdaqp_rattle.so is available
if [ ! -f "$RO_DIR/build/libdaqp_rattle.so" ]; then
    mkdir -p "$RO_DIR/build"
    if [ -f "$RO_DIR/bazel-bin/libdaqp_rattle.so" ]; then
        cp -f "$RO_DIR/bazel-bin/libdaqp_rattle.so" "$RO_DIR/build/"
    else
        (cd "$RO_DIR" && bazel build --disk_cache="$CACHE" //:libdaqp_rattle.so && cp -f bazel-bin/libdaqp_rattle.so build/ && bazel shutdown)
    fi
fi

echo "================================================================================"
echo "DAQP Pinned CPU-0 Multi-Arm Benchmark (rounds=$ROUNDS)"
echo "Host: $(uname -srm) | CPU: $(lscpu | awk -F: '/Model name/{gsub(/^ +/,"",$2); print $2; exit}')"
echo "Upstream ref: $UPSTREAM_REF ($(git -C "$REPO_DIR" rev-parse --short "$UPSTREAM_REF"))"
echo "Topic ref:    $TOPIC_REF ($(git -C "$REPO_DIR" rev-parse --short "$TOPIC_REF"))"
echo "================================================================================"

run_suite() {
    local cc="$1"
    local mode="$2" # default or native
    local cmake_extra=()
    local cflags=("-O3" "-std=c11" "-fassociative-math" "-fno-signed-zeros" "-fno-trapping-math" "-Wall" "-Wextra")
    if [ "$mode" = "native" ]; then
        cmake_extra+=("-DNATIVE_OPTIMIZATION=ON")
        cflags+=("-march=native")
    else
        cmake_extra+=("-DNATIVE_OPTIMIZATION=OFF")
    fi

    local b_up="$WORK_BASE/b_up_${cc}_${mode}"
    local b_opt="$WORK_BASE/b_opt_${cc}_${mode}"
    cmake -S "$WORK_BASE/up_src"  -B "$b_up"  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$cc" -DTEST=OFF -DEIGEN=OFF "${cmake_extra[@]}" >/dev/null
    cmake --build "$b_up"  --target daqpstat -j"$(nproc)" >/dev/null
    cmake -S "$WORK_BASE/opt_src" -B "$b_opt" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$cc" -DTEST=OFF -DEIGEN=OFF "${cmake_extra[@]}" >/dev/null
    cmake --build "$b_opt" --target daqpstat -j"$(nproc)" >/dev/null

    local with_rattle_flag=()
    local rattle_link=()
    local run_rattle_arg=()
    if [ "$cc" = "gcc" ] && [ "$mode" = "default" ]; then
        with_rattle_flag=("-DWITH_RATTLE" "-I$RO_DIR/include")
        rattle_link=("-L$RO_DIR/build" "-Wl,-rpath,$RO_DIR/build" "-ldaqp_rattle")
        run_rattle_arg=("--with-rattle")
    fi

    "$cc" "${cflags[@]}" "${with_rattle_flag[@]}" \
        -I"$WORK_BASE/up_src/include" "$RO_DIR/harness/bench_rattle_ffi.c" "$b_up/libdaqpstat.a" \
        "${rattle_link[@]}" -lm -o "$WORK_BASE/bins/bench_up_${cc}_${mode}"

    "$cc" "${cflags[@]}" \
        -I"$WORK_BASE/opt_src/include" "$RO_DIR/harness/bench_rattle_ffi.c" "$b_opt/libdaqpstat.a" \
        -lm -o "$WORK_BASE/bins/bench_opt_${cc}_${mode}"

    echo ""
    echo "--- Compiler: $($cc --version | head -n 1) | Mode: $mode (NATIVE_OPTIMIZATION=$([ "$mode" = native ] && echo ON || echo OFF)) ---"
    local out_up out_opt
    out_up="$(taskset -c 0 "$WORK_BASE/bins/bench_up_${cc}_${mode}" --arm upstream-shipped --rounds "$ROUNDS" "${run_rattle_arg[@]}")"
    out_opt="$(taskset -c 0 "$WORK_BASE/bins/bench_opt_${cc}_${mode}" --arm native-backport --rounds "$ROUNDS")"
    printf '%s\n%s\n' "$out_up" "$out_opt"

    python3 - "$out_up" "$out_opt" << 'PY'
import sys
def parse(line):
    d = {}
    for tok in line.split():
        k, v = tok.split("=", 1)
        d[k] = v
    return d
up_lines = [parse(l) for l in sys.argv[1].splitlines() if l.startswith("ARM=")]
opt_line = parse(sys.argv[2].splitlines()[0])
base = up_lines[0]
metrics = ["dot64_ns", "mv64x32_ns", "mv256x64_ns", "mv256x64_acc_ns", "qp32x128_us", "qp64x256_us"]
print("Speedup vs upstream-shipped:")
for arm in [opt_line] + up_lines[1:]:
    parts = []
    for m in metrics:
        if arm[m] == "N/A":
            parts.append(f"{m}=N/A")
        else:
            ratio = float(base[m]) / float(arm[m])
            parts.append(f"{m}={ratio:.2f}x")
    print(f"  {arm['ARM']:18s}: " + "  ".join(parts))
PY
}

run_suite gcc default
run_suite clang default
run_suite gcc native
run_suite clang native
