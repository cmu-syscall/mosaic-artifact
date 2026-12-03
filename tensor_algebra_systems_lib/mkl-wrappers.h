#ifndef MKL_WRAPPERS_H
#define MKL_WRAPPERS_H

#include "mkl.h"

void sgemm_mkl_internal(int rows, int columns, int inner,
                        const float * A_vals, const float * b_vals, float * d_vals){
    cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasNoTrans, rows, columns, inner,
                1, A_vals, inner, b_vals, columns, 0, d_vals, columns);
}

void sgemv_mkl_internal(int rows, int columns, const float * A_vals,
                        const float * b_vals, float * d_vals){
    cblas_sgemv(CblasRowMajor, CblasNoTrans, rows, columns,
                1, A_vals, columns, b_vals, 1, 0, d_vals, 1);
}

void mkl_scsrgemv_internal(int rows, taco_tensor_t * A,
                          const float * b_vals, float * d_vals){
    int *pos = (int *)A->indices[1][0];
    if (pos[rows] == 0) {
        for (int row = 0; row < rows; ++row) d_vals[row] = 0;
        return;
    }
    sparse_matrix_t matrix;
    struct matrix_descr desc = {0};
    desc.type = SPARSE_MATRIX_TYPE_GENERAL;
    sparse_status_t status = mkl_sparse_s_create_csr(&matrix, SPARSE_INDEX_BASE_ZERO,
        rows, A->dimensions[1], pos, pos + 1, (int *)A->indices[1][1], (float *)A->vals);
    if (status != SPARSE_STATUS_SUCCESS) abort();
    status = mkl_sparse_s_mv(SPARSE_OPERATION_NON_TRANSPOSE, 1, matrix, desc,
                              b_vals, 0, d_vals);
    mkl_sparse_destroy(matrix);
    if (status != SPARSE_STATUS_SUCCESS) abort();
}

void ssymv_mkl_internal(int dim, float * A_vals, float * b_vals, float * d_vals){

    MKL_INT dimA = dim;
    MKL_INT inc = 1;
    float alpha = 1;
    float beta = 0;

    ssymv("u", &dimA, &alpha, A_vals, &dimA, b_vals, &inc, &beta, d_vals, &inc);
}

float sdot_mkl_internal(int dim, float * A_vals, float * b_vals){

    MKL_INT dimA = dim;
    MKL_INT inc = 1;

    return sdot(&dimA, A_vals, &inc, b_vals, &inc);
}


void mkl_sparse_s_add_internal(int m, taco_tensor_t * A, taco_tensor_t * B, float * C){
    const int n = A->dimensions[1];
    const int *a_pos = (const int *)A->indices[1][0];
    const int *b_pos = (const int *)B->indices[1][0];
    if (!a_pos[m] || !b_pos[m]) {
        taco_tensor_t *source = a_pos[m] ? A : B;
        const int *pos = (const int *)source->indices[1][0];
        const int *indices = (const int *)source->indices[1][1];
        const float *values = (const float *)source->vals;
        for (size_t index = 0; index < (size_t)m * n; ++index) C[index] = 0;
        for (int row = 0; row < m; ++row)
            for (int p = pos[row]; p < pos[row + 1]; ++p)
                C[(size_t)row * n + indices[p]] = values[p];
        return;
    }
    sparse_matrix_t matrices[2], sum;
    taco_tensor_t *inputs[] = {A, B};
    for (int input = 0; input < 2; ++input) {
        taco_tensor_t *tensor = inputs[input];
        int *pos = (int *)tensor->indices[1][0];
        sparse_status_t status = mkl_sparse_s_create_csr(&matrices[input],
            SPARSE_INDEX_BASE_ZERO, m, n, pos, pos + 1,
            (int *)tensor->indices[1][1], (float *)tensor->vals);
        if (status != SPARSE_STATUS_SUCCESS) abort();
    }
    if (mkl_sparse_s_add(SPARSE_OPERATION_NON_TRANSPOSE, matrices[0], 1,
                         matrices[1], &sum) != SPARSE_STATUS_SUCCESS) abort();
    sparse_index_base_t base;
    MKL_INT rows, columns, *starts, *ends, *indices;
    float *values;
    if (mkl_sparse_s_export_csr(sum, &base, &rows, &columns, &starts, &ends,
                               &indices, &values) != SPARSE_STATUS_SUCCESS) abort();
    const int offset = base == SPARSE_INDEX_BASE_ONE ? 1 : 0;
    for (size_t index = 0; index < (size_t)m * n; ++index) C[index] = 0;
    for (int row = 0; row < rows; ++row)
        for (int p = starts[row] - offset; p < ends[row] - offset; ++p)
            C[(size_t)row * n + indices[p] - offset] = values[p];
    mkl_sparse_destroy(sum);
    mkl_sparse_destroy(matrices[1]);
    mkl_sparse_destroy(matrices[0]);
}

taco_tensor_t * convert_coo_to_csr(taco_tensor_t *COO) {
    taco_mode_t mode_types[] = {taco_mode_dense, taco_mode_sparse};
    taco_tensor_t *CSR = init_taco_tensor_t(COO->order, COO->csize, 
    COO->dimensions, COO->mode_ordering, mode_types);

    int*  COO_pos = (int*)(COO->indices[0][0]);
    int32_t start = COO_pos[0];
    int32_t end = COO_pos[1];

    int CSR_dimension = (int)(COO->dimensions[0]);
    CSR->indices[1][0] = malloc(sizeof(int) * (COO->dimensions[0] + 1));
    CSR->indices[1][1] = COO->indices[1][1];
    CSR->vals = COO->vals;
    int* CSR_pos = (int*)CSR->indices[1][0];

    for (int i = 0; i < CSR_dimension + 1; i++){
        CSR_pos[i] = 0;
    }

    int*  COO1_crd = (int*)(COO->indices[0][1]);
    int*  COO2_crd = (int*)(COO->indices[1][1]);

    while (start < end) {
        CSR_pos[COO1_crd[start] + 1]++;
        start++;
    }

    for (int i = 0; i < CSR_dimension; i++){
        CSR_pos[i+1] += CSR_pos[i];
    }

    return CSR;
}

void mkl_sparse_s_mm_internal(int m, taco_tensor_t * A, taco_tensor_t * b, float * c)
{
    sparse_matrix_t A_csr;
    struct matrix_descr desc = {0};
    desc.type = SPARSE_MATRIX_TYPE_GENERAL;
    int *A_pos = (int *)A->indices[1][0];
    const int columns = b->dimensions[1];
    if (A_pos[m] == 0) {
        for (size_t index = 0; index < (size_t)m * columns; ++index) c[index] = 0;
        return;
    }
    sparse_status_t status = mkl_sparse_s_create_csr(&A_csr, SPARSE_INDEX_BASE_ZERO,
        m, A->dimensions[1], A_pos, A_pos + 1, (int *)A->indices[1][1], (float *)A->vals);
    if (status != SPARSE_STATUS_SUCCESS) abort();
    status = mkl_sparse_s_mm(SPARSE_OPERATION_NON_TRANSPOSE, 1, A_csr, desc,
        SPARSE_LAYOUT_ROW_MAJOR, (float *)b->vals, columns, columns, 0, c, columns);
    mkl_sparse_destroy(A_csr);
    if (status != SPARSE_STATUS_SUCCESS) abort();
}

void wrapper_convert(int m, taco_tensor_t * A, taco_tensor_t * B, float * C){
    taco_tensor_t *CSR_A = convert_coo_to_csr(A);
     printf("out1\n");
    mkl_sparse_s_mm_internal(m, CSR_A, B, C);
    printf("out\n");
    free(CSR_A->indices[1][0]);
}

#endif
