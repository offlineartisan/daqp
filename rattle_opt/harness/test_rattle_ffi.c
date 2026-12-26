/* Direct C FFI parity harness: compares DAQP C (`include/factorization.h`)
 * against proved Rattle kernels in `libdaqp_rattle.so` (`daqp_base` and `daqp_opt`),
 * and optionally emits inputs/outputs for exact-rational verification in Python.
 */
#include "factorization.h"
#include "daqp_rattle.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t lcg_state = 0x123456789abcdef0ULL;
static double next_val(void) {
    lcg_state = lcg_state * 6364136223846793005ULL + 1442695040888963407ULL;
    int64_t s = (int64_t)(lcg_state >> 11) - (1LL << 52);
    return (double)s * (1.0 / (double)(1LL << 52));
}

static uint64_t f64_bits(double x) {
    uint64_t u;
    memcpy(&u, &x, sizeof(u));
    return u;
}

static uint64_t ulp_diff(double a, double b) {
    if (a == 0.0 && b == 0.0) return 0;
    int64_t ia = (int64_t)f64_bits(a);
    int64_t ib = (int64_t)f64_bits(b);
    if (ia < 0) ia = (int64_t)0x8000000000000000ULL - ia;
    if (ib < 0) ib = (int64_t)0x8000000000000000ULL - ib;
    return (uint64_t)(ia > ib ? ia - ib : ib - ia);
}

int main(int argc, char **argv) {
    int strict_c_vs_base = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--strict-base") == 0) strict_c_vs_base = 1;
    }

    int failures = 0;
    double max_abs_opt_vs_base = 0.0;
    uint64_t max_ulp_c_vs_base = 0;
    double max_abs_c_vs_base = 0.0;

    /* 1. Dot product lengths 0..33 plus 64, 127, 128, 255, 256 */
    const int test_lens[] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
        64, 127, 128, 255, 256
    };
    const int n_lens = (int)(sizeof(test_lens) / sizeof(test_lens[0]));

    double v1[256], v2[256];
    lcg_state = 0x123456789abcdef0ULL;
    for (int i = 0; i < 256; i++) {
        v1[i] = next_val();
        v2[i] = next_val();
    }

    for (int ti = 0; ti < n_lens; ti++) {
        int n = test_lens[ti];
        double c_val = daqp_dot_inline(v1, v2, n);
        double rb_val = daqp_rattle_dot_base(v1, 256, v2, 256, (size_t)n);
        double ro_val = daqp_rattle_dot_opt(v1, 256, v2, 256, (size_t)n);

        uint64_t u_cb = ulp_diff(c_val, rb_val);
        double d_cb = fabs(c_val - rb_val);
        double d_ob = fabs(ro_val - rb_val);
        if (u_cb > max_ulp_c_vs_base) max_ulp_c_vs_base = u_cb;
        if (d_cb > max_abs_c_vs_base) max_abs_c_vs_base = d_cb;
        if (d_ob > max_abs_opt_vs_base) max_abs_opt_vs_base = d_ob;

        double tol = 1e-12 * (n > 0 ? (double)n : 1.0);
        if (strict_c_vs_base && u_cb != 0) {
            fprintf(stderr, "FAIL strict C vs rattle-base dot(n=%d): ulp=%llu diff=%.3e\n",
                    n, (unsigned long long)u_cb, d_cb);
            failures++;
        }
        if (d_cb > tol || d_ob > tol) {
            fprintf(stderr, "FAIL dot(n=%d): c=%.17g rb=%.17g ro=%.17g\n",
                    n, c_val, rb_val, ro_val);
            failures++;
        }
    }

    /* 2. M_times (both assign y2==NULL and accum y2!=NULL) across edge & large shapes */
    const int shapes[][2] = {
        {0, 0}, {0, 5}, {1, 0}, {1, 1}, {1, 4}, {1, 7},
        {2, 5}, {3, 13}, {4, 4}, {4, 5}, {5, 1}, {5, 4}, {5, 9},
        {7, 17}, {15, 31}, {16, 32}, {33, 33}, {64, 32}, {128, 32}, {256, 64}
    };
    const int n_shapes = (int)(sizeof(shapes) / sizeof(shapes[0]));

    double *M = (double *)malloc(256 * 64 * sizeof(double));
    double *x = (double *)malloc(64 * sizeof(double));
    double *yc = (double *)malloc(256 * sizeof(double));
    double *y2c = (double *)malloc(256 * sizeof(double));
    double *yrb = (double *)malloc(256 * sizeof(double));
    double *y2rb = (double *)malloc(256 * sizeof(double));
    double *yro = (double *)malloc(256 * sizeof(double));
    double *y2ro = (double *)malloc(256 * sizeof(double));
    for (int i = 0; i < 256 * 64; i++) M[i] = next_val();
    for (int i = 0; i < 64; i++) x[i] = next_val();

    for (int si = 0; si < n_shapes; si++) {
        int rows = shapes[si][0];
        int n = shapes[si][1];
        size_t mlen = (size_t)(rows * n > 0 ? rows * n : 1);
        size_t xlen = (size_t)(n > 0 ? n : 1);
        size_t ylen = (size_t)(rows > 0 ? rows : 1);

        /* Assign mode (y2 == NULL) */
        for (int r = 0; r < rows; r++) yc[r] = yrb[r] = yro[r] = 999.0;
        daqp_M_times(M, x, rows, n, yc, NULL);
        daqp_rattle_m_times_base(M, mlen, x, xlen, (size_t)rows, (size_t)n, yrb, ylen);
        daqp_rattle_m_times_opt(M, mlen, x, xlen, (size_t)rows, (size_t)n, yro, ylen);

        double tol = 1e-12 * (n > 0 ? (double)n : 1.0);
        for (int r = 0; r < rows; r++) {
            uint64_t u_cb = ulp_diff(yc[r], yrb[r]);
            double d_cb = fabs(yc[r] - yrb[r]);
            double d_ob = fabs(yro[r] - yrb[r]);
            if (u_cb > max_ulp_c_vs_base) max_ulp_c_vs_base = u_cb;
            if (d_cb > max_abs_c_vs_base) max_abs_c_vs_base = d_cb;
            if (d_ob > max_abs_opt_vs_base) max_abs_opt_vs_base = d_ob;
            if (strict_c_vs_base && u_cb != 0) {
                fprintf(stderr, "FAIL strict assign (%dx%d) row %d: ulp=%llu\n",
                        rows, n, r, (unsigned long long)u_cb);
                failures++;
                break;
            }
            if (d_cb > tol || d_ob > tol) {
                fprintf(stderr, "FAIL assign (%dx%d) row %d: c=%.17g rb=%.17g ro=%.17g\n",
                        rows, n, r, yc[r], yrb[r], yro[r]);
                failures++;
                break;
            }
        }

        /* Accumulate mode (y2 != NULL) */
        for (int r = 0; r < rows; r++) {
            double v_init = 0.25 * (r - 7);
            double v2_init = -0.5 * (r + 3);
            yc[r] = yrb[r] = yro[r] = v_init;
            y2c[r] = y2rb[r] = y2ro[r] = v2_init;
        }
        daqp_M_times(M, x, rows, n, yc, y2c);
        daqp_rattle_m_times_accum_base(M, mlen, x, xlen, (size_t)rows, (size_t)n,
                                       yrb, ylen, y2rb, ylen);
        daqp_rattle_m_times_accum_opt(M, mlen, x, xlen, (size_t)rows, (size_t)n,
                                      yro, ylen, y2ro, ylen);

        for (int r = 0; r < rows; r++) {
            uint64_t u1 = ulp_diff(yc[r], yrb[r]);
            uint64_t u2 = ulp_diff(y2c[r], y2rb[r]);
            double d1_cb = fabs(yc[r] - yrb[r]);
            double d2_cb = fabs(y2c[r] - y2rb[r]);
            double d1_ob = fabs(yro[r] - yrb[r]);
            double d2_ob = fabs(y2ro[r] - y2rb[r]);
            if (u1 > max_ulp_c_vs_base) max_ulp_c_vs_base = u1;
            if (u2 > max_ulp_c_vs_base) max_ulp_c_vs_base = u2;
            if (d1_cb > max_abs_c_vs_base) max_abs_c_vs_base = d1_cb;
            if (d2_cb > max_abs_c_vs_base) max_abs_c_vs_base = d2_cb;
            if (d1_ob > max_abs_opt_vs_base) max_abs_opt_vs_base = d1_ob;
            if (d2_ob > max_abs_opt_vs_base) max_abs_opt_vs_base = d2_ob;
            if (strict_c_vs_base && (u1 != 0 || u2 != 0)) {
                fprintf(stderr, "FAIL strict accum (%dx%d) row %d: u1=%llu u2=%llu\n",
                        rows, n, r, (unsigned long long)u1, (unsigned long long)u2);
                failures++;
                break;
            }
            if (d1_cb > tol || d2_cb > tol || d1_ob > tol || d2_ob > tol) {
                fprintf(stderr, "FAIL accum (%dx%d) row %d\n", rows, n, r);
                failures++;
                break;
            }
        }
    }

    free(M); free(x); free(yc); free(y2c); free(yrb); free(y2rb); free(yro); free(y2ro);

    if (failures == 0) {
        printf("PASS test_rattle_ffi (strict_base=%d): max_ulp(C vs base)=%llu, "
               "max_abs(C vs base)=%.3e, max_abs(opt vs base)=%.3e\n",
               strict_c_vs_base,
               (unsigned long long)max_ulp_c_vs_base,
               max_abs_c_vs_base,
               max_abs_opt_vs_base);
        return 0;
    }
    return 1;
}
