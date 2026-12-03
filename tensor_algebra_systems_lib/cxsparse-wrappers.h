#ifndef MOSAIC_CXSPARSE_WRAPPERS_H
#define MOSAIC_CXSPARSE_WRAPPERS_H

#include <suitesparse/cs.h>
#include <stdlib.h>

static cs_di *mosaic_cxsparse_csc(taco_tensor_t *tensor) {
    const int rows = tensor->dimensions[0], columns = tensor->dimensions[1];
    const int *pos = (const int *)tensor->indices[1][0];
    const int *indices = (const int *)tensor->indices[1][1];
    const float *values = (const float *)tensor->vals;
    cs_di *triplets = cs_di_spalloc(rows, columns, pos[rows], 1, 1);
    if (!triplets) abort();
    for (int row = 0; row < rows; ++row)
        for (int p = pos[row]; p < pos[row + 1]; ++p)
            if (!cs_di_entry(triplets, row, indices[p], values[p])) abort();
    cs_di *matrix = cs_di_compress(triplets);
    cs_di_spfree(triplets);
    if (!matrix) abort();
    return matrix;
}

void mosaic_cxsparse_spadd(taco_tensor_t *A, taco_tensor_t *B, float *C) {
    cs_di *a = mosaic_cxsparse_csc(A), *b = mosaic_cxsparse_csc(B);
    cs_di *sum = cs_di_add(a, b, 1, 1);
    if (!sum) abort();
    for (size_t index = 0; index < (size_t)sum->m * sum->n; ++index) C[index] = 0;
    for (int column = 0; column < sum->n; ++column)
        for (int p = sum->p[column]; p < sum->p[column + 1]; ++p)
            C[(size_t)sum->i[p] * sum->n + column] = (float)sum->x[p];
    cs_di_spfree(sum);
    cs_di_spfree(b);
    cs_di_spfree(a);
}

#endif
