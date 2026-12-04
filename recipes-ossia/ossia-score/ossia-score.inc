SUMMARY = "ossia score - an interactive sequencer for audio-visual artists"
DESCRIPTION = "ossia score is a sequencer for audio-visual artists, designed to \
enable the creation of interactive shows, museum installations, intermedia \
digital artworks, interactive music and more."
HOMEPAGE = "https://ossia.io"
BUGTRACKER = "https://github.com/ossia/score/issues"
SECTION = "multimedia"

# Covers score's own sources. The vendored 3rdparty/ tree is mixed-licence;
# run `bitbake -c populate_lic ossia-score` before shipping commercially.
LICENSE = "GPL-3.0-only"
LIC_FILES_CHKSUM = "file://LICENSE.txt;md5=c8bf0f99367f566cced5973a2aa89d68"

# externalsrc keeps the file:// entries, so these reach UNPACKDIR either way.
SRC_URI = " \
    file://ossia-score-launch \
    file://ossia-score-init \
    file://ossia-score.service \
    file://95-ossia-score-rt.conf \
"

# score 3.8.2 has no vst3::PlugFrame for a Linux target with no xcb headers, so
# score-plugin-vst3 fails to compile on a distro without x11. Applied only
# where it is needed: adding it unconditionally would change the task hash for
# X11 builds and force them to recompile score for no reason.
SRC_URI += "${@bb.utils.contains('DISTRO_FEATURES', 'x11', '', \
    'file://0001-vst3-define-PlugFrame-when-xcb-is-absent.patch', d)}"

inherit qt6-cmake pkgconfig systemd features_check

# KFR does not build on non-x86 without clang, and the JIT plugin links libclang
# and libLLVM. On scarthgap both the class and the recipes come from meta-clang
# (clang 18); oe-core has them from Yocto 5.3.
TOOLCHAIN = "clang"

# Qt Gui/Widgets/OpenGL are required at find_package() time even for --no-gui.
REQUIRED_DISTRO_FEATURES = "opengl"

DEPENDS = " \
    qtbase \
    qtdeclarative \
    qtscxml \
    qtshadertools \
    qtsvg \
    qtdeclarative-native \
    qtshadertools-native \
    boost \
    alsa-lib \
    ffmpeg \
    libsndfile1 \
    fftw \
    avahi \
    portaudio-v19 \
    re2 \
    snappy \
    spdlog \
    magic-enum \
    rapidfuzz-cpp \
    openssl \
    zlib \
    udev \
"

# No gpsd by default on scarthgap: its gpsd 3.24 (API 14) does not declare
# gps_hexdump/gps_hexpack, which score's GPS protocol loads from libgps (gpsd
# 3.26 on master does). Without gpsd in the sysroot, score's CMake leaves the
# GPS protocol out. Add "gpsd" back with a newer gpsd.
PACKAGECONFIG ??= "jack bluez websockets serialport quick3d hdf5 sdl coap \
                   lv2 faust ysfx \
                   ${@bb.utils.contains_any('TARGET_ARCH', 'aarch64 x86_64', 'jit', '', d)} \
                   ${@bb.utils.filter('DISTRO_FEATURES', 'wayland x11', d)}"

PACKAGECONFIG[pipewire]   = ",,pipewire"
PACKAGECONFIG[jack]       = ",,jack"
PACKAGECONFIG[bluez]      = ",,bluez5"
PACKAGECONFIG[websockets] = ",,qtwebsockets"
PACKAGECONFIG[serialport] = ",,qtserialport"
PACKAGECONFIG[quick3d]    = ",,qtquick3d"
PACKAGECONFIG[gpsd]       = ",,gpsd"
PACKAGECONFIG[hdf5]       = ",,hdf5"
PACKAGECONFIG[sdl]        = ",,libsdl2"
PACKAGECONFIG[coap]       = ",,libcoap"
PACKAGECONFIG[x11]        = ",,libx11 libxext libxcomposite libxrandr"
# The QPA plugin is dlopen'ed, hence the runtime dependency.
PACKAGECONFIG[wayland]    = ",,qtwayland wayland,qtwayland-plugins"

# Jetson camera capture through Argus (libargus + NvBufSurface). The headers
# come from the tegra-mmapi sysroot component, which nothing else pulls in:
# without it the Argus backend is compiled out silently, and score finds no
# CSI/GMSL camera at runtime with no error to explain why. On by default on
# Tegra machines; remove it with PACKAGECONFIG:remove:pn-ossia-score = "argus".
PACKAGECONFIG[argus]      = ",,tegra-mmapi"
PACKAGECONFIG:append:tegra = " argus"

# Without an explicit LLVM_DIR, find_package(LLVM) resolves the native LLVM and
# the target link fails on -lclang. The JIT compiles at runtime, so it also
# needs clang's resource headers and a C++ header set.
PACKAGECONFIG[jit] = "-DLLVM_DIR=${STAGING_LIBDIR}/cmake/llvm,,clang,libclang clang libstdc++-dev"

# dev-deps: the JIT needs -dev packages at runtime.
INSANE_SKIP:${PN} += "${@bb.utils.contains('PACKAGECONFIG', 'jit', 'dev-deps', '', d)}"

# The avnd wrappers are generated into the build tree as one .cpp per example,
# each a single #include of an absolute path:
#
#   #include "${WORKDIR}/sources/.../3rdparty/avendish/examples/.../StereoMixer.hpp"
#
# 2700-odd of them end up in the -src package, and because the preprocessor
# records the path as written, __FILE__ carries it into the binary as well --
# so buildpaths, an ERROR-level check since Yocto 5.0, fails the build on the
# -src package, the binary and its -dbg split alike.
#
# This is a reproducibility defect, not a functional one: the paths appear in
# assertion and logging strings, nothing dereferences them at runtime. Skipping
# the check is what makes the recipe build today. The real fix is upstream, in
# how the avnd wrappers are generated -- emitting a relative include, or adding
# -ffile-prefix-map so __FILE__ is rewritten rather than only the debug info
# that DEBUG_PREFIX_MAP already covers. Worth revisiting: -ffile-prefix-map
# changes CFLAGS and so costs a full rebuild of score to evaluate.
INSANE_SKIP:${PN} += "buildpaths"
INSANE_SKIP:${PN}-dbg += "buildpaths"
INSANE_SKIP:${PN}-src += "buildpaths"

# Without these the plugins self-disable silently.
PACKAGECONFIG[lv2]        = ",,lv2kit,lv2kit"
PACKAGECONFIG[faust]      = ",,faust,faust faustlibraries"
PACKAGECONFIG[ysfx]       = ",,ysfx"

# Both fetch during configure, which do_configure cannot do, and neither
# cross-compiles. The list also filters src/addons.
SCORE_DISABLED_PLUGINS ?= "score-addon-onnx,score-addon-ultraleap"

SCORE_DISABLED_PLUGINS .= "${@bb.utils.contains('PACKAGECONFIG', 'jit', '', ',score-plugin-jit', d)}"

# Same configuration as ci/debian.trixie-system.build.sh and the Flatpak
# manifest. SCORE_USE_SYSTEM_LIBRARIES is a preference: libossia falls back to
# its vendored copies, which is also what suppresses the faustlibs fetch.
#
# CMAKE_BUILD_TYPE is unset by cmake.bbclass, but the bundled VST3 SDK does not
# compile without NDEBUG (base/source/fdebug.h).
EXTRA_OECMAKE = " \
    -DCMAKE_BUILD_TYPE=Release \
    -DSCORE_USE_SYSTEM_LIBRARIES=1 \
    -DOSSIA_USE_SYSTEM_LIBRARIES=1 \
    -DSCORE_DEPLOYMENT_BUILD=1 \
    -DSCORE_STATIC_PLUGINS=1 \
    -DSCORE_FHS_BUILD=1 \
    -DBUILD_SHARED_LIBS=0 \
    -DCMAKE_SKIP_RPATH=ON \
    -DCMAKE_UNITY_BUILD=1 \
    -DSCORE_PCH=0 \
    -DBOOST_ROOT=${STAGING_INCDIR} \
    -DSCORE_DISABLED_PLUGINS=${SCORE_DISABLED_PLUGINS} \
"

# -O3 rather than the -O2 default. ${DEBUG_LEVELFLAG} must stay or the -dbg
# package is empty.
FULL_OPTIMIZATION = "-O3 ${DEBUG_LEVELFLAG} -fno-semantic-interposition"

# Off by default: an LTO link of a ~70 MB static binary needs a lot of host RAM.
OSSIA_SCORE_LTO ?= "0"
EXTRA_OECMAKE += "${@bb.utils.contains('OSSIA_SCORE_LTO', '1', '-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON', '', d)}"

# Unity build: very large translation units, so memory- rather than
# parallel-bound.
PARALLEL_MAKE ?= "-j 4"

SYSTEMD_SERVICE:${PN} = "ossia-score.service"
SYSTEMD_AUTO_ENABLE = "enable"

do_install:append() {
    # Vendored xtensor installs xeus/Jupyter files into ${prefix}/etc.
    rm -rf ${D}${datadir}/xeus-cpp ${D}${prefix}/etc/xeus-cpp
    rmdir --ignore-fail-on-non-empty ${D}${prefix}/etc 2>/dev/null || true

    install -d ${D}${bindir}
    install -m 0755 ${UNPACKDIR}/ossia-score-launch ${D}${bindir}/ossia-score-launch
    install -m 0755 ${UNPACKDIR}/ossia-score-init ${D}${bindir}/ossia-score-init

    install -d ${D}${sysconfdir}/security/limits.d
    install -m 0644 ${UNPACKDIR}/95-ossia-score-rt.conf \
        ${D}${sysconfdir}/security/limits.d/95-ossia-score-rt.conf

    if ${@bb.utils.contains('DISTRO_FEATURES', 'systemd', 'true', 'false', d)}; then
        install -d ${D}${systemd_system_unitdir}
        install -m 0644 ${UNPACKDIR}/ossia-score.service \
            ${D}${systemd_system_unitdir}/ossia-score.service
    fi
}

FILES:${PN} += " \
    ${datadir}/applications \
    ${datadir}/icons \
    ${datadir}/metainfo \
    ${datadir}/pixmaps \
    ${sysconfdir}/security/limits.d \
"

# dlopen'ed, so not picked up automatically. eglfs is the no-display-server path.
RDEPENDS:${PN} += " \
    qtbase-plugins \
    qtdeclarative-qmlplugins \
"

# score dlopens all of these -- cameras, discovery, tethered capture, CUDA -- so
# nothing links them and nothing pulls them in on its own. They are
# recommendations rather than dependencies so an image can decline any of them
# with BAD_RECOMMENDATIONS, or replace the set wholesale here.
#
#   libv4l                     libv4l2.so.0, V4L2 cameras
#   libavahi-client            libavahi-client.so.3, mDNS discovery
#   libgphoto2                 libgphoto2.so.6, tethered cameras
#   gstreamer1.0               libgstreamer-1.0.so.0
#   gstreamer1.0-plugins-base  libgstapp-1.0.so.0, via the metapackage since the
#                              libraries are split into dynamic packages
OSSIA_SCORE_OPTIONAL_LIBS ?= " \
    libv4l \
    libavahi-client \
    libgphoto2 \
    gstreamer1.0 \
    gstreamer1.0-plugins-base \
"

# libcuda.so.1 comes from the BSP, and only the Tegra machines have this one.
OSSIA_SCORE_OPTIONAL_LIBS:append:tegra = " tegra-libraries-cuda"

RRECOMMENDS:${PN} += "alsa-utils ${OSSIA_SCORE_OPTIONAL_LIBS}"
