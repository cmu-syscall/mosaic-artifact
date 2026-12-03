# Temporary working version

This branch pairs the current Mosaic compiler/interface fixes with their library
wrappers and setup. It excludes the multi-benchmark Make/sweep/plot workflow and
GPU profiling instrumentation. Existing figure targets remain unchanged.

## Build the CPU environment

```bash
git clone --branch temp-working-version --recurse-submodules https://github.com/cmu-syscall/mosaic-artifact.git
cd mosaic-artifact
docker build --platform linux/amd64 -t mosaic:temp-working-version .
docker run --platform linux/amd64 -it --name mosaic-working mosaic:temp-working-version
```

The artifact pins the matching Mosaic commit. Do not replace it with main.
The Dockerfile installs MKL, OpenBLAS, GSL, CXSparse and a pinned TBLIS build
without a BLAS dependency. It builds ordinary benchmarks/tests and one GEMM
multi-schedule example. Apple Silicon runs this x86-64 Linux image under
emulation; its timings are not native-performance measurements.

## Configure once, then run a benchmark

Inside the container, use Bash:

```bash
source /mosaic-artifact/scripts/mosaic_env_var.sh tblis,mkl,cxsparse
/mosaic-artifact/mosaic/build/bin/taco-bench --benchmark_list_tests=true
```

Use a listed name with Google Benchmark's `--benchmark_filter` flag. Sourcing
checks vendor headers and linking before replacing `INCLUDE_HEADERS`,
`INCLUDE_PATH`, `LIB_PATH` and `DYNAMIC_LIB_FILES`. Mosaic uses these to compile
generated C, independently of the runner. This probe does not validate every
wrapper, tensor format, or generated schedule.

Libraries are installed together, but this setup deliberately allows only one
CBLAS provider (`mkl`, `openblas`, or `gsl`) per process. Before starting another
benchmark, select a different configuration if needed:

```bash
source /mosaic-artifact/scripts/mosaic_env_var.sh tblis,gsl,cxsparse
```

Configuration does not register interfaces: each C++ benchmark still chooses
its `FunctionInterface` objects. Register only interfaces whose libraries are
enabled. Linker flags do not fix incompatible tensor formats.

## Multi-schedule GEMM example

```bash
source /mosaic-artifact/scripts/mosaic_env_var.sh tblis,mkl
mkdir -p /tmp/gemm-example/code
cd /tmp/gemm-example
/mosaic-artifact/mosaic/build/bin/taco-multi-gemm --help
/mosaic-artifact/mosaic/build/bin/taco-multi-gemm \
  --dim=32 --density=1 --interfaces='tblis.*,mkl.*' \
  --constant-folding=true --benchmark_repetitions=3 \
  --benchmark_out=results.json --benchmark_out_format=json
```

The example uses `autoAccelerate`, Google Benchmark, and the shared example
helper. It saves timings in `results.json` and C in `code/schedule*.c`.
Compilation/assembly are outside the timed loop. GPU calls, when selected,
include wrapper transfers and setup in their host end-to-end measurement.

## Other installations and CUDA

The script requires Bash 4+ and a Linux C toolchain. Optional overrides are
`TBLIS_ROOT`, `MKLROOT` (or `MKL_INCLUDE_DIR` and `MKL_LIB_DIR`), `OPENBLAS_ROOT`,
`GSL_ROOT`/`GSL_HOME`, `SUITESPARSE_ROOT`, `CUDA_HOME`, and `CUDA_MATH_ROOT`.
Prefixes must not contain whitespace. For oneAPI MKL with libraries directly
in `lib`, explicitly set `MKL_LIB_DIR="$MKLROOT/lib"`.

CUDA interfaces/wrappers are included, but the default CPU image does not install
CUDA. Use an Ubuntu 22.04 x86-64 CUDA development base containing cuBLAS/cuSPARSE
with `--build-arg BASE_IMAGE=<image>` and `--build-arg WITH_CUDA=true`, then run
on an NVIDIA host with `--gpus all`. Mac Docker has no NVIDIA GPU access.
Native Delta builds need matching ARM libraries, not this image or its MKL.

For the NVIDIA HPC SDK's separate CUDA runtime and math-library installations,
set `CUDA_HOME` and `CUDA_MATH_ROOT` to the respective prefixes, then:

```bash
source scripts/mosaic_env_var.sh tblis,gsl,cuda
```

This enables cuBLAS/cuSPARSE with the selected CPU libraries. It does not
allocate a GPU or submit a job. Run GPU benchmarks on an allocated compute
node, not a login node.

Re-enter the local container with `docker start -ai mosaic-working`.
