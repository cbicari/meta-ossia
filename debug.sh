#!/bin/bash -e
# Cross-debug the score running on a target board, with the symbols kept here.
#
#   ./debug.sh fetch <build-dir>          # or user@host:/path/to/build-dir
#   ./debug.sh fetch <build-dir> --sysroot-from root@10.0.0.2
#   ./debug.sh attach root@10.0.0.2       # attach to the running score
#   ./debug.sh start  root@10.0.0.2       # stop the service, then `run` in gdb
#
#   OSSIA_DEBUG_DIR=/path   where symbols live (default: ./.debug)
#   OSSIA_DEBUG_PORT=2345   gdbserver port
#   OSSIA_GDB=gdb-multiarch cross-capable gdb on this host
#
# Why not just install the -dbg package on the board: score is built with every
# plug-in linked in, so its split DWARF is well over a gigabyte -- more than the
# free space on a typical appliance rootfs. `fetch` copies it here instead, and
# gdb serves it to a gdbserver on the target.
#
# This only works because ossia-score.inc carries
#   RM_WORK_EXCLUDE += "ossia-score"
# so the unstripped binary and the debug sources survive do_rm_work. Without
# that, rebuild with it set before running `fetch`.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEBUG_DIR="${OSSIA_DEBUG_DIR:-$SCRIPT_DIR/.debug}"
PORT="${OSSIA_DEBUG_PORT:-2345}"
GDB="${OSSIA_GDB:-gdb-multiarch}"

die() { echo "$*" >&2; exit 1; }
usage() { sed -n '2,25p' "${BASH_SOURCE[0]}" | sed 's/^# \?//' >&2; exit 2; }

buildid() {
  # The whole scheme rests on this matching between the board binary and the
  # debug file; gdb finds the latter by build-id and silently gives you nothing
  # useful if they differ.
  readelf -n "$1" 2>/dev/null | awk '/Build ID:/{print $NF}' | head -1
}

cmd_fetch() {
  local src="$1"; shift || true
  [[ -n "$src" ]] || usage
  local sysroot_from=""
  while [[ $# -gt 0 ]]; do
    case "$1" in
      --sysroot-from) sysroot_from="$2"; shift 2 ;;
      *) die "unknown option: $1" ;;
    esac
  done

  # One rsync source prefix whether the build dir is local or on another host.
  local rs="$src"
  [[ "$src" == *:* ]] || rs="$(cd "$src" && pwd)"

  echo "== locating the ossia-score work directory =="
  local wd
  if [[ "$src" == *:* ]]; then
    local host="${src%%:*}" path="${src#*:}"
    wd=$(ssh "$host" "ls -d $path/tmp/work/*/ossia-score/*/package 2>/dev/null | head -1") \
      || die "cannot reach $host"
    [[ -n "$wd" ]] || die "no ossia-score package dir under $path/tmp/work (rm_work removed it?)"
    rs="$host:$wd"
  else
    wd=$(ls -d "$src"/tmp/work/*/ossia-score/*/package 2>/dev/null | head -1)
    [[ -n "$wd" ]] || die "no ossia-score package dir under $src/tmp/work (rm_work removed it?)"
    rs="$wd"
  fi
  echo "   $wd"

  mkdir -p "$DEBUG_DIR"
  echo "== copying stripped binary, debug info and sources (this is large) =="
  rsync -a --info=progress2 "$rs/usr/bin/ossia-score"        "$DEBUG_DIR/ossia-score"
  rsync -a --info=progress2 "$rs/usr/bin/.debug/ossia-score" "$DEBUG_DIR/ossia-score.debug"
  rsync -a "$rs/usr/src/debug/" "$DEBUG_DIR/src/"

  local id
  id=$(buildid "$DEBUG_DIR/ossia-score.debug")
  [[ -n "$id" ]] || die "no build ID in the debug file"
  [[ "$id" == "$(buildid "$DEBUG_DIR/ossia-score")" ]] \
    || die "build ID mismatch between the stripped binary and the debug file"

  # gdb looks debug info up as <debug-file-directory>/.build-id/xx/rest.debug
  mkdir -p "$DEBUG_DIR/.build-id/${id:0:2}"
  ln -sf ../../ossia-score.debug "$DEBUG_DIR/.build-id/${id:0:2}/${id:2}.debug"
  echo "$id" > "$DEBUG_DIR/build-id"
  echo "   build ID $id"

  if [[ -n "$sysroot_from" ]]; then
    # Without a local sysroot gdb pulls every shared library off the target
    # through the gdbserver connection, which is slow enough to be painful.
    echo "== copying the target's /usr/lib as a sysroot =="
    mkdir -p "$DEBUG_DIR/sysroot/usr"
    rsync -a "$sysroot_from:/usr/lib/" "$DEBUG_DIR/sysroot/usr/lib/"
  else
    echo "   (no --sysroot-from: gdb will fetch libraries from the target)"
  fi
  echo "== ready: $DEBUG_DIR =="
}

cmd_debug() {
  local mode="$1" target="$2"
  [[ -n "$target" ]] || usage
  [[ -f "$DEBUG_DIR/ossia-score" ]] || die "no symbols in $DEBUG_DIR -- run '$0 fetch' first"
  command -v "$GDB" >/dev/null || die "$GDB not found (set OSSIA_GDB)"

  local want got
  want=$(cat "$DEBUG_DIR/build-id" 2>/dev/null || true)
  got=$(ssh -o ConnectTimeout=8 "$target" \
          'readelf -n "$(command -v ossia-score)" 2>/dev/null' \
        | awk '/Build ID:/{print $NF}' | head -1) || die "cannot reach $target"
  # Refuse rather than hand over a plausible-looking backtrace built from the
  # wrong symbols: that is worse than no backtrace at all.
  [[ -n "$got" ]] || die "no build ID on the target binary"
  [[ "$want" == "$got" ]] || die "build ID mismatch: local $want, target $got -- re-run 'fetch'"

  local ssh_t=(ssh -o ConnectTimeout=8 "$target")
  cleanup() { "${ssh_t[@]}" 'pkill -x gdbserver' >/dev/null 2>&1 || true; }
  trap cleanup EXIT
  "${ssh_t[@]}" 'pkill -x gdbserver; sleep 1' >/dev/null 2>&1 || true

  local extra=()
  if [[ "$mode" == start ]]; then
    echo "== stopping ossia-score.service; type 'run' once gdb is up =="
    "${ssh_t[@]}" 'systemctl stop ossia-score' >/dev/null 2>&1 || true
    extra+=(-ex "set remote exec-file /usr/bin/ossia-score")
    # gdbserver inherits the ssh environment, not the unit's, so a process
    # started this way needs the unit's variables restated to behave the same.
    while read -r kv; do
      [[ -n "$kv" ]] && extra+=(-ex "set environment $kv")
    done < <("${ssh_t[@]}" 'systemctl show -p Environment --value ossia-score' 2>/dev/null | tr ' ' '\n')
  else
    local pid
    pid=$("${ssh_t[@]}" 'pidof ossia-score' 2>/dev/null | awk '{print $1}')
    [[ -n "$pid" ]] || die "score is not running on $target (use '$0 start')"
    echo "== attaching to pid $pid =="
    extra+=(-ex "attach $pid")
  fi

  # --multi + extended-remote, so `run`, `kill` and re-`run` all work. Plain
  # `target remote` answers `run` with
  #   The "remote" target does not support "run"
  "${ssh_t[@]}" "nohup gdbserver --multi :$PORT >/tmp/gdbserver.log 2>&1 &" >/dev/null 2>&1 &
  sleep 3

  local sysroot=(-ex "set sysroot target:")
  [[ -d "$DEBUG_DIR/sysroot" ]] && sysroot=(-ex "set sysroot $DEBUG_DIR/sysroot")

  exec "$GDB" -q \
    -ex "set auto-load safe-path /" \
    -ex "set debug-file-directory $DEBUG_DIR" \
    "${sysroot[@]}" \
    -ex "set substitute-path /usr/src/debug $DEBUG_DIR/src" \
    -ex "set pagination off" \
    -ex "set print pretty on" \
    -ex "file $DEBUG_DIR/ossia-score" \
    -ex "target extended-remote ${target#*@}:$PORT" \
    "${extra[@]}"
}

case "${1:-}" in
  fetch)  shift; cmd_fetch "$@" ;;
  attach) shift; cmd_debug attach "$1" ;;
  start)  shift; cmd_debug start  "$1" ;;
  *)      usage ;;
esac
