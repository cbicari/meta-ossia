# libnvjpeg.so exports the libjpeg API with no symbol version, so it interposes
# over libjpeg.so.N for every N as soon as Argus is loaded -- libnvargus.so and
# libnvargus_socketclient.so both list it as NEEDED. Its jpeg_decompress_struct
# is Tegra-extended to 776 bytes against the stock 656, and jpeg_CreateDecompress
# refuses that mismatch, which reads as an intermittent camera crash.
#
# Preloading the stock library places it ahead of every NEEDED entry, so Qt,
# GStreamer and gdk-pixbuf bind to the implementation they were compiled
# against. Argus keeps its own encode path: a preload only wins for names both
# libraries define, and the NVIDIA-only
# jpeg_set_hardware_acceleration_parameters_enc still resolves from libnvjpeg,
# which stays loaded.
LD_PRELOAD="${LD_PRELOAD:+$LD_PRELOAD:}@LIBDIR@/libjpeg.so.8"
export LD_PRELOAD
