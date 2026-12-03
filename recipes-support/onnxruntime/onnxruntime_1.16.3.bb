SUMMARY = "ONNX Runtime inference engine, with the CUDA and TensorRT execution providers"
HOMEPAGE = "https://onnxruntime.ai/"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://LICENSE;md5=0f7e3b1308cb5c00b372a6e78835732d"

# 1.16 for L4T R35 / JetPack 5 (CUDA 11.4, cuDNN 8.6, TensorRT 8.5): from
# 1.17 ONNX Runtime asks for CUDA 11.8 on JetPack 5, and from 1.18.1 its
# TensorRT provider calls TensorRT 8.6 APIs. Built for sm_72 (Xavier) and
# tested on a Xavier NX 16 GB; score reaches it through ort-shim.
#
# Microsoft's GitHub repository is gone: the release tarball comes from
# Fedora's lookaside cache. It is GitHub's archive of tag v1.16.3, commit
# 2ac381c55397dffff327cc6efecf6f95a70f90a1 (per Software Heritage).
SRC_URI = " \
    https://src.fedoraproject.org/repo/pkgs/rpms/onnxruntime/${BP}.tar.gz/sha512/f2fec4ded88da6bf67ae7d0aa3082736cb3b8ba29e723b5a516d7632b68ce02aed461f24d3e82cbab20757729e0ab45d736bd986c9b7395f2879b16a091c12a1/${BP}.tar.gz \
    file://0001-cmake-keep-compiler-flags-out-of-the-build-info.patch \
    git://gitlab.com/libeigen/eigen.git;protocol=https;nobranch=1;name=eigen;destsuffix=${BP}/cmake/external/eigen \
"
SRC_URI[sha256sum] = "d26b8a7eed1df4440aa3d8eac5049980cbe585514ccedfda809712051a4b1721"
# Eigen at the commit cmake/deps.txt names. Not through FetchContent: GitLab
# has regenerated its archive since, and deps.txt's SHA1 no longer matches.
# Inside S, so that the debug prefix maps cover its headers.
SRCREV_eigen = "e7248b26a1ed53fa030c5c459f7ea095dfd276ac"

S = "${UNPACKDIR}/${BP}"
OECMAKE_SOURCEPATH = "${S}/cmake"

COMPATIBLE_MACHINE = "(tegra)"

# cuda: meta-tegra's nvcc setup, with gcc 10 as nvcc's host compiler
# (CUDA 11.4 rejects gcc 13). CUDA_ARCHITECTURES comes from the machine
# (72 on Xavier), so only sm_72 code is generated.
inherit cmake cuda python3native

# nvcc's host compiler does not get the distro's CXXFLAGS: give it the
# prefix maps too, or the .cu source paths end up in the CUDA provider.
CUDA_NVCC_EXTRA_FLAGS = "${@' '.join('-Xcompiler ' + f for f in d.getVar('DEBUG_PREFIX_MAP').split())}"

# tensorrt-plugins (the prebuilt one on L4T) has libnvonnxparser and
# libnvinfer_plugin.
DEPENDS += "cudnn tensorrt-core tensorrt-plugins"

# The other third-party sources listed in cmake/deps.txt (abseil, protobuf
# 21.12, onnx, flatbuffers, re2...) are downloaded by CMake's FetchContent
# during do_configure, at the URLs and SHA1s ORT pins, and linked in
# statically. NEVER keeps the sysroot's own copies (protobuf 4.x...) out of
# the build. When cross-compiling, ORT also downloads protoc 21.12 for the
# build host (deps.txt protoc_linux_x64) and generates the ONNX sources with
# it.
do_configure[network] = "1"

# Release: -DNDEBUG on top of the distro's -O2. The warnings-as-errors that
# ORT turns on for its own targets are for its CI (build.py turns them off
# the same way). Git: the build info would describe whatever repository
# happens to contain the build directory.
EXTRA_OECMAKE = " \
    --compile-no-warning-as-error \
    -DCMAKE_BUILD_TYPE=Release \
    -DFETCHCONTENT_FULLY_DISCONNECTED=OFF \
    -DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=NEVER \
    -DFETCHCONTENT_QUIET=OFF \
    -DCMAKE_TLS_VERIFY=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_Git=ON \
    -Dprotobuf_WITH_ZLIB=OFF \
    -Donnxruntime_USE_PREINSTALLED_EIGEN=ON \
    -Deigen_SOURCE_PATH=${S}/cmake/external/eigen \
    -Donnxruntime_BUILD_SHARED_LIB=ON \
    -Donnxruntime_ENABLE_PYTHON=OFF \
    -Donnxruntime_BUILD_UNIT_TESTS=ON \
    -Donnxruntime_RUN_ONNX_TESTS=OFF \
    -Donnxruntime_ENABLE_CPU_FP16_OPS=OFF \
    -Donnxruntime_USE_CUDA=ON \
    -Donnxruntime_CUDA_VERSION=${CUDA_VERSION} \
    -Donnxruntime_CUDA_HOME=${STAGING_DIR_HOST}/usr/local/cuda-${CUDA_VERSION} \
    -Donnxruntime_NVCC_THREADS=1 \
    -Donnxruntime_USE_TENSORRT=ON \
    -Donnxruntime_USE_TENSORRT_BUILTIN_PARSER=ON \
"

# Only what gets installed: "all" would also build the unit tests
# (onnxruntime_test_all, a second copy of the CUDA provider...). The unit
# tests have to be ON for onnxruntime_perf_test to exist; onnx_test_runner
# is built because ORT's install rules include it.
OECMAKE_TARGET_COMPILE = "onnxruntime onnxruntime_providers_shared \
    onnxruntime_providers_cuda onnxruntime_providers_tensorrt \
    onnxruntime_perf_test onnx_test_runner"

do_install:append() {
    # No install rule for it upstream.
    install -m 0755 ${B}/onnxruntime_perf_test ${D}${bindir}/
    # The name programs look for (score's ONNX add-on: libonnxruntime.so.1);
    # upstream's SONAME is libonnxruntime.so.1.16.3.
    ln -sf libonnxruntime.so.${PV} ${D}${libdir}/libonnxruntime.so.1
}

PACKAGE_BEFORE_PN = "${PN}-tools"
FILES:${PN}-tools = "${bindir}/onnxruntime_perf_test ${bindir}/onnx_test_runner"

# The execution providers are unversioned modules that libonnxruntime.so
# dlopen()s from its own directory: runtime package, not -dev.
FILES_SOLIBSDEV = "${libdir}/libonnxruntime${SOLIBSDEV}"
FILES:${PN} += "${libdir}/libonnxruntime_providers_*.so"
