SUMMARY = "ONNX Runtime C API shim: programs built for a newer ONNX Runtime on 1.16.3"
DESCRIPTION = "A libonnxruntime.so.1 that serves ONNX Runtime 1.16.3's C API to \
callers asking for a newer one (ossia score 3.9 asks for API 27), so they get \
1.16.3's CUDA and TensorRT providers on Jetson Xavier. See ort-shim.c."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

# ort-shim-stubs.h is generated from the OrtApi order (files/gen-stubs.py,
# files/ortapi-order.py, files/ortapi-1.33.txt), when a newer score asks for
# entries past 1.33.
SRC_URI = "file://ort-shim.c file://ort-shim-stubs.h file://ort-shim-check.c"
S = "${UNPACKDIR}"

COMPATIBLE_MACHINE = "(tegra)"

DEPENDS = "onnxruntime"

do_compile() {
    ${CC} ${CFLAGS} ${LDFLAGS} -Wall -shared -fPIC -pthread \
        -I${STAGING_INCDIR}/onnxruntime \
        -DORT_SHIM_DEFAULT_REAL='"${libdir}/libonnxruntime.so.1.16.3"' \
        -Wl,-soname,libonnxruntime.so.1 \
        -o ${B}/libonnxruntime.so.1 ${S}/ort-shim.c -ldl
    ${CC} ${CFLAGS} ${LDFLAGS} -Wall -I${STAGING_INCDIR}/onnxruntime \
        -o ${B}/ort-shim-check ${S}/ort-shim-check.c -ldl
}

# In a directory of its own: it is meant to be dlopen'ed by path (score's
# bundled libonnxruntime.so.1 points to it), never found by the loader in
# place of the real ONNX Runtime.
do_install() {
    install -d ${D}${libdir}/ort-shim ${D}${bindir}
    install -m 0755 ${B}/libonnxruntime.so.1 ${D}${libdir}/ort-shim/
    install -m 0755 ${B}/ort-shim-check ${D}${bindir}/
}

# ort-shim-check: a TensorRT session the way score creates one, to see that
# the engine cache is used (files/ort-shim-check.c).
FILES:${PN} = "${libdir}/ort-shim ${bindir}/ort-shim-check"
RDEPENDS:${PN} = "onnxruntime"
# Its soname is ONNX Runtime's usual one: never offer it as that library.
# (PRIVATE_LIBS, not EXCLUDE_FROM_SHLIBS, which also skips working out the
# package's own library dependencies.)
PRIVATE_LIBS:${PN} = "libonnxruntime.so.1"
