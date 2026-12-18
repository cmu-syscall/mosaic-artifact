#!/bin/bash
# Step 0: Create a tblis directory where the lib will be stored.
cd $TENSOR_ALGEBRA_LIB
mkdir tblis

# Step 1: remove the tblis directory if it exists directly
cd $TENSOR_ALGEBRA_SRC
rm -rf tblis

# Step 1: Download
git clone https://github.com/MatthewsResearchGroup/tblis.git

# Step 2: Build library from source and put lib + headers to in the
# TENSOR_ALGEBRA_LIB/tblis dir.

cd tblis
# TBLIS v1.3.0 (June 2025), the latest 1.x release. Mosaic's generated code uses
# the 1.x tblis_vector/tblis_scalar API, which the 2.x line removed.
git checkout --detach v1.3.0
git submodule update --init --recursive
./configure --prefix=$TENSOR_ALGEBRA_LIB/tblis && make -j"${BUILD_JOBS:-2}" && make install

