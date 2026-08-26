SUMMARY = "Tegra runtime environment for ossia score"
DESCRIPTION = "\
Two settings score needs on Tegra and nowhere else. It pins the eglfs backend \
to eglfs_kms, where Qt otherwise selects eglfs_kms_egldevice, lands on the \
host1x node that has no KMS, and score dies with zero screens; and it preloads \
the stock libjpeg so that libnvjpeg, which Argus pulls in and which exports the \
libjpeg API unversioned over a Tegra-extended struct, cannot interpose on Qt \
and GStreamer. Each ships as a systemd drop-in for ossia-score.service and a \
profile.d snippet, so the systemd path and the appliance path agree -- \
ossia-score-init sources /etc/profile.d/*.sh before starting score."

LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = " \
    file://10-tegra-eglfs.conf \
    file://ossia-score-tegra-eglfs.sh \
    file://20-tegra-libjpeg.conf \
    file://ossia-score-tegra-libjpeg.sh \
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

    sed -i -e "s|@LIBDIR@|${libdir}|g" \
        ${D}${systemd_system_unitdir}/ossia-score.service.d/20-tegra-libjpeg.conf \
        ${D}${sysconfdir}/profile.d/ossia-score-tegra-libjpeg.sh
}

FILES:${PN} = " \
    ${systemd_system_unitdir} \
    ${sysconfdir}/profile.d \
"

RDEPENDS:${PN} = "ossia-score"
