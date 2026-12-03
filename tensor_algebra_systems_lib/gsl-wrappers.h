#ifndef MOSAIC_GSL_WRAPPERS_H
#define MOSAIC_GSL_WRAPPERS_H

#include <stdio.h>
#include <gsl/gsl_matrix_float.h>
#include <gsl/gsl_vector_float.h>
#include <gsl/gsl_spmatrix.h>
#include <gsl/gsl_spmatrix_float.h>
#include <stdlib.h>
#include <string.h>

static gsl_spmatrix_float *mosaic_gsl_csr(taco_tensor_t *tensor) {
    const int rows = tensor->dimensions[0], columns = tensor->dimensions[1];
    const int *pos = (const int *)tensor->indices[1][0];
    const int nnz = pos[rows];
    gsl_spmatrix_float *matrix = gsl_spmatrix_float_alloc_nzmax(
        rows, columns, nnz ? nnz : 1, GSL_SPMATRIX_CSR);
    if (!matrix) abort();
    memcpy(matrix->p, pos, (rows + 1) * sizeof(int));
    if (nnz) {
        memcpy(matrix->i, tensor->indices[1][1], nnz * sizeof(int));
        memcpy(matrix->data, tensor->vals, nnz * sizeof(float));
    }
    matrix->nz = nnz;
    return matrix;
}

void mosaic_gsl_spadd(taco_tensor_t *A, taco_tensor_t *B, float *C) {
    gsl_spmatrix_float *a = mosaic_gsl_csr(A), *b = mosaic_gsl_csr(B);
    gsl_spmatrix_float *sum = gsl_spmatrix_float_alloc_nzmax(
        a->size1, a->size2, a->nz + b->nz + 1, GSL_SPMATRIX_CSR);
    if (!sum) abort();
    if (gsl_spmatrix_float_add(sum, a, b) != GSL_SUCCESS) abort();
    gsl_matrix_float_view result = gsl_matrix_float_view_array(C, a->size1, a->size2);
    if (gsl_spmatrix_float_sp2d(&result.matrix, sum) != GSL_SUCCESS) abort();
    gsl_spmatrix_float_free(sum);
    gsl_spmatrix_float_free(b);
    gsl_spmatrix_float_free(a);
}

void mosaic_gsl_spadd_dense(taco_tensor_t *A, taco_tensor_t *B, float *C) {
    gsl_spmatrix_float *a = mosaic_gsl_csr(A), *b = mosaic_gsl_csr(B);
    gsl_matrix_float_view result = gsl_matrix_float_view_array(C, a->size1, a->size2);
    gsl_matrix_float_set_zero(&result.matrix);
    if (gsl_spmatrix_float_dense_add(&result.matrix, a) != GSL_SUCCESS ||
        gsl_spmatrix_float_dense_add(&result.matrix, b) != GSL_SUCCESS) abort();
    gsl_spmatrix_float_free(b);
    gsl_spmatrix_float_free(a);
}

void set_gsl_float_data(gsl_vector_float * vec, float * data){ 
    vec->data = data;
 } 
  void set_gsl_mat_data_row_major_s(gsl_matrix_float * mat, float * data){
    mat->data = data;
 } 
#define set_tensor_data_s(t, values) ((void)((t)->data = (values)))
  void print_array(float * vals, int num_elem){ 
     for (int i = 0; i < num_elem; i++){ 
       printf("elem[%d]=%f\\n", i, vals[i]); 
     } 
     printf("next\\n");
 }

#endif
