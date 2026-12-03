#!/usr/bin/env bash

configure_mosaic_system() {
    if (( BASH_VERSINFO[0] < 4 )); then
        printf 'Use Bash 4 or newer (the provided Linux container includes it).\n' >&2
        return 2
    fi
    local root="${PATH_TO_MOSAIC_ARTIFACT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
    local selection="${1:-${MOSAIC_LIBRARIES:-tblis,mkl}}"
    local library provider="" headers="" includes="-I$root/tensor_algebra_systems_lib"
    local paths="" libraries="" cuda="${CUDA_HOME:-/usr/local/cuda}"
    local tblis="${TBLIS_ROOT:-$root/tensor_algebra_systems_lib/tblis}"
    local mkl_include="${MKL_INCLUDE_DIR:-${MKLROOT:+$MKLROOT/include}}"
    local mkl_lib="${MKL_LIB_DIR:-${MKLROOT:+$MKLROOT/lib/intel64}}"
    local math="${CUDA_MATH_ROOT:-$cuda}" probe_headers="" prefix check_dir
    local -a include_flags link_paths link_libraries
    local -a selected
    local -A seen
    IFS=',' read -r -a selected <<< "$selection"
    if [[ -z "$selection" || "$selection" == *, ]]; then
        printf 'Specify libraries: taco, tblis, mkl, openblas, gsl, cxsparse, cuda\n' >&2
        return 2
    fi
    for library in "${selected[@]}"; do
        library="${library//[[:space:]]/}"
        case "$library" in blas|dot_blas|gemv_blas) library=openblas ;; esac
        [[ -n "$library" ]] || { printf 'Empty library selection\n' >&2; return 2; }
        [[ -z "${seen[$library]:-}" ]] || continue
        seen[$library]=1
        case "$library" in
            mkl|openblas|gsl)
                if [[ -n "$provider" && "$provider" != "$library" ]]; then
                    printf 'Choose only one CBLAS provider: mkl, openblas, or gsl\n' >&2
                    return 2
                fi
                provider="$library" ;;
        esac
        case "$library" in
            taco) ;;
            tblis)
                test -f "$tblis/include/tblis/tblis.h" || {
                    printf 'TBLIS is missing; set TBLIS_ROOT to its installation prefix.\n' >&2
                    return 2
                }
                headers+=$'#include <tblis.h>\n#include "tblis-wrappers.h"\n'
                probe_headers+=$'#include <tblis.h>\n'
                includes+=" -I$tblis/include -I$tblis/include/tblis"
                paths+=" -L$tblis/lib -Wl,-rpath,$tblis/lib"
                libraries+=" -ltblis" ;;
            mkl)
                mkl_include="${mkl_include:-/usr/include/mkl}"
                test -f "$mkl_include/mkl.h" || { printf 'Set MKLROOT or MKL_INCLUDE_DIR and MKL_LIB_DIR to an MKL installation.\n' >&2; return 2; }
                headers+=$'#include <mkl.h>\n#include "mkl-wrappers.h"\n'
                probe_headers+=$'#include <mkl.h>\n'
                includes+=" -I$mkl_include"
                if [[ -n "$mkl_lib" ]]; then
                    paths+=" -L$mkl_lib -Wl,-rpath,$mkl_lib"
                fi
                libraries+=" -lmkl_rt" ;;
            openblas)
                prefix="${OPENBLAS_ROOT:-/usr}"
                includes+=" -I$prefix/include"
                paths+=" -L$prefix/lib -Wl,-rpath,$prefix/lib"
                probe_headers+=$'#include <cblas.h>\n'
                headers+=$'#include <cblas.h>\n'
                libraries+=" -lopenblas" ;;
            gsl)
                prefix="${GSL_ROOT:-${GSL_HOME:-/usr}}"
                includes+=" -I$prefix/include"
                paths+=" -L$prefix/lib -Wl,-rpath,$prefix/lib"
                probe_headers+=$'#include <gsl/gsl_blas.h>\n#include <gsl/gsl_spblas.h>\n'
                headers+=$'#include <gsl/gsl_blas.h>\n#include "gsl-wrappers.h"\n'
                libraries+=" -lgsl -lgslcblas" ;;
            cxsparse)
                prefix="${SUITESPARSE_ROOT:-/usr}"
                test -f "$prefix/include/suitesparse/cs.h" || {
                    printf 'Install libsuitesparse-dev or set SUITESPARSE_ROOT.\n' >&2; return 2;
                }
                includes+=" -I$prefix/include -I$prefix/include/suitesparse"
                paths+=" -L$prefix/lib -Wl,-rpath,$prefix/lib"
                probe_headers+=$'#include <cs.h>\n'
                headers+=$'#include "cxsparse-wrappers.h"\n'
                libraries+=" -lcxsparse" ;;
            cuda|cublas|cusparse)
                test -f "$cuda/include/cuda_runtime_api.h" || { printf 'Set CUDA_HOME to a CUDA toolkit installation\n' >&2; return 2; }
                if [[ -z "${seen[cuda-flags]:-}" ]]; then
                    headers+=$'#include "cuda-wrappers.h"\n'
                    probe_headers+=$'#include <cuda_runtime_api.h>\n#include <cublas_v2.h>\n#include <cusparse.h>\n'
                    includes+=" -I$cuda/include -I$math/include"
                    paths+=" -L$cuda/lib64 -Wl,-rpath,$cuda/lib64 -L$math/lib64 -Wl,-rpath,$math/lib64"
                    libraries+=" -lcublas -lcusparse -lcudart"
                    seen[cuda-flags]=1
                fi ;;
            *) printf 'Unknown library: %s (choose taco, tblis, mkl, openblas, gsl, cxsparse, cuda)\n' "$library" >&2; return 2 ;;
        esac
    done
    # Mosaic passes these flags as shell words when compiling generated C.
    for prefix in "$root" "$tblis" "$cuda" "$math" "$mkl_include" "$mkl_lib" \
        "${GSL_ROOT:-}" "${GSL_HOME:-}" "${OPENBLAS_ROOT:-}" "${SUITESPARSE_ROOT:-}"; do
        if [[ "$prefix" == *[[:space:]]* ]]; then
            printf 'Mosaic compiler flags require installation paths without whitespace: %s\n' "$prefix" >&2
            return 2
        fi
    done
    read -r -a include_flags <<< "$includes"
    read -r -a link_paths <<< "$paths"
    read -r -a link_libraries <<< "$libraries -lpthread -lm -ldl"
    check_dir=$(mktemp -d) || return 2
    if ! printf '%s\nint main(void) { return 0; }\n' "$probe_headers" |
        "${TACO_CC:-${CC:-cc}}" -x c - "${include_flags[@]}" "${link_paths[@]}" \
        -Wl,--no-as-needed "${link_libraries[@]}" -o "$check_dir/check"; then
        rm -rf "$check_dir"
        printf 'Library configuration failed for %s; previous settings were not changed.\n' "$selection" >&2
        return 2
    fi
    rm -rf "$check_dir"
    export PATH_TO_MOSAIC_ARTIFACT="$root"
    export TENSOR_ALGEBRA_SRC="$root/tensor_algebra_systems_src"
    export TENSOR_ALGEBRA_LIB="$root/tensor_algebra_systems_lib"
    export INCLUDE_HEADERS="$headers" INCLUDE_PATH="$includes" LIB_PATH="$paths"
    export DYNAMIC_LIB_FILES="$libraries -lpthread -lm -ldl"
    export TACO_CFLAGS="${TACO_CFLAGS:--O3 -ffast-math -std=c99}"
    export MKL_THREADING_LAYER=SEQUENTIAL MKL_INTERFACE_LAYER=LP64
    export OMP_NUM_THREADS="${OMP_NUM_THREADS:-1}" MKL_NUM_THREADS="${MKL_NUM_THREADS:-1}"
    export TBLIS_NUM_THREADS="${TBLIS_NUM_THREADS:-1}" OPENBLAS_NUM_THREADS="${OPENBLAS_NUM_THREADS:-1}"
    export MPLBACKEND=Agg MOSAIC_LIBRARIES="$selection"
}

configure_mosaic_system "${1:-${MOSAIC_SYSTEM:-${MOSAIC_LIBRARIES:-tblis,mkl}}}"
