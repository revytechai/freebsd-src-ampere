#!/bin/sh
# What a self-recording test boot calls (#2624): one performance run of the
# kernel that is running, its results in results/<label>.
#
#   perf-run.sh LABEL TAG
#
# LABEL names the run (for example A-1, B-1, C-1).  TAG says which kernel is
# running, so that the kernel probe of the same kernel is loaded: A, B,
# A-nodebug or B-nodebug.  Both are one word of letters, digits, dot, dash and
# underscore.  Run as root.  The directory PERF_HOME (default: where this file
# is) holds bin/pciebench, kmods/<TAG>/pciebench_kmod.ko and results/.  Apart
# from the write tests below it only reads devices, and it writes files under
# results/.  Nothing is waited for: the
# load and the uptime are recorded in meta.json, and the run goes on.  The
# number of runs is the default of run_perf.py.  The run passes --writes, so the
# write tests run: a pattern is written into the last window of every display BAR
# that is probed and read back, through a Device mapping only, and never with the
# range kept (pciebench(8), WRITES); drop it to run without.
set -u
label=${1:?usage: perf-run.sh LABEL TAG}
tag=${2:?usage: perf-run.sh LABEL TAG}
here=$(cd "$(dirname "$0")" && pwd)
home=${PERF_HOME:-$here}
# The host files of the network inventory, for the peers of a link.
inventory=${PERF_INVENTORY:-$HOME/git/network-inventory/hosts}
word_ok() {
	case "$1" in
	*[!A-Za-z0-9._-]*|.|..|*..*|'') return 1 ;;
	esac
	return 0
}
word_ok "$label" || { echo "perf-run.sh: LABEL \"$label\" is not one plain word" >&2; exit 2; }
word_ok "$tag" || { echo "perf-run.sh: TAG \"$tag\" is not one plain word" >&2; exit 2; }
kmod=$home/kmods/$tag/pciebench_kmod.ko
[ -f "$kmod" ] || { echo "perf-run.sh: no module for $tag at $kmod" >&2; exit 2; }
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
exec python3 "$here/run_perf.py" "$home/results/$label" \
    --label "$label" --pciebench "$home/bin/pciebench" \
    --barcompat "$home/bin/barcompat" --kmod "$kmod" \
    --devperf "$here/devperf.py" --inventory "$inventory" --writes
