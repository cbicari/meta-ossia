require ossia-score.inc

# The release source archive, not a git checkout. score has 39 submodules and
# libossia 44 more, plus ~20 addon repositories that ci/common.deps.sh clones
# separately -- a gitsm:// fetch would miss the addons entirely. The archive
# produced by ci/tarball.build.sh already contains all of it with the .git
# directories stripped, and is published (and GPG-signed) on every release.
# The support files (launcher, unit, limits) come from ossia-score.inc.
SRC_URI += "https://github.com/ossia/score/releases/download/v${PV}/ossia.score-${PV}-src.tar.xz \
            file://0001-linuxcheck-skip-without-X11.patch \
            file://0002-gfx-shared-Vulkan-decode-context-only-with-FFmpeg-7.1.patch \
            file://0003-gfx-capture-the-blend-side-by-copy.patch"
SRC_URI[sha256sum] = "f12c85ec96689b73e92b954589c39187a5ae9cfdf95db08d88c0e5f4dd862259"

S = "${UNPACKDIR}/ossia-score-${PV}"

# libossia takes Boost 1.87 to 1.90 from the system. scarthgap has 1.84, so
# libossia would download ossia's own Boost 1.90 headers during configure,
# which do_configure cannot do (3rdparty/libossia/cmake/deps/boost.cmake).
# The same archive, fetched here and unpacked where libossia looks before
# downloading. Header-only: it ends up inside score's binary (BSL-1.0).
SRC_URI += "https://github.com/ossia/sdk/releases/download/sdk31/boost_1_90_0.tar.gz;name=boost;subdir=ossia-score-${PV}/3rdparty/libossia/3rdparty"
SRC_URI[boost.sha256sum] = "3cf300cbe2dd1b6a536b733f62c1058e9fe91b1300692e89fdb017f505901c2c"
