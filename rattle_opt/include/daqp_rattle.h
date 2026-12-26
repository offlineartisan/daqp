/*------------------------------------------------------------------------------
 * daqp_rattle.h : C ABI header for proved Rattle DAQP kernels
 *
 * Links against `libdaqp_rattle.so` built from `rattle_opt/` on x86-64 Linux.
 * Every slice parameter in Rattle (`&[f64]` / `&mut [f64]`) crosses the C ABI
 * as an explicit `(pointer, element_count)` pair.
 *
 * Preconditions (enforced by Rattle's `requires` contracts on callers):
 *   - All pointers are non-NULL and valid for at least `*_len` `double` values.
 *   - Output buffers (`y`, `y2`) do not alias input buffers (`m`, `x`) or each other.
 *   - Bounds: `n <= 65536` for dot; `rows <= 4096`, `n <= 4096` for M_times.
 *----------------------------------------------------------------------------*/
#ifndef DAQP_RATTLE_H
#define DAQP_RATTLE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*============================================================================
 * Proved scalar baseline kernels (`daqp_base`)
 *===========================================================================*/

/**
 * Sequential binary64 dot product: sum_{i=0}^{n-1} v1[i] * v2[i].
 * Preconditions: n <= 65536; v1_len >= n; v2_len >= n.
 */
double daqp_rattle_dot_base(const double *v1_ptr, size_t v1_len,
                            const double *v2_ptr, size_t v2_len,
                            size_t n);

/**
 * Row-major dense GEMV: y[0..rows] = M * x (rows x n).
 * Preconditions: rows <= 4096; n <= 4096; m_len >= rows*n; x_len >= n; y_len >= rows.
 */
void daqp_rattle_m_times_base(const double *m_ptr, size_t m_len,
                              const double *x_ptr, size_t x_len,
                              size_t rows, size_t n,
                              double *y_ptr, size_t y_len);

/**
 * Row-major dense GEMV accumulate: y += M * x; y2 += M * x (rows x n).
 * Preconditions: rows <= 4096; n <= 4096; m_len >= rows*n; x_len >= n;
 *                y_len >= rows; y2_len >= rows; y and y2 do not alias.
 */
void daqp_rattle_m_times_accum_base(const double *m_ptr, size_t m_len,
                                    const double *x_ptr, size_t x_len,
                                    size_t rows, size_t n,
                                    double *y_ptr, size_t y_len,
                                    double *y2_ptr, size_t y2_len);

/*============================================================================
 * Proved 4-row blocked AVX2+FMA kernels (`daqp_opt`)
 *===========================================================================*/

/**
 * 4-way AVX2+FMA binary64 dot product with scalar FMA tail.
 * Preconditions: n <= 65536; v1_len >= n; v2_len >= n.
 */
double daqp_rattle_dot_opt(const double *v1_ptr, size_t v1_len,
                           const double *v2_ptr, size_t v2_len,
                           size_t n);

/**
 * 4-row blocked AVX2+FMA GEMV: y[0..rows] = M * x (rows x n).
 * Preconditions: rows <= 4096; n <= 4096; m_len >= rows*n; x_len >= n; y_len >= rows.
 */
void daqp_rattle_m_times_opt(const double *m_ptr, size_t m_len,
                             const double *x_ptr, size_t x_len,
                             size_t rows, size_t n,
                             double *y_ptr, size_t y_len);

/**
 * 4-row blocked AVX2+FMA GEMV accumulate: y += M * x; y2 += M * x (rows x n).
 * Preconditions: rows <= 4096; n <= 4096; m_len >= rows*n; x_len >= n;
 *                y_len >= rows; y2_len >= rows; y and y2 do not alias.
 */
void daqp_rattle_m_times_accum_opt(const double *m_ptr, size_t m_len,
                                   const double *x_ptr, size_t x_len,
                                   size_t rows, size_t n,
                                   double *y_ptr, size_t y_len,
                                   double *y2_ptr, size_t y2_len);

#ifdef __cplusplus
}
#endif

#endif /* DAQP_RATTLE_H */
