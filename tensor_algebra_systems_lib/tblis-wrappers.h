// Helpers for the TBLIS interfaces (include/taco/accelerator_interface/
// tblis_interface.h in mosaic). Written for TBLIS v1.3.0
// (scripts/tblis_download.sh), which has the 1.x tblis_vector API.

float tblis_vector_dot_transfer(const tblis_comm* comm, const tblis_config* cfg, 
                    const tblis_vector* A, const tblis_vector* B, 
                    tblis_scalar* result){ 
    tblis_vector_dot(comm, cfg, A, B, result); 
    return result->data.s; } 

// Wraps data in a row-major tblis_tensor. TBLIS computes C = A*B + s*C,
// where s is C's scalar; tensors from this helper have scalar 1.
void tblis_init_tensor_s_helper_row_major(tblis_tensor * t, int * dim, int num_dim, void * data){ 
    len_type * len = malloc(sizeof(len_type)*num_dim); 
        if (!len){  
        printf("error, len not valid!!!"); 
        } 
    int stride_product = 1;  
    for (int i = 0; i < num_dim; i++){ 
        len[(len_type) i] = dim[i]; 
        stride_product *= dim[i]; 
    } 
    stride_type * stride = malloc(sizeof(stride_type)*num_dim); 
    for (int i = 0; i < num_dim; i++){ 
        stride_product /= dim[i]; 
        stride[(stride_type) i] = stride_product; 
    } 
    tblis_init_tensor_s(t, num_dim, len, data, stride); 
} 

// Same, for the output of an interface whose statement is an assignment
// (z = x*y): scalar 0 makes TBLIS overwrite the output, like BLAS beta = 0,
// instead of adding to it. That matters when the output is a temporary
// reused across iterations (holdConstant).
void tblis_init_tensor_s_helper_row_major_output(tblis_tensor * t, int * dim, int num_dim, void * data){
    tblis_init_tensor_s_helper_row_major(t, dim, num_dim, data);
    t->scalar.data.s = 0.0f;
}

// Row-major tensor whose num_dim dimensions all equal dim (TblisTTV passes
// a single dimension).
void tblis_init_tensor_s_helper_row_major_dim(tblis_tensor * t, int dim, int num_dim, void * data){
    int * dims = malloc(sizeof(int)*num_dim);
    for (int i = 0; i < num_dim; i++){
        dims[i] = dim;
    }
    tblis_init_tensor_s_helper_row_major(t, dims, num_dim, data);
    free(dims);
}

// tblis_init_tensor_s_helper_row_major_dim for an assignment's output.
void tblis_init_tensor_s_helper_row_major_dim_output(tblis_tensor * t, int dim, int num_dim, void * data){
    tblis_init_tensor_s_helper_row_major_dim(t, dim, num_dim, data);
    t->scalar.data.s = 0.0f;
}

void tblis_set_vector(tblis_tensor * t, int * dim, int num_dim, void * data){ 
    len_type * len = malloc(sizeof(len_type)*num_dim); 
    len[0] = dim[0];
    stride_type * stride = malloc(sizeof(stride_type)*num_dim); 
    stride[0] = 1; 
    tblis_init_tensor_s(t, num_dim, len, data, stride); 
} 

// tblis_set_vector for an assignment's output (see
// tblis_init_tensor_s_helper_row_major_output).
void tblis_set_vector_output(tblis_tensor * t, int * dim, int num_dim, void * data){
    tblis_set_vector(t, dim, num_dim, data);
    t->scalar.data.s = 0.0f;
}

void free_tblis_tensor(tblis_tensor * t){
free(t->len);
free(t->stride);
}
