SUMMARY = "ossia score, official ARM64 AppImage, unpacked, ONNX on the Jetson GPU"
DESCRIPTION = "ossia score ${PV} as released by ossia (linux-aarch64 AppImage), \
unpacked in /opt/ossia-score so it needs no FUSE. Its ONNX Runtime 1.27.1 is \
CPU only; its libonnxruntime.so.1 points to ort-shim instead, which serves \
ONNX Runtime 1.16.3 with the CUDA and TensorRT providers. For JetPack 5, until \
ossia-score's own ONNX add-on builds here (score-addon-onnx fetches ONNX \
Runtime during configure, and needs a newer one than L4T R35 can have)."
# score is GPL-3.0; the AppImage also bundles Qt, FFmpeg and more under their
# own licenses.
LICENSE = "GPL-3.0-only"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/GPL-3.0-only;md5=c79ff39f19dfec6d293b95dea7b07891"

APPIMAGE = "ossia.score-${PV}-linux-aarch64.AppImage"
SRC_URI = "https://github.com/ossia/score/releases/download/v${PV}/${APPIMAGE};unpack=0"
SRC_URI[sha256sum] = "5f689cf4ea01eac7ffd1a9eb93d0efe8b07daaa98641882a4e0274882c19567c"

SRC_URI += "file://ossia-score-gpu file://ossia-score-gpu.desktop"

S = "${UNPACKDIR}"
# The AppImage is aarch64, and ort-shim is Jetson only.
COMPATIBLE_MACHINE = "(tegra)"
COMPATIBLE_HOST = "aarch64.*-linux"
DEPENDS = "squashfs-tools-native"

# Qt's xcb plugin: the AppImage runs on an X11 session.
inherit features_check
REQUIRED_DISTRO_FEATURES = "x11"

# An AppImage is an ELF runtime followed by a squashfs image starting where
# the ELF's section headers end.
do_compile() {
    offset=$(python3 -c 'import struct, sys
h = open(sys.argv[1], "rb").read(64)
shoff = struct.unpack_from("<Q", h, 0x28)[0]
shentsize, shnum = struct.unpack_from("<HH", h, 0x3A)
print(shoff + shentsize * shnum)' ${UNPACKDIR}/${APPIMAGE})
    magic=$(dd if=${UNPACKDIR}/${APPIMAGE} bs=1 skip=$offset count=4 2>/dev/null)
    [ "$magic" = "hsqs" ] || bbfatal "no squashfs at offset $offset in ${APPIMAGE}"
    rm -rf ${B}/squashfs-root
    unsquashfs -no-xattrs -o $offset -d ${B}/squashfs-root ${UNPACKDIR}/${APPIMAGE}
}

do_install() {
    install -d ${D}/opt/ossia-score
    cp -R --no-dereference --preserve=mode,links ${B}/squashfs-root/. ${D}/opt/ossia-score/
    chown -R root:root ${D}/opt/ossia-score
    ln -sfn ${libdir}/ort-shim/libonnxruntime.so.1 ${D}/opt/ossia-score/usr/lib/libonnxruntime.so.1
    install -D -m 0755 ${UNPACKDIR}/ossia-score-gpu ${D}${bindir}/ossia-score-gpu
    install -D -m 0644 ${UNPACKDIR}/ossia-score-gpu.desktop ${D}${datadir}/applications/ossia-score-gpu.desktop
}

FILES:${PN} = "/opt/ossia-score ${bindir}/ossia-score-gpu ${datadir}/applications"

# What score's startup check and Qt's xcb plugin look for on the system:
# found missing on a Xavier NX desktop image (2026-12-02). PipeWire: score's check wants JACK or
# PipeWire for audio.
RDEPENDS:${PN} = "bash ort-shim \
    libxcb-xinput libxcb-sync libxcb-xfixes libxcb-shape libxcb-xkb libxkbcommon-x11 \
    libavahi-client pipewire wireplumber"

# Prebuilt binaries with their own bundled libraries: no stripping, no debug
# split, and none of them offered to other packages as a library provider.
INHIBIT_PACKAGE_STRIP = "1"
INHIBIT_PACKAGE_DEBUG_SPLIT = "1"
INHIBIT_SYSROOT_STRIP = "1"
EXCLUDE_FROM_SHLIBS = "1"
SKIP_FILEDEPS:${PN} = "1"
INSANE_SKIP:${PN} = "already-stripped file-rdeps ldflags textrel dev-so libdir staticdev arch buildpaths"
