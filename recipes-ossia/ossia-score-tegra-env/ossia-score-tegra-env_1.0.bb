SUMMARY = "Tegra runtime environment for ossia score"
DESCRIPTION = "\
Three things score needs on Tegra and nowhere else. \
\
It turns NVIDIA DRM modesetting on: with nvidia_drm.modeset=0, DRM registers no \
KMS objects at all, /sys/class/drm holds only the tegra234-host1x node and no \
connector, and eglfs fails to find a display under every integration. \
\
It pins the eglfs backend to eglfs_kms. Both eglfs_kms and eglfs_kms_egldevice \
work once modesetting is on; eglfs_kms is simply the one this image is tested \
against. \
\
And it preloads the stock libjpeg so that libnvjpeg -- which Argus pulls in, and \
which exports the libjpeg API unversioned over a Tegra-extended struct -- cannot \
interpose on Qt and GStreamer. \
\
The modeset option is a modprobe.d file, read before nvidia_drm loads from the \
rootfs. The other two ship twice, as a systemd drop-in for ossia-score.service \
and as a profile.d snippet, so the systemd path and the appliance path agree -- \
ossia-score-init sources /etc/profile.d/*.sh before starting score."

LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = " \
    file://10-tegra-eglfs.conf \
    file://ossia-score-tegra-eglfs.sh \
    file://20-tegra-libjpeg.conf \
    file://ossia-score-tegra-libjpeg.sh \
    file://nvidia-drm-modeset.conf \
"

# Config files only. QT_QPA_EGLFS_INTEGRATION is read by the eglfs plugin alone
# -- it is inert under any other QPA -- and the preload names a library that is
# on every image, so this is a no-op rather than a conflict on a board that does
# not need it.
#
# Not allarch: the preload path is ${libdir}, which is not the same on every
# machine.
inherit systemd

do_install() {
    install -d ${D}${systemd_system_unitdir}/ossia-score.service.d
    install -m 0644 ${UNPACKDIR}/10-tegra-eglfs.conf \
        ${D}${systemd_system_unitdir}/ossia-score.service.d/10-tegra-eglfs.conf

    install -m 0644 ${UNPACKDIR}/20-tegra-libjpeg.conf \
        ${D}${systemd_system_unitdir}/ossia-score.service.d/20-tegra-libjpeg.conf

    install -d ${D}${sysconfdir}/profile.d
    install -m 0644 ${UNPACKDIR}/ossia-score-tegra-eglfs.sh \
        ${D}${sysconfdir}/profile.d/ossia-score-tegra-eglfs.sh
    install -m 0644 ${UNPACKDIR}/ossia-score-tegra-libjpeg.sh \
        ${D}${sysconfdir}/profile.d/ossia-score-tegra-libjpeg.sh

    install -d ${D}${sysconfdir}/modprobe.d
    install -m 0644 ${UNPACKDIR}/nvidia-drm-modeset.conf \
        ${D}${sysconfdir}/modprobe.d/nvidia-drm-modeset.conf

    sed -i -e "s|@LIBDIR@|${libdir}|g" \
        ${D}${systemd_system_unitdir}/ossia-score.service.d/20-tegra-libjpeg.conf \
        ${D}${sysconfdir}/profile.d/ossia-score-tegra-libjpeg.sh
}

FILES:${PN} = " \
    ${systemd_system_unitdir} \
    ${sysconfdir}/profile.d \
    ${sysconfdir}/modprobe.d \
"

RDEPENDS:${PN} = "ossia-score"
