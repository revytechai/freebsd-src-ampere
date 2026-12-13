#!/bin/sh
# Every access of the module that may be misaligned asks the policy of
# shared/alignpolicy.h first, in the function that makes it: the copies out of
# a window (pb_copy_from_window), the copies into a window (pb_copyw_to), the
# fills (pb_copyw_set) and the loop of unaligned loads (pb_loads's call of
# pb_unaligned).  A function body is checked on its own, comments stripped,
# and the question must stand before the access.  The check is run on copies of
# the module with the question removed or put after the access, and must refuse
# each.  usage: align_use_test.sh SRCDIR
src=${1:?usage: align_use_test.sh SRCDIR}
work=${TMPDIR:-.}/align_use.$$
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT

# body FILE FUNCTION: the code of the function, comments stripped.
body() {
	awk -v f="$2" '
	    /^\/\*/ { c = 1 }
	    c { if ($0 ~ /\*\//) c = 0; next }
	    $0 ~ "^" f "\\(" { on = 1 }
	    on { sub(/\/\*.*\*\//, ""); print }
	    on && /^}/ { exit }' "$1"
}
# line_of BODY WORD: the first line of BODY holding WORD, or 0.
line_of() {
	printf '%s\n' "$1" | awk -v w="$2" 'index($0, w) { print NR; found = 1; exit } END { if (!found) print 0 }'
}
# check FILE FUNCTION QUESTION ACCESS...: the question stands, before every access.
check() {
	file=$1 fn=$2 ask=$3
	shift 3
	text=$(body "$file" "$fn")
	[ -n "$text" ] || { echo "align_use: no $fn in $file"; return 1; }
	q=$(line_of "$text" "$ask")
	[ "$q" != 0 ] || { echo "align_use: $fn does not ask $ask"; return 1; }
	for access in "$@"; do
		a=$(line_of "$text" "$access")
		if [ "$a" != 0 ] && [ "$a" -lt "$q" ]; then
			echo "align_use: $fn makes $access before it asks $ask"
			return 1
		fi
	done
	return 0
}
check_all() {	# SRCDIR
	k=$1/kmod
	check $k/pciebench_view.c pb_copy_from_window align_copy_allowed pb_copy_out || return 1
	check $k/pciebench_copyw.c pb_copyw_to align_copy_allowed pcie_window_copy_to memcpy || return 1
	check $k/pciebench_copyw.c pb_copyw_set align_copy_allowed pcie_window_set memset || return 1
	check $k/pciebench_probe.c pb_loads align_unaligned_loop_allowed pb_unaligned || return 1
}

check_all "$src" || exit 1

# The check must refuse a copy of the module that lost the question, or asks it
# only after the access.
mutant() {	# file, sed script
	rm -rf "$work/m"
	mkdir -p "$work/m"
	cp -R "$src/kmod" "$work/m/kmod"
	sed -i.bak "$2" "$work/m/kmod/$1"
	if check_all "$work/m" > /dev/null; then
		echo "align_use: a module with the change [$2] in $1 is not refused"
		return 1
	fi
}
bad=0
mutant pciebench_copyw.c '/^pb_copyw_set/,/^}/s/align_copy_allowed/align_copy_removed/' || bad=1
mutant pciebench_copyw.c '/^pb_copyw_to/,/^}/s/align_copy_allowed/align_copy_removed/' || bad=1
mutant pciebench_view.c 's/align_copy_allowed/align_copy_removed/' || bad=1
mutant pciebench_probe.c 's/align_unaligned_loop_allowed/align_unaligned_loop_removed/' || bad=1
# The question moved after the access.
mutant pciebench_probe.c '/^pb_loads/,/^}/s/(void)pb_unaligned(/(void)pb_unaligned(\
align_unaligned_loop_allowed(/;/^pb_loads/,/^}/s/align_unaligned_loop_allowed(pb_fixup_state())/1/' || bad=1
[ $bad = 0 ] && echo "align_use: ok"
exit $bad
