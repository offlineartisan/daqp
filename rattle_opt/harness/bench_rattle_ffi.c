/* Pinned CPU-0 multi-arm benchmark harness for DAQP `daqp_dot_inline`, `daqp_M_times`,
 * and full dense QP solves (`daqp_solve`).
 *
 * Compiled twice by `rattle_opt/scripts/bench.sh`:
 *   - once against unmodified upstream `include/factorization.h` (`--arm-name upstream-shipped`),
 *     plus `rattle-base` and `rattle-opt` via `libdaqp_rattle.so` (`--with-rattle`)
 *   - once against the native C backport `include/factorization.h` (`--arm-name native-backport`)
 */
#define _POSIX_C_SOURCE 200809L
#include "factorization.h"
#include "api.h"
#include "utils.h"
#ifdef WITH_RATTLE
#include "daqp_rattle.h"
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t lcg_state = 0x123456789abcdef0ULL;
static double next_val(void) {
    lcg_state = lcg_state * 6364136223846793005ULL + 1442695040888963407ULL;
    int64_t s = (int64_t)(lcg_state >> 11) - (1LL << 52);
    return (double)s * (1.0 / (double)(1LL << 52));
}

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static c_float call_dot_dyn(const c_float *v1, const c_float *v2, int n) {
    return daqp_dot_inline(v1, v2, n);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static void call_m_times_dyn(const c_float *M, const c_float *x, int rows, int n,
                             c_float *y, c_float *y2) {
    daqp_M_times(M, x, rows, n, y, y2);
}

static double median_of(double *arr, int n) {
    qsort(arr, (size_t)n, sizeof(double), cmp_double);
    return arr[n / 2];
}

/* Build a deterministic feasible, non-trivial dense QP (n vars, m general constraints)
 * whose active-set path performs dozens of `daqp_compute_Mu` calls. */
static double bench_qp_solve(int n, int m_gen, int rounds) {
    int ms = n;
    int m = ms + m_gen;
    c_float *H = (c_float *)calloc((size_t)n * n, sizeof(c_float));
    c_float *f = (c_float *)malloc((size_t)n * sizeof(c_float));
    c_float *A = (c_float *)malloc((size_t)m_gen * n * sizeof(c_float));
    c_float *bu = (c_float *)malloc((size_t)m * sizeof(c_float));
    c_float *bl = (c_float *)malloc((size_t)m * sizeof(c_float));
    int *sense = (int *)calloc((size_t)m, sizeof(int));

    lcg_state = 0x9e3779b97f4a7c15ULL ^ (uint64_t)(n * 1009 + m_gen);
    /* SPD Hessian H = B'B / n + 2*I */
    c_float *B = (c_float *)malloc((size_t)n * n * sizeof(c_float));
    for (int i = 0; i < n * n; i++) B[i] = (c_float)next_val();
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            double s = (i == j) ? 2.0 : 0.0;
            for (int k = 0; k < n; k++) s += (double)B[k * n + i] * (double)B[k * n + j] / n;
            H[i * n + j] = (c_float)s;
        }
        f[i] = (c_float)(2.5 * next_val());
        bl[i] = (c_float)-1.5;
        bu[i] = (c_float)1.5;
    }
    for (int i = 0; i < m_gen; i++) {
        for (int j = 0; j < n; j++) A[i * n + j] = (c_float)next_val();
        bl[ms + i] = (c_float)(-0.35 - 0.5 * fabs(next_val()));
        bu[ms + i] = (c_float)(0.35 + 0.5 * fabs(next_val()));
    }
    free(B);

    DAQPProblem qp = {n, m, ms, H, f, A, bu, bl, sense, NULL, 0, 0};
    DAQPWorkspace work = {0};
    DAQPResult res = {0};
    c_float *x = (c_float *)malloc((size_t)n * sizeof(c_float));
    c_float *lam = (c_float *)malloc((size_t)m * sizeof(c_float));
    res.x = x;
    res.lam = lam;

    if (setup_daqp(&qp, &work, NULL) < 0) {
        fprintf(stderr, "setup_daqp failed for (%d, %d)\n", n, m_gen);
        exit(2);
    }

    /* Warmup */
    for (int w = 0; w < 5; w++) {
        for (int i = 0; i < m; i++) sense[i] = 0;
        daqp_update_ldp(DAQP_UPDATE_sense, &work, &qp);
        daqp_solve(&res, &work);
    }

    const int reps = 20;
    double *times = (double *)malloc((size_t)rounds * sizeof(double));
    volatile c_float sink = 0;
    for (int r = 0; r < rounds; r++) {
        double t0 = now_ns();
        for (int k = 0; k < reps; k++) {
            for (int i = 0; i < m; i++) work.sense[i] = 0;
            work.n_active = 0;
            work.reuse_ind = 0;
            daqp_solve(&res, &work);
            sink += res.fval;
        }
        double t1 = now_ns();
        times[r] = (t1 - t0) / (double)reps;
    }
    double med_us = median_of(times, rounds) / 1000.0;
    (void)sink;

    free(times); free(x); free(lam);
    free_daqp_workspace(&work); free_daqp_ldp(&work);
    free(H); free(f); free(A); free(bu); free(bl); free(sense);
    return med_us;
}

int main(int argc, char **argv) {
    const char *arm = "c";
    int rounds = 25;
    int run_rattle = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--arm") == 0 && i + 1 < argc) arm = argv[++i];
        else if (strcmp(argv[i], "--rounds") == 0 && i + 1 < argc) rounds = atoi(argv[++i]);
        else if (strcmp(argv[i], "--with-rattle") == 0) run_rattle = 1;
    }

    const int R = 256, N = 64;
    double *M = (double *)malloc((size_t)R * N * sizeof(double));
    double *x = (double *)malloc((size_t)N * sizeof(double));
    double *y = (double *)malloc((size_t)R * sizeof(double));
    double *y2 = (double *)malloc((size_t)R * sizeof(double));
    lcg_state = 0x123456789abcdef0ULL;
    for (int i = 0; i < R * N; i++) M[i] = next_val();
    for (int i = 0; i < N; i++) x[i] = next_val();
    for (int i = 0; i < R; i++) { y[i] = 0.25; y2[i] = -0.5; }

    double *times = (double *)malloc((size_t)rounds * sizeof(double));
    volatile double sink = 0;

    /* 1. Native C arm (dynamic-shape noinline calls matching daqp_compute_Mu) */
    for (int w = 0; w < 200; w++) call_m_times_dyn(M, x, R, N, y, NULL);

    for (int r = 0; r < rounds; r++) {
        double t0 = now_ns();
        double acc = 0;
        for (int k = 0; k < 20000; k++) acc += call_dot_dyn(M + (k & 255) * N, x, N);
        times[r] = (now_ns() - t0) / 20000.0;
        sink += acc;
    }
    double c_dot64 = median_of(times, rounds);

    for (int r = 0; r < rounds; r++) {
        double t0 = now_ns();
        for (int k = 0; k < 2000; k++) { call_m_times_dyn(M, x, 64, 32, y, NULL); x[0] += 1e-12; }
        times[r] = (now_ns() - t0) / 2000.0;
        sink += y[0];
    }
    double c_mv64x32 = median_of(times, rounds);

    for (int r = 0; r < rounds; r++) {
        double t0 = now_ns();
        for (int k = 0; k < 500; k++) { call_m_times_dyn(M, x, 256, 64, y, NULL); x[0] += 1e-12; }
        times[r] = (now_ns() - t0) / 500.0;
        sink += y[0];
    }
    double c_mv256x64 = median_of(times, rounds);

    for (int r = 0; r < rounds; r++) {
        double t0 = now_ns();
        for (int k = 0; k < 500; k++) { call_m_times_dyn(M, x, 256, 64, y, y2); x[0] += 1e-12; }
        times[r] = (now_ns() - t0) / 500.0;
        sink += y2[0];
    }
    double c_mv256x64_acc = median_of(times, rounds);

    double c_qp32 = bench_qp_solve(32, 128, rounds);
    double c_qp64 = bench_qp_solve(64, 256, rounds);

    printf("ARM=%s dot64_ns=%.2f mv64x32_ns=%.1f mv256x64_ns=%.1f mv256x64_acc_ns=%.1f qp32x128_us=%.2f qp64x256_us=%.2f\n",
           arm, c_dot64, c_mv64x32, c_mv256x64, c_mv256x64_acc, c_qp32, c_qp64);

#ifdef WITH_RATTLE
    if (run_rattle) {
        size_t mlen = (size_t)R * N;
        /* rattle-base */
        for (int w = 0; w < 200; w++) daqp_rattle_m_times_base(M, mlen, x, N, R, N, y, R);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            double acc = 0;
            for (int k = 0; k < 20000; k++)
                acc += daqp_rattle_dot_base(M + (k & 255) * N, N, x, N, N);
            times[r] = (now_ns() - t0) / 20000.0;
            sink += acc;
        }
        double rb_dot64 = median_of(times, rounds);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            for (int k = 0; k < 2000; k++) { daqp_rattle_m_times_base(M, mlen, x, N, 64, 32, y, R); x[0] += 1e-12; }
            times[r] = (now_ns() - t0) / 2000.0;
            sink += y[0];
        }
        double rb_mv64x32 = median_of(times, rounds);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            for (int k = 0; k < 500; k++) { daqp_rattle_m_times_base(M, mlen, x, N, 256, 64, y, R); x[0] += 1e-12; }
            times[r] = (now_ns() - t0) / 500.0;
            sink += y[0];
        }
        double rb_mv256x64 = median_of(times, rounds);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            for (int k = 0; k < 500; k++) { daqp_rattle_m_times_accum_base(M, mlen, x, N, 256, 64, y, R, y2, R); x[0] += 1e-12; }
            times[r] = (now_ns() - t0) / 500.0;
            sink += y2[0];
        }
        double rb_mv256x64_acc = median_of(times, rounds);
        printf("ARM=rattle-base dot64_ns=%.2f mv64x32_ns=%.1f mv256x64_ns=%.1f mv256x64_acc_ns=%.1f qp32x128_us=N/A qp64x256_us=N/A\n",
               rb_dot64, rb_mv64x32, rb_mv256x64, rb_mv256x64_acc);

        /* rattle-opt */
        for (int w = 0; w < 200; w++) daqp_rattle_m_times_opt(M, mlen, x, N, R, N, y, R);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            double acc = 0;
            for (int k = 0; k < 20000; k++)
                acc += daqp_rattle_dot_opt(M + (k & 255) * N, N, x, N, N);
            times[r] = (now_ns() - t0) / 20000.0;
            sink += acc;
        }
        double ro_dot64 = median_of(times, rounds);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            for (int k = 0; k < 2000; k++) { daqp_rattle_m_times_opt(M, mlen, x, N, 64, 32, y, R); x[0] += 1e-12; }
            times[r] = (now_ns() - t0) / 2000.0;
            sink += y[0];
        }
        double ro_mv64x32 = median_of(times, rounds);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            for (int k = 0; k < 500; k++) { daqp_rattle_m_times_opt(M, mlen, x, N, 256, 64, y, R); x[0] += 1e-12; }
            times[r] = (now_ns() - t0) / 500.0;
            sink += y[0];
        }
        double ro_mv256x64 = median_of(times, rounds);
        for (int r = 0; r < rounds; r++) {
            double t0 = now_ns();
            for (int k = 0; k < 500; k++) { daqp_rattle_m_times_accum_opt(M, mlen, x, N, 256, 64, y, R, y2, R); x[0] += 1e-12; }
            times[r] = (now_ns() - t0) / 500.0;
            sink += y2[0];
        }
        double ro_mv256x64_acc = median_of(times, rounds);
        printf("ARM=rattle-opt dot64_ns=%.2f mv64x32_ns=%.1f mv256x64_ns=%.1f mv256x64_acc_ns=%.1f qp32x128_us=N/A qp64x256_us=N/A\n",
               ro_dot64, ro_mv64x32, ro_mv256x64, ro_mv256x64_acc);
    }
#else
    (void)run_rattle;
#endif

    (void)sink;
    free(times); free(M); free(x); free(y); free(y2);
    return 0;
}
