# ossia score on Yocto / OpenEmbedded

`meta-ossia` builds ossia score into a bare-bones, flashable Linux image: kernel,
init, audio and GPU stacks, and score. No desktop environment. The goal is the
full score feature set on an appliance, not a small image.

## This branch: scarthgap

`scarthgap` is meta-ossia on Yocto 5.0 (LTS), for boards whose BSP stops
there. Today that is NVIDIA **Jetson Xavier**: Xavier never got JetPack 6,
and its last release, L4T R35.6 / JetPack 5.1.4, is only on meta-tegra's
`scarthgap-l4t-r35.x` branch. master carries whinlatter and the other boards;
the rest of this README describes master, so its `whinlatter-*` examples
read as `scarthgap-*` here.

```bash
./build.sh scarthgap-jetson-xavier-nx           # ossia-score-image, tegraflash archive
./build.sh scarthgap-jetson-xavier-nx-desktop   # the XFCE image
```

Flash the tegraflash archive with the board in recovery mode (`doflash.sh`
inside it, or initrd-flash for a root filesystem on NVMe).

| | |
|---|---|
| poky (oe-core only) | `scarthgap` at `1397cd85` (5.0.21 and later fixes) |
| meta-openembedded | `scarthgap` |
| meta-qt6 | `6.12`, which still declares scarthgap → Qt **6.12** |
| meta-clang | `scarthgap` → clang **18** |
| meta-tegra | `scarthgap-l4t-r35.x` → L4T R35.6, CUDA 11.4, TensorRT 8.5 |
| Boost | 1.84 in the sysroot; score builds with ossia's Boost 1.90 headers |
| GCC | 13 |
| CMake | 3.28 |

What differs from master:

- **Layer**: `LAYERSERIES_COMPAT` scarthgap, meta-clang required (clang is not
  in oe-core before 5.3). `UNPACKDIR` is defined as `WORKDIR` in `layer.conf`,
  so the recipes read as on master; the git recipes set `S = "${WORKDIR}/git"`.
  Fixes from master should cherry-pick as they are.
- **One LLVM**: the ossia distro makes meta-clang's `clang` the provider of
  `llvm` (meta-clang's README, "Providing LLVM"); with oe-core's `llvm` built
  too, the two collide. With another distro, copy those lines from
  `conf/distro/ossia.conf`.
- **No GPS protocol by default**: scarthgap's gpsd 3.24 lacks two functions
  score's GPS protocol needs, so `gpsd` is out of `ossia-score`'s default
  `PACKAGECONFIG`.
- **Boost**: libossia accepts 1.87 to 1.90 and otherwise downloads Boost during
  configure. `ossia-score_3.8.2.bb` fetches that archive (ossia/sdk `sdk31`)
  itself.
- **ONNX on the Jetson GPU**, for JetPack 5 only:
  - `onnxruntime` 1.16.3 with the CUDA and TensorRT providers, the newest that
    builds for L4T R35. Its CMake fetches the third-party sources pinned in
    `cmake/deps.txt` during `do_configure`, which has network.
  - `ort-shim`, which serves 1.16.3 to programs built for a newer ONNX Runtime
    C API (score 3.9 asks for API 27), with TensorRT FP16 and a persistent
    engine cache.
  - `ossia-score-bin` 3.9.0: score's release AppImage, unpacked, its ONNX
    Runtime replaced by ort-shim. An X11 desktop package, beside the source
    build, until `score-addon-onnx` builds here.
- **Not adapted yet**: `ossia-score-tegra-env` was written for L4T R36. On
  R35 there is no `nvidia_drm` module (the display is `tegra_udrm`), and the
  image's libjpeg is `libjpeg.so.62` where the preload names `libjpeg.so.8`,
  so neither its modeset option nor its preload applies as it is. The eglfs
  image (`ossia-score-image`) is not tested on Xavier yet; `ossia-score-bin`
  has been, on an X11 desktop.

## Which image do I want?

Three, differing in what starts at boot and what else is installed. All carry
the same score build.

| | `ossia-score-image` | `ossia-score-image-appliance` | `ossia-score-image-desktop` |
|---|---|---|---|
| Boots into | systemd; score starts as a service | score, as PID 1 | XFCE desktop |
| `IMAGE_FEATURES` | `ssh-server-openssh` | `""` -- none at all | + `x11-base`, `tools-debug` |
| ssh / getty | both | neither | both, root without a password |
| Networking, udev, journal | yes | no service manager to run them; `ossia-score-init` brings up the network itself | yes |
| score at boot | yes | yes | no -- start it by hand |
| Also carries | tzdata, ca-certificates, e2fsprogs, unit ordering | nothing beyond score, alsa-plugins and kernel modules | + gdb, strace, ltrace, vim, git, tmux, thunar |
| Recovery if score will not start | log in and fix it | console shell after three quick failures, else reflash | log in and fix it |
| Memory floor (qemux86-64) | more | 192 MB | most |
| Use it for | anything you need to reach over the network | fixed-function appliances | working on score itself |

`ossia-score-image-desktop` needs `x11` in `DISTRO_FEATURES`, which the ossia
distro leaves out because nothing else here wants it. That is a build
configuration change rather than a per-image one -- it alters how score itself
is configured -- so it has its own kas file per board and its own build
directory, and it shares no sstate with the other two:

```bash
./build.sh whinlatter-qemux86-64-desktop     # qemu
./build.sh whinlatter-raspberrypi5-desktop   # Pi 5 / CM5, writes a .wic.bz2
./build.sh whinlatter-orangepi-5-plus-desktop # Orange Pi 5 Plus, .wic.bz2
```

The two board variants are the same desktop delta composed onto
`whinlatter-raspberrypi5.yml` and `whinlatter-orangepi-5-plus.yml`; neither
shares sstate with the plain build of its own board, for the same reason.

The desktop image also removes `ossia-score.service` from
`sysinit.target.wants`. Left enabled, score would take DRM/KMS through eglfs
before the display manager starts, and the two would fight over the device.

The appliance variant only behaves as one if `init=/usr/bin/ossia-score-init`
actually reaches the kernel, and how that happens is per-BSP -- the recipe sets
`APPEND` and `CMDLINE`, which covers the Pi and qemu and does nothing on some
other BSPs. See "Adding a board" in `docs/extending.md`; the failure mode is an
image with no ssh, no getty and the default init, which is reflash-only.

`ossia-score-image` is the one to start from on a new board. Move to the
appliance once the board boots, the display works and score runs.

## What is pinned

| | |
|---|---|
| openembedded-core | `yocto-5.3.4` (**whinlatter**) |
| bitbake | `yocto-5.3.4` |
| meta-openembedded | `whinlatter` |
| meta-qt6 | `6.12` → Qt **6.12.0** |
| Boost | **1.89.0** (from oe-core) |
| GCC | **15** |
| CMake | 4.1.2 |
| ffmpeg | 8.0 |
| C library | **glibc** |

There is no `poky/whinlatter` branch — poky stops at walnascar — so the stack is
openembedded-core plus bitbake directly, and the distro config lives here
(`meta-ossia/conf/distro/ossia.conf`) instead of coming from meta-poky.

Boost 1.89 falls inside the window libossia probes
(`3rdparty/libossia/cmake/deps/boost.cmake`, `find_package(Boost 1.N EXACT)` from
`BOOST_MINOR_LATEST` down to `BOOST_MINOR_MINIMAL`). That matters: outside it,
the CMake code falls back to downloading a Boost tarball at configure time,
which cannot work under BitBake's offline `do_configure`. If you move this layer
to a newer series, check that pairing first — wrynose is 1.90 (fine), oe-core
master is 1.91 (needs `BOOST_MINOR_LATEST` bumped in libossia).

`LAYERSERIES_COMPAT` also declares `wrynose` and `blacksail`; nothing in the
recipes depends on anything that changed between those series. blacksail
additionally needs meta-qt6 to declare compatibility, which it currently does
not.

## Building

Needs [kas](https://github.com/siemens/kas) (`pip install kas`) and the standard
Yocto host packages.

On **Ubuntu 24.04** three things bite before any of that works. BitBake needs
unprivileged user namespaces, which 24.04 restricts by default -- every build
otherwise stops immediately with `User namespaces are not usable by BitBake,
possibly due to AppArmor`:

```bash
echo "kernel.apparmor_restrict_unprivileged_userns=0" \
  | sudo tee /etc/sysctl.d/60-bitbake-userns.conf
sudo sysctl --system
```

A `sysctl.d` file rather than a bare `sysctl -w`, so it survives a reboot;
`unshare --user --map-root-user true` succeeding is the check. Several host
packages are missing from a default install (`gawk diffstat texinfo chrpath
socat lz4 pigz python3-git python3-subunit`). And PEP 668 makes 24.04 refuse
`pip install --user kas`, so use a venv or `pipx`.

```bash
./build.sh                                    # qemux86-64
./build.sh whinlatter-raspberrypi5            # Pi 5 / CM5, writes a .wic.bz2
./build.sh whinlatter-raspberrypi5-desktop    # the same board, XFCE image
./build.sh whinlatter-orangepi-5-plus         # Orange Pi 5 Plus (RK3588)
./build.sh whinlatter-orangepi-5-plus-desktop # the same board, XFCE image
OSSIA_YOCTO_TARGET=ossia-score-image-appliance ./build.sh
```

Both board images are a single `.wic.bz2`, written straight to an SD card, eMMC
or NVMe -- `bmaptool copy <image>.wic.bz2 /dev/sdX`, or `bzcat` piped to `dd` if
you have no `bmaptool`. The bootloader is inside the image, in the raw sectors
the Rockchip and Pi boot ROMs look at, so there is nothing to flash separately.

Budget several hours and 90–120 GB for the first build. `DL_DIR` and
`SSTATE_DIR` default to alongside the build directory so every machine shares
them; override them in `local.conf` to put them elsewhere. `rm_work` is on.

Bring `core-image-minimal` up on your target *before* adding score. Debugging a
fresh BitBake setup and a Qt cross-build at the same time is how these ports
stall.

### Running it

```bash
./run.sh                       # qemux86-64, boots and opens a viewer
OSSIA_QEMU_MEM=4096 ./run.sh   # more RAM
```

`run.sh` uses KVM and virgl, which together are worth about 6x on power-to-GUI,
and displays over VNC. Without `kvm` every guest instruction is interpreted and
the whole system is roughly 3x slower, which distorts any measurement.

then on the target:

```bash
ossia-score-launch cli --script /path/to/scene.js   # headless
ossia-score-launch eglfs                            # GPU, straight to DRM/KMS
ossia-score-launch vulkan                           # vkkhrdisplay
```

With no argument the mode comes from `OSSIA_SCORE_MODE`, and failing that from
whatever looks usable (wayland, then X11, then eglfs if `/dev/dri/card0` exists,
then `cli`). Setting the variable is how an image picks a backend without
overriding `ExecStart` in the unit; the appliance path reads it from
`/etc/profile.d`, since `ossia-score-init` sources those before starting score.

### Choosing between eglfs and vkkhrdisplay

Both render straight to DRM/KMS with no display server, but they are not
interchangeable. Qt's vkkhrdisplay plugin creates only
`QSurface::VulkanSurface` windows — `createPlatformWindow()` in
`qvkkhrdisplayintegration.cpp` warns and assumes `VulkanSurface` for anything
else — and it has neither a hardware cursor nor multi-screen support. score's
main UI is Qt Widgets, so `vulkan` mode has not been verified to bring the
editor up; treat it as usable for a Vulkan-only render path rather than as a
drop-in replacement for eglfs. eglfs is the tested path.

On Tegra specifically, eglfs needs one variable set. Qt picks
`eglfs_kms_egldevice` on its own, which lands on the host1x node that has no
KMS, and score dies with zero screens. `ossia-score-tegra-env` ships the fix
(`QT_QPA_EGLFS_INTEGRATION=eglfs_kms`) as both a systemd drop-in and a
`profile.d` snippet, so the systemd and appliance paths agree. That variable is
read by the eglfs plugin alone, so the package is inert — not conflicting —
if you select vkkhrdisplay, wayland or xcb instead.

`ossia-score.service` is **enabled by default** (`SYSTEMD_AUTO_ENABLE` in the
recipe), so `ossia-score-image` boots straight into score without being asked.
`systemctl disable ossia-score` if you want the image to come up at a shell
instead. To confirm on a built rootfs rather than trusting the variable:

    debugfs -R "stat /etc/systemd/system/sysinit.target.wants/ossia-score.service" \
      tmp/deploy/images/<machine>/<image>.ext4

### No init system at all

For a fixed-function appliance that will never touch the network, score can be
PID 1:

```
init=/usr/bin/ossia-score-init
```

**Not `init=/usr/bin/ossia-score` directly** — that panics the kernel roughly
50 ms after handoff:

```
Kernel panic - not syncing: Attempted to kill init! exitcode=0x0000000b
```

Two separate reasons, both fatal on their own. score dies immediately in an
environment with no `/proc` and no `/sys` (Mesa enumerates DRM devices through
`/sys/class/drm`), and because it is PID 1 the SIGSEGV becomes a panic instead
of an exit. `ossia-score-init` is a ~30-line shell script that mounts what is
missing, sets `XDG_RUNTIME_DIR`/`XDG_CACHE_HOME`, and then runs score **as a
child in a restart loop rather than `exec`ing it** — so a crash restarts rather
than panicking, and PID 1's zombie reaping covers the VST/VST3/CLAP puppets and
Faust processes score forks. `CONFIG_DEVTMPFS_MOUNT=y` means `/dev`, including
`/dev/dri`, is already populated without udev, which is the one piece that would
otherwise be genuinely awkward.

Verified on qemux86-64: the full UI comes up, with no systemd, no udev, no
getty, no journal. Measured from qemu start, software rasteriser, KVM, 8 vCPU:

| | |
|---|---|
| kernel init done | 1.07s |
| score's first output | 1.20s |
| engine listening | 1.33s |
| GL context created | 1.37s |
| startup chatter ends | 1.53s |

Against the systemd path measured the same way — the two runs agree on kernel
init to within 11 ms, which is what makes the rest comparable:

| | `init=` | systemd |
|---|---|---|
| kernel init done | 1.066s | 1.077s |
| score's first output | **1.203s** | 2.371s |
| engine listening | **1.326s** | 2.508s |

So dropping init saves about **1.2s** of pre-score userspace. Treat that as an
upper bound: getting score's output onto the serial console under systemd needs
`systemd.journald.forward_to_console=1`, and echoing the journal to a UART is
itself not free, so some of the gap is the measurement. Note also that score's
own startup dominates either way — this is ~1.2s off a figure where score itself
accounts for several seconds.

What you give up is worth stating plainly: no hotplug (a USB MIDI interface or a
display connected after boot will not appear), no networking, no ssh, no logs.
That is a different set of trade-offs from the systemd image, not a strictly
better one — the systemd path reaches the same UI and keeps all of it.

One thing to fix before shipping this mode: score's startup update check stalls
for **~2.8s** on DNS when there is no network (`Host ossia.io not found`, then
the `addons.json` fetch). It does not block first paint, but it is pure waste on
an offline appliance. See the `StartScreen.hpp` note in the upstream list.

## Sizing and boot time

score's resident set is **~250 MB** once the UI is up, of which ~110 MB is
dirty; the rest is file-backed and evictable. Measured floors on qemux86-64:
**192 MB** for `ossia-score-image-appliance`, and more for `ossia-score-image`,
which also carries systemd. Below that score is OOM-killed during startup, where
it transiently allocates well above its steady state. **Budget 512 MB or more.**

Measured power-to-GUI on qemux86-64 with 2 GB, from power-on to the start screen
being painted:

| | KVM + virgl | KVM, software GL | TCG, software GL |
|---|---|---|---|
| kernel | 1.05s | 0.66s | 1.93s |
| score forked | 2.36s | 1.76s | 6.48s |
| score's own startup | **0.64s** | 4.3s | 11.9s |
| **start screen painted** | **≈3.0s** | 6.1s | 18.4s |
| `Startup finished` (systemd) | 2.64s | 1.84s | 7.26s |
| RSS | 206 MB | 312 MB | 312 MB |

The third column is what you get by accident, so it is worth being explicit: the
`kvm` argument and a GPU account for a 6x difference in power-to-GUI, and most
of what looks like "score is slow to start" is neither score nor this layer.

For the middle and left columns, qemu needs a virtio GPU. runqemu's
`egl-headless` option gives one:

```bash
runqemu kvm slirp snapshot egl-headless ossia-score-image qemuparams='-m 2048'
```

Nothing has to be rebuilt for this -- mesa enables the `virgl` Gallium driver
whenever `opengl` is in `DISTRO_FEATURES`, and qemu-system-native picks up
`virglrenderer` on the same condition. To confirm it actually engaged, check
that score logs no "Running on a software rasterizer" warning and that
`/sys/class/drm/` has a `renderD*` node (plain stdvga has none). Note that
`screendump` cannot capture under `egl-headless` -- there is no host surface --
so verify through `/sys/kernel/debug/dri/0/state` instead, where the scanout
framebuffer should show `allocated by = ossia-score`.

The service starts at `sysinit.target` with `DefaultDependencies=no`, ordered
only after `local-fs.target` and udev, so score forks 8 ms after the root
filesystem is up -- ahead of `basic.target` and `multi-user.target`. Networking,
avahi, bluetooth and sshd all come up during the several seconds score spends in
its own startup, which is time that would otherwise be spent waiting.

What is left is almost entirely score's own initialisation, and most of that is
software rasterisation: qemu has no GPU, so Qt falls back to LLVMpipe. On real
hardware with a working DRM driver that portion largely disappears. Enabling
virtio-gpu with virgl would remove it here too.

## What score itself needs

The distro drops `x11` from `DISTRO_FEATURES`, which means score is built with no
X11 or xcb headers at all. That requires the X11-optional changes in
`src/linuxcheck`, `score-plugin-gfx` and `score-plugin-vst3` (score PR #2170).
Without them, configure fails on `X11_X11_INCLUDE_PATH` being `NOTFOUND` before
anything is compiled. Add `x11` back to `DISTRO_FEATURES` if you are building an
older score.

`rapidfuzz-cpp` is packaged here (`recipes-support/`) because libossia calls
`find_package(rapidfuzz CONFIG REQUIRED)` under `OSSIA_USE_SYSTEM_LIBRARIES`,
which aborts before its own vendored fallback can run. libossia PR #919 fixes
that upstream; once it lands the recipe becomes optional rather than required.

## Feature coverage

Everything that cross-compiles is built — all plugins, all addons. Two
exclusions, both technical rather than size-driven, via `SCORE_DISABLED_PLUGINS`
in the recipe:

- **`score-addon-onnx`** — `FetchContent`s a *prebuilt x86_64* onnxruntime during
  configure. Needs the network, and the binaries do not cross-compile.
- **`score-addon-ultraleap`** — pulls a proprietary SDK at configure time.

`score-plugin-lv2`, `score-plugin-faust` and `score-plugin-ysfx` are built
against recipes in `meta-ossia/recipes-support` (lv2kit, faust, faustlibraries,
ysfx). They use `find_package(...)` + `if(NOT TARGET ...) return()`, so dropping
a PACKAGECONFIG silently drops the plugin rather than failing the build.

`score-plugin-jit` needs LLVM and Clang for the target, which is an hour of
build time and ~58 MB of packages; `PACKAGECONFIG:remove:pn-ossia-score = "jit"`
turns it off. Everything else — gfx, JS, media, VST3, CLAP, Pd, protocols, the
whole avnd plugin set and the remaining 18 addons — builds from the vendored
tree.

`SCORE_USE_SYSTEM_LIBRARIES=1` is set, but it is a *preference*: libossia's
`cmake/deps/*.cmake` fall back to the vendored copy when a package is missing, so
the many dependencies with no OE recipe (fmt, rapidfuzz, rubberband,
libsamplerate, zita, …) resolve in-tree. It is also what suppresses the
faustlibs `ExternalProject` git fetch, which would otherwise need the network
during `do_compile`.

## Performance

- `-O3` for score (`FULL_OPTIMIZATION` in the recipe); OE's default is `-O2`.
  Debug flags are left alone so `-dbg` packages still work.
- Release build, unity build, static plugins — one binary, no plugin `.so`
  indirection, no rpath lookups.
- LTO is available but **off** by default: score links a single ~70 MB static
  binary out of a unity build, and an LTO link at that size is very
  memory-hungry on the build host. `OSSIA_SCORE_LTO = "1"` enables it.
- Realtime scheduling is configured — `95-ossia-score-rt.conf` grants the
  `audio` group `rtprio 95` and unlimited `memlock`, and the systemd unit
  repeats those (units do not go through PAM). Without them the engine xruns
  under load.
- FFT goes through FFTW rather than KFR. That is what libossia selects for GCC
  builds (`3rdparty/libossia.cmake`), and it is deliberate — `.cninja/developer-gcc.cmake`
  turns KFR off for GCC.
- Per-machine CPU tuning is `DEFAULTTUNE`'s job. `qemux86-64` is generic; set it
  for real hardware.

## Source

By default score is built from the **release source archive**, not a git
checkout: score has 39 submodules, libossia 44 more, and `ci/common.deps.sh`
clones ~20 addon repositories separately, so a `gitsm://` fetch of score alone
would silently produce a build with no addons. The archive from
`ci/tarball.build.sh` contains all of it and is published on every release.

To build a local checkout instead, set in `local.conf`:

```
SCORE_SRC_ROOT = "/path/to/score"
```

`ossia-score_git.bb` then takes over (it skips itself when `SCORE_SRC_ROOT` is
unset). Submodules and addons must already be present — `git submodule update
--init --recursive` plus `ci/common.deps.sh LINUX` — since `externalsrc` has no
`do_fetch`. That path is deliberately **not reproducible**: two people get
whatever is in their own tree.

### What a rebuild costs

Changing one file does **not** rebuild the world: BitBake re-runs `ossia-score`
from `do_compile` onward and everything else restores from sstate. Two things
decide what that actually costs.

**Unity granularity is the target, not the file.** score sets
`CMAKE_UNITY_BUILD_BATCH_SIZE 5000`, which is effectively infinite, so each
target becomes exactly one translation unit — 84 of them across the project.
Editing one `.cpp` recompiles every source in its target as a single TU:

| edited | cost |
|---|---|
| a file in a small plugin | seconds to minutes |
| a file in `score-plugin-avnd` | its whole TU — the heaviest, tens of minutes and >14 GB resident |
| a widely included `score-lib-*` header | many of the 84 chunks |
| anything | plus the static relink and `do_install`/`do_package`/`do_package_qa` |

Lowering the batch size, or `UNITY_BUILD OFF` on the target being worked on
(as `hwinfo.cmake` already does, for a different reason), trades total build
time for much better incremental turnaround.

**Incremental only works if the build tree survives.** `externalsrc` builds in
`${WORKDIR}/build` and ninja reuses it, so `rm_work` would throw away exactly
what makes the next build fast. Add `RM_WORK_EXCLUDE += "ossia-score"` to any
build directory you intend to iterate in.

There is also a trap that made score rebuild when *nothing* had changed, fixed
in `ossia-score_git.bb` and worth knowing about: oe stamps `SOURCE_DATE_EPOCH`
from a `do_unpack` postfunc whose helper only consults git when `SRC_URI` names
a git fetcher. With `externalsrc` the `SRC_URI` is `file://` only, so it falls
through to the newest mtime in the checkout — and a bare `git fetch` was enough
to change score's task hash and buy a full rebuild. Setting `SOURCE_DATE_EPOCH`
does not help, because the stamp is written by the function rather than read
from the variable; the recipe replaces the function instead.

## Debugging score on a target

`./debug.sh` cross-debugs the score running on a board, with the symbols kept on
the build host. score links every plug-in into one static binary, so its split
DWARF runs well over a gigabyte -- more than the free space on a typical
appliance rootfs, and the reason the `-dbg` package is not the answer.

    ./debug.sh fetch <build-dir> --sysroot-from root@10.0.0.2
    ./debug.sh attach root@10.0.0.2

`fetch` pulls the stripped binary, the debug info and the debug sources out of
the bitbake work directory, lays the debug file out under `.build-id/` where gdb
finds it, and optionally copies the target's `/usr/lib` as a sysroot so gdb does
not fetch every library over the gdbserver connection. It works only because
`ossia-score.inc` sets `RM_WORK_EXCLUDE += "ossia-score"`; without that
`do_rm_work` deletes all three.

`attach` refuses to start when the build IDs differ, rather than handing back a
plausible backtrace built from the wrong symbols. It uses `gdbserver --multi`
and `target extended-remote`, so `run` and `kill` work -- plain `target remote`
answers `run` with *"The 'remote' target does not support 'run'"*.

## Extending it

`docs/extending.md` covers adding a board, an application or a library,
updating one, changing how a library is built, changing the kernel
configuration, and writing an image to hardware.

## Known rough edges

- `cmake/ScoreDeploymentLinux.cmake` runs `dpkg --print-architecture` and reads
  `/etc/lsb-release` at configure time to populate CPack variables. Under
  BitBake it reads the *host* distro. Harmless (nothing consumes those variables
  here) but it makes configure non-reproducible; worth guarding behind
  `NOT CMAKE_CROSSCOMPILING` upstream.
- `ossia_git_info.cmake` shells out to `git describe`; from a tarball it yields
  `GIT-NOTFOUND` in the version string.
- `inherit qt6-cmake` passes Qt's `-DINSTALL_*DIR` variables, which score does
  not consume. CMake will warn about unused variables. Harmless.
- The image is not size-tuned, by design. Measured on qemux86-64: the stripped
  `ossia-score` binary is **83 MB** (109 MB before stripping) since everything is
  statically linked into it, `.wic.xz` is **186 MB** and `.ext4.zst` **230 MB**,
  across 901 packages. The `common/qtfeatures` file in the `ossia/sdk` repo is a
  ready-made minimal Qt configuration if that ever matters.
