# Leave the console reachable: exiting the X session should drop to the getty
# rather than restart Xorg. See 10-no-respawn.conf.
#
# Use Restart=on-failure instead if a board should survive an Xorg crash --
# that keeps the logout path working and only respawns on a non-zero exit.
FILESEXTRAPATHS:prepend := "${THISDIR}/${PN}:"

SRC_URI += "file://10-no-respawn.conf"

do_install:append() {
    install -d ${D}${systemd_system_unitdir}/xserver-nodm.service.d
    install -m 0644 ${UNPACKDIR}/10-no-respawn.conf \
        ${D}${systemd_system_unitdir}/xserver-nodm.service.d/10-no-respawn.conf
}

FILES:${PN} += "${systemd_system_unitdir}/xserver-nodm.service.d"
