// cuSPARSE wrappers for the CUDA interfaces in mosaic
// (include/taco/accelerator_interface/cuda_interface.h).
//
// This header is included into the generated kernel, which is C99 compiled
// by the host compiler in a CPU build of Mosaic and C++ compiled by nvcc in a
// CUDA build (-DCUDA=ON). In a CPU build tensor data lives in host memory, so
// each call copies its operands to the GPU and the result back. In a CUDA
// build tensor data is managed memory and is passed to cuSPARSE directly.
// Calls are synchronous: the result is ready when the wrapper returns.
//
// Link with -lcudart -lcusparse (scripts/mosaic_env_var.sh cuda).

#include <stdio.h>
#include <stdlib.h>
#include <cuda_runtime_api.h>
#include <cusparse.h>

#define MOSAIC_CUDA_CHECK(call)                                              \
  do {                                                                       \
    cudaError_t mosaic_err_ = (call);                                        \
    if (mosaic_err_ != cudaSuccess) {                                        \
      fprintf(stderr, "%s:%d: CUDA error %s: %s\n", __FILE__, __LINE__,      \
              cudaGetErrorName(mosaic_err_), cudaGetErrorString(mosaic_err_)); \
      abort();                                                               \
    }                                                                        \
  } while (0)

#define MOSAIC_CUSPARSE_CHECK(call)                                          \
  do {                                                                       \
    cusparseStatus_t mosaic_status_ = (call);                                \
    if (mosaic_status_ != CUSPARSE_STATUS_SUCCESS) {                         \
      fprintf(stderr, "%s:%d: cuSPARSE error %s\n", __FILE__, __LINE__,     \
              cusparseGetErrorString(mosaic_status_));                       \
      abort();                                                               \
    }                                                                        \
  } while (0)

// One cuSPARSE handle per loaded kernel library: creating a handle costs far
// more than a small SpMV. It is destroyed when Mosaic unloads the library.
static cusparseHandle_t mosaic_cusparse_handle_ = NULL;

static cusparseHandle_t mosaic_cusparse_handle(void) {
  if (mosaic_cusparse_handle_ == NULL) {
    MOSAIC_CUSPARSE_CHECK(cusparseCreate(&mosaic_cusparse_handle_));
  }
  return mosaic_cusparse_handle_;
}

__attribute__((destructor)) static void mosaic_cusparse_destroy_handle(void) {
  if (mosaic_cusparse_handle_ != NULL) {
    cusparseDestroy(mosaic_cusparse_handle_);
    mosaic_cusparse_handle_ = NULL;
  }
}

// An operand as cuSPARSE sees it: ptr is device-accessible; owned means
// ptr is a device copy that the wrapper must free (and, for an output, copy
// back to host).
typedef struct {
  void * ptr;
  void * host;
  size_t bytes;
  int owned;
} mosaic_cuda_buffer;

static int mosaic_cuda_is_device_accessible(const void * p) {
  struct cudaPointerAttributes attr;
  if (p == NULL || cudaPointerGetAttributes(&attr, p) != cudaSuccess) {
    cudaGetLastError();  // clear the error from an unregistered host pointer
    return 0;
  }
  return attr.type == cudaMemoryTypeDevice || attr.type == cudaMemoryTypeManaged;
}

// copy_in: copy host data to the device copy (inputs, and outputs that are
// accumulated into). An output only needs the allocation.
static mosaic_cuda_buffer mosaic_cuda_buffer_in(void * host, size_t bytes, int copy_in) {
  mosaic_cuda_buffer b;
  b.host = host;
  b.bytes = bytes;
  if (mosaic_cuda_is_device_accessible(host)) {
    b.ptr = host;
    b.owned = 0;
    return b;
  }
  b.owned = 1;
  MOSAIC_CUDA_CHECK(cudaMalloc(&b.ptr, bytes > 0 ? bytes : 1));
  if (copy_in && bytes > 0) {
    MOSAIC_CUDA_CHECK(cudaMemcpy(b.ptr, host, bytes, cudaMemcpyHostToDevice));
  }
  return b;
}

// copy_out: copy the device copy back to host (outputs).
static void mosaic_cuda_buffer_out(mosaic_cuda_buffer * b, int copy_out) {
  if (!b->owned) {
    return;
  }
  if (copy_out && b->bytes > 0) {
    MOSAIC_CUDA_CHECK(cudaMemcpy(b->host, b->ptr, b->bytes, cudaMemcpyDeviceToHost));
  }
  MOSAIC_CUDA_CHECK(cudaFree(b->ptr));
}

// A CSR matrix: a {Dense, Sparse} taco tensor with int32 pos/crd and float
// values. Fills the three buffers (inputs, copied in).
static cusparseSpMatDescr_t mosaic_cuda_csr(taco_tensor_t * A, mosaic_cuda_buffer * pos,
                                            mosaic_cuda_buffer * crd, mosaic_cuda_buffer * vals) {
  int64_t rows = A->dimensions[0];
  int64_t cols = A->dimensions[1];
  int * A_pos = (int *)(A->indices[1][0]);
  int64_t nnz = A_pos[rows];
  *pos = mosaic_cuda_buffer_in(A->indices[1][0], sizeof(int) * (rows + 1), 1);
  *crd = mosaic_cuda_buffer_in(A->indices[1][1], sizeof(int) * nnz, 1);
  *vals = mosaic_cuda_buffer_in(A->vals, sizeof(float) * nnz, 1);
  cusparseSpMatDescr_t mat;
  MOSAIC_CUSPARSE_CHECK(cusparseCreateCsr(&mat, rows, cols, nnz, pos->ptr, crd->ptr, vals->ptr,
                                          CUSPARSE_INDEX_32I, CUSPARSE_INDEX_32I,
                                          CUSPARSE_INDEX_BASE_ZERO, CUDA_R_32F));
  return mat;
}

// y = A*x for CSR A (m x n) and dense x (n) and y (m). Used by CudaSpmv,
// whose generated call is cuda_spmv(A, x_vals, y_vals, m).
void cuda_spmv(taco_tensor_t * A, float * x, float * y, int m) {
  cusparseHandle_t handle = mosaic_cusparse_handle();
  int64_t n = A->dimensions[1];
  float alpha = 1.0f;
  float beta = 0.0f;

  mosaic_cuda_buffer pos, crd, vals;
  cusparseSpMatDescr_t matA = mosaic_cuda_csr(A, &pos, &crd, &vals);
  mosaic_cuda_buffer bx = mosaic_cuda_buffer_in(x, sizeof(float) * n, 1);
  mosaic_cuda_buffer by = mosaic_cuda_buffer_in(y, sizeof(float) * m, 0);

  cusparseDnVecDescr_t vecX, vecY;
  MOSAIC_CUSPARSE_CHECK(cusparseCreateDnVec(&vecX, n, bx.ptr, CUDA_R_32F));
  MOSAIC_CUSPARSE_CHECK(cusparseCreateDnVec(&vecY, m, by.ptr, CUDA_R_32F));

  size_t bufferSize = 0;
  void * buffer = NULL;
  MOSAIC_CUSPARSE_CHECK(cusparseSpMV_bufferSize(handle, CUSPARSE_OPERATION_NON_TRANSPOSE,
                                                &alpha, matA, vecX, &beta, vecY, CUDA_R_32F,
                                                CUSPARSE_SPMV_ALG_DEFAULT, &bufferSize));
  if (bufferSize > 0) {
    MOSAIC_CUDA_CHECK(cudaMalloc(&buffer, bufferSize));
  }
  MOSAIC_CUSPARSE_CHECK(cusparseSpMV(handle, CUSPARSE_OPERATION_NON_TRANSPOSE,
                                     &alpha, matA, vecX, &beta, vecY, CUDA_R_32F,
                                     CUSPARSE_SPMV_ALG_DEFAULT, buffer));
  MOSAIC_CUDA_CHECK(cudaDeviceSynchronize());

  MOSAIC_CUSPARSE_CHECK(cusparseDestroyDnVec(vecX));
  MOSAIC_CUSPARSE_CHECK(cusparseDestroyDnVec(vecY));
  MOSAIC_CUSPARSE_CHECK(cusparseDestroySpMat(matA));
  if (buffer != NULL) {
    MOSAIC_CUDA_CHECK(cudaFree(buffer));
  }
  mosaic_cuda_buffer_out(&by, 1);
  mosaic_cuda_buffer_out(&bx, 0);
  mosaic_cuda_buffer_out(&pos, 0);
  mosaic_cuda_buffer_out(&crd, 0);
  mosaic_cuda_buffer_out(&vals, 0);
}

// C = A*B for CSR A (m x k) and row-major dense B (k x n) and C (m x n).
// Used by CudaSpMM, where the generated call passes C as the values of a
// dense temporary, the same convention as mkl_sparse_s_mm_internal.
void cuda_spmm(int m, taco_tensor_t * A, taco_tensor_t * B, float * C) {
  cusparseHandle_t handle = mosaic_cusparse_handle();
  int64_t k = A->dimensions[1];
  int64_t n = B->dimensions[1];
  float alpha = 1.0f;
  float beta = 0.0f;

  mosaic_cuda_buffer pos, crd, vals;
  cusparseSpMatDescr_t matA = mosaic_cuda_csr(A, &pos, &crd, &vals);
  mosaic_cuda_buffer bB = mosaic_cuda_buffer_in(B->vals, sizeof(float) * k * n, 1);
  mosaic_cuda_buffer bC = mosaic_cuda_buffer_in(C, sizeof(float) * (size_t)m * n, 0);

  cusparseDnMatDescr_t matB, matC;
  MOSAIC_CUSPARSE_CHECK(cusparseCreateDnMat(&matB, k, n, n, bB.ptr, CUDA_R_32F, CUSPARSE_ORDER_ROW));
  MOSAIC_CUSPARSE_CHECK(cusparseCreateDnMat(&matC, m, n, n, bC.ptr, CUDA_R_32F, CUSPARSE_ORDER_ROW));

  size_t bufferSize = 0;
  void * buffer = NULL;
  MOSAIC_CUSPARSE_CHECK(cusparseSpMM_bufferSize(handle, CUSPARSE_OPERATION_NON_TRANSPOSE,
                                                CUSPARSE_OPERATION_NON_TRANSPOSE,
                                                &alpha, matA, matB, &beta, matC, CUDA_R_32F,
                                                CUSPARSE_SPMM_ALG_DEFAULT, &bufferSize));
  if (bufferSize > 0) {
    MOSAIC_CUDA_CHECK(cudaMalloc(&buffer, bufferSize));
  }
  MOSAIC_CUSPARSE_CHECK(cusparseSpMM(handle, CUSPARSE_OPERATION_NON_TRANSPOSE,
                                     CUSPARSE_OPERATION_NON_TRANSPOSE,
                                     &alpha, matA, matB, &beta, matC, CUDA_R_32F,
                                     CUSPARSE_SPMM_ALG_DEFAULT, buffer));
  MOSAIC_CUDA_CHECK(cudaDeviceSynchronize());

  MOSAIC_CUSPARSE_CHECK(cusparseDestroyDnMat(matB));
  MOSAIC_CUSPARSE_CHECK(cusparseDestroyDnMat(matC));
  MOSAIC_CUSPARSE_CHECK(cusparseDestroySpMat(matA));
  if (buffer != NULL) {
    MOSAIC_CUDA_CHECK(cudaFree(buffer));
  }
  mosaic_cuda_buffer_out(&bC, 1);
  mosaic_cuda_buffer_out(&bB, 0);
  mosaic_cuda_buffer_out(&pos, 0);
  mosaic_cuda_buffer_out(&crd, 0);
  mosaic_cuda_buffer_out(&vals, 0);
}

// Same as cuda_spmm, for CudaSpMMFull: with accelerate(..., fullStmt=true)
// the generated call passes the output tensor itself, so cuSPARSE writes
// straight into its values (no temporary or copy in the generated code).
void cuda_spmm_full(int m, taco_tensor_t * A, taco_tensor_t * B, taco_tensor_t * C) {
  cuda_spmm(m, A, B, (float *)C->vals);
}
