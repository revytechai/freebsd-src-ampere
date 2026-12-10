#!/bin/sh
# Build the kernel probe for one kernel (#2624), into PERF_HOME/kmods/TAG.
#
#   build-kmod.sh TAG SYSDIR KERNBUILDDIR [ARCH]
#
# TAG names the kernel (one word of letters, digits, dot, dash and underscore:
# A, B, MI, MI-nodebug, stock, series, forced ...).  SYSDIR is the sys/ of the
# source the kernel was built from, KERNBUILDDIR the directory of its objects
# (<objdir>/<arch>.<machine_arch>/sys/<CONF>): the module must be built against
# the objects of the kernel it is loaded into.  ARCH is arm64 (the default) or
# amd64.  The module reads the sysctls of the Device mappings under either node
# name, and uses pcie_keep_range() or arm64_pcie_keep_range() or none, by what
# the headers of SYSDIR declare, so the same sources build for a base kernel, the
# older arm64 series and the platform-independent one.  Nothing is loaded.
# Exit 0; 1 when the build fails or leaves no module; 2 for a wrong argument.
set -u
usage=2 # literal: the exit status for a wrong argument
tag=${1:-}
sysdir=${2:-}
objdir=${3:-}
arch=${4:-arm64}
here=$(cd "$(dirname "$0")" && pwd)
home=${PERF_HOME:-$here}
word_ok() {
	case "$1" in
	*[!A-Za-z0-9._-]*|.|..|*..*|'') return 1 ;;
	esac
	return 0
}
word_ok "$tag" || { echo "build-kmod.sh: TAG \"$tag\" is not one plain word" > /dev/stderr; exit $usage; }
case $arch in
arm64) set -- TARGET=arm64 TARGET_ARCH=aarch64 MACHINE=arm64 MACHINE_ARCH=aarch64 ;;
amd64) set -- TARGET=amd64 TARGET_ARCH=amd64 MACHINE=amd64 MACHINE_ARCH=amd64 \
    "CC=cc --target=x86_64-unknown-freebsd16.0" ;;
*) echo "build-kmod.sh: architecture \"$arch\" is not arm64 or amd64" > /dev/stderr; exit 2 ;;
esac
[ -d "$sysdir" ] || { echo "build-kmod.sh: SYSDIR \"$sysdir\" is not a directory" > /dev/stderr; exit $usage; }
[ -d "$objdir" ] || { echo "build-kmod.sh: KERNBUILDDIR \"$objdir\" is not a directory" > /dev/stderr; exit $usage; }
work=$(mktemp -d "${TMPDIR:-/var/tmp}/kmod-build.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
mkdir -p "$home/kmods/$tag" || exit 1
(cd "$here/../kmod" 2>/dev/null || cd "$here/kmod" || exit 1
PATH=/usr/bin:/bin:/usr/sbin:/sbin MAKEOBJDIRPREFIX=$work ${MAKE:-make} "$@" \
    SYSDIR="$sysdir" KERNBUILDDIR="$objdir" LD=/usr/bin/ld \
    OBJCOPY=/usr/bin/objcopy) || exit 1
ko=$(find "$work" -name pciebench_kmod.ko | head -1)
[ -n "$ko" ] || { echo "build-kmod.sh: the build left no module" > /dev/stderr; exit 1; }
cp "$ko" "$home/kmods/$tag/" || exit 1
echo "built $home/kmods/$tag/pciebench_kmod.ko"
