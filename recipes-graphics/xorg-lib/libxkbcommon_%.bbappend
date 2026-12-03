# do_split_packages gives each library its own package (libxkbcommon-x11,
# libxkbcommon-registry) without declaring them, so nothing could RDEPEND on
# libxkbcommon-x11 by name (ossia-score-bin does: Qt's xcb plugin needs it).
PACKAGES_DYNAMIC += "^libxkbcommon-.*"
