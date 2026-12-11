#!/bin/sh
# The sources that touch a device must have no way to write to one.
#
# The tool: no PCIOCWRITE, no PCIOCBARIO (it can write), no write flag on a BAR
# mapping, no PROT_WRITE; except barwrite.c, the one file that stores into a
# window, which only barbench.c calls, only for a BAR that --allow-write named
# (the call stands right under write_target_allowed).
# The kernel module: no write of configuration space, no change of the power
# state or of decoding, no memset, bzero or bcopy, no atomic that stores; every
# volatile pointer is "const volatile" (a store through it does not compile);
# and __DEVOLATILE, which takes the const away, is not used at all (the mapping
# is a void pointer that only the unmap and the source of a copy see).
#
# The kernel module likewise has one file that stores into a window,
# kmod/pciebench_write.c, called once, by the probe, and it returns at once
# unless debug.pciebench.allow_write is on.
#
# The check is run against copies of the module with a store put in, and must
# refuse each.  usage: no_write_test.sh SRCDIR
src=${1:?usage: no_write_test.sh SRCDIR}

tool_check() {
	grep -n -E 'PCIOCWRITE|PCIOCBARIO|PCIIO_BAR_MMAP_RW|PROT_WRITE|PCIOCATTACHED' \
	    "$1/cfgbench.c" "$1/barbench.c" "$1/devlist.c" "$1/pcicfg.c" \
	    "$1/pciebench.c"
	# The file that names the flag of a mapping that can write holds no store.
	# It has no assignment at all (only comparisons), no volatile and no call
	# that moves bytes: a store of any spelling needs one of them.
	grep -n -E '[^=!<>]=[^=]|volatile|mem(cpy|set|move)\(|atomic|write_|bar_write_run\(' \
	    "$1/baraccess.c"
	# The alias check maps the window read-only and holds no store.
	grep -n -E 'write_stores_[0-9]+\(|memcpy\(|memset\(|MAP_ACCESS_READ_WRITE|PROT_WRITE' \
	    "$1/baralias.c"
	grep -n 'volatile' "$1/baralias.c" | grep -v 'const volatile' | \
	    grep -v -E ':[0-9]+:[[:space:]]*(/\*|\*)'
	# The copies of the C library are made from one place, behind the gate of
	# the write test and a check that the mapping has a Device attribute.
	if [ "$(grep -c 'bar_copy_run(' "$1/barwrite.c")" != 1 ] ||
	    [ -n "$(grep -l 'bar_copy_run(' "$1"/*.c | grep -v -E '/(barwrite|barcopy)\.c$')" ]; then
		echo "bar_copy_run is not called once, from barwrite.c"
	fi
	awk '/^[a-z_0-9]+\(/ { fn = $0; sub(/\(.*/, "", fn) }
	    /^}/ { fn = "" }
	    fn == "copy_refusal" && /if \(!bar_attr_is_device\(/ { armed = 1 }
	    fn == "copy_refusal" && armed && /return \(UNAVAILABLE_NOT_WRITABLE\)/ {
		guard = 1 }
	    fn == "bar_copy_run" && /copy_refusal\(/ { refused = 1 }
	    fn == "bar_copy_run" && /^\telse$/ { elsed = NR }
	    fn == "bar_copy_run" && /copy_shapes\(/ {
		calls++
		if (!refused || NR - elsed != 1) bad = 1
	    }
	    END { exit (!guard || bad || calls != 1) }' "$1/barcopy.c" || \
	    echo "barcopy.c: the copies are not behind a check for a Device attribute"
	# The stores of the write test are called from one place, under the gate.
	grep -n -E 'write_stores_[0-9]+\(|bar_write_run\(' \
	    "$1/cfgbench.c" "$1/devlist.c" "$1/pcicfg.c" "$1/pciebench.c" \
	    "$1/ctlbench.c" "$1/sysobs.c" "$1/hostinfo.c"
	grep -n -E 'write_stores_[0-9]+\(' "$1/barbench.c"
	# A store goes through a Device mapping only: the files that store name no
	# Normal attribute (the erratum case) and ask for the Device one.
	grep -n -E 'VM_MEMATTR_(WRITE_COMBINING|WRITE_THROUGH|WRITE_BACK|UNCACHEABLE|DEFAULT)' \
	    "$1/barwrite.c" "$1/kmod/pciebench_write.c"
	if [ "$(grep -c 'bar_write_run(' "$1/barbench.c")" != 1 ] ||
	    ! grep -B3 'bar_write_run(' "$1/barbench.c" | \
	    grep -q 'write_target_allowed('; then
		echo "barbench.c: bar_write_run is not called once, under write_target_allowed"
	fi
}

# The compatibility suite: compat_access.c is its one file that stores, and its
# stores are made by compat_do() for the store kinds, which a row calls only
# after compat_may_store() or compat_may_probe_store() said yes.  No other file of
# the suite holds a pointer that can store or moves bytes.
compat_check() {
	grep -n 'volatile' "$1"/compat_rows_*.c "$1"/compat_run.c \
	    "$1"/compat_report.c "$1"/compat_words.c "$1"/barcompat.c | \
	    grep -v 'const volatile' | grep -v -E ':[0-9]+:[[:space:]]*(/\*|\*)'
	grep -n -E 'memcpy\(|memset\(|memmove\(|write_stores_[0-9]+\(' \
	    "$1"/compat_rows_*.c "$1"/compat_run.c "$1"/compat_report.c \
	    "$1"/compat_words.c "$1"/barcompat.c
	grep -n -E 'PCIIO_BAR_MMAP_RW|PROT_WRITE' "$1"/compat_rows_*.c \
	    "$1"/compat_run.c "$1"/compat_report.c "$1"/compat_words.c \
	    "$1"/barcompat.c | grep -v -E 'mprotect\(' | \
	    grep -v -E ':[0-9]+:[[:space:]]*(/\*|\*)'
	for f in "$1"/compat_rows_*.c; do
		awk -v f="$f" '
		    /compat_may_(probe_)?store\(/ { last = NR }
		    /compat_do\(.*ACCESS_(STORE|LIBC)_/ && !/libc_row\(/ {
			if (NR - last > 8)
				print f ":" NR ": a store with no check before it"
		    }
		    /ACCESS_(STORE|LIBC)_/ && !/compat_do\(/ && !/libc_row\(/ && !/^[[:space:]]*(\/\*|\*)/ {
			if (NR - last > 8)
				print f ":" NR ": a store kind with no check before it"
		    }' "$f"
	done
	# libc_row() holds the check for the three copies that it is called for.
	grep -A6 '^libc_row(' "$1/compat_rows_access.c" | \
	    grep -q 'compat_may_store(' || \
	    echo "compat_rows_access.c: libc_row() makes a copy with no check"
}

kmod_check() {
	# The files that read.  pciebench_copyw.c is the second file that stores
	# into a window, and the only other one that may call memcpy or memset.
	reading=$(ls "$1"/kmod/*.c | grep -v 'pciebench_copyw\.c')
	grep -n -E 'pci_write_config|bus_write_|bus_space_write|pci_set_powerstate|pci_enable_|pci_disable_|pci_release_|memset\(|bzero\(|bcopy\(|memmove\(|atomic_(store|set|clear|add|subtract|swap|cmpset|fcmpset)' \
	    $reading "$1"/shared/*.h
	grep -n -E 'pci_write_config|bus_write_|bus_space_write|pci_set_powerstate|pci_enable_|pci_disable_|pci_release_|bzero\(|bcopy\(|memmove\(|atomic_(store|set|clear|add|subtract|swap|cmpset|fcmpset)' \
	    "$1"/kmod/pciebench_copyw.c
	# Only the write file stores into a window: the volatile pointers and the
	# stores of the pattern.  An instruction written by hand is a load pair.
	grep -n 'volatile' "$1"/kmod/*.c "$1"/kmod/*.h "$1"/shared/stream.h | \
	    grep -v 'const volatile' | grep -v 'pciebench_write\.c' | \
	    grep -v '__volatile__' | grep -v '^[^:]*:[0-9]*: *\(/\*\|\*\)'
	grep -n -E '__asm__|asm volatile|asm \(' "$1"/kmod/*.c | \
	    grep -v -E '__asm__ __volatile__\("ldp '
	grep -n -E 'write_stores_[0-9]+\(|__uint128_t' "$1"/kmod/*.c | \
	    grep -v 'pciebench_write\.c'
	if [ "$(grep -c 'pb_write_run(' "$1/kmod/pciebench_probe.c")" != 1 ] ||
	    ! grep -A25 '^pb_write_run' "$1/kmod/pciebench_write.c" | \
	    grep -A2 'allow_write != PB_WRITE_ON' | grep -q 'return'; then
		echo "kmod: pb_write_run is not called once, or does not return unless allowed"
	fi
	# The copies into a window are made from one place: after the gate of the
	# write test, in pb_write_run, through the Device mapping it made.
	grep -n 'pb_copyw_run(' "$1"/kmod/*.c | grep -v 'pciebench_copyw\.c' | \
	    awk -F: '{ n++ } END { if (n + 0 != 1) print "kmod: pb_copyw_run is called from " n + 0 " places, not one" }'
	awk '/^pb_write_run\(/ { fn = 1 }
	    /^}/ { fn = 0 }
	    fn && /allow_write != PB_WRITE_ON/ { gate = NR }
	    fn && /pb_copyw_run\(/ { if (!gate) bad = 1; calls++ }
	    END { exit (bad || calls != 1) }' "$1/kmod/pciebench_write.c" || \
	    echo "kmod: pb_copyw_run is not called once, after the gate of the write test"
	grep -n '__DEVOLATILE' "$1"/kmod/*.c
	# Every memcpy, and every use of the mapping, is one that is known to read:
	# a copy whose source is the mapping, a cast to a const volatile pointer,
	# the unmap, and the map itself.
	grep -n -E 'memcpy\(' $reading | \
	    grep -v -E 'memcpy\(ram, m->base|memcpy\(ram2, ram|memcpy\(&v(8|32), &raw|memcpy\(ram, window, n\)' | \
	    grep -v -E ':[0-9]+:[[:space:]]*(/\*|\*)'
	grep -n -E '(\.|->)base' "$1"/kmod/*.c | \
	    grep -v -E 'pmap_mapdev_attr|[ (!]=[=]? NULL|pmap_unmapdev\([a-z]+\.base|(wc|uc|ldp)\.base != NULL|memcpy\(ram, m->base|pb_granted\((wc|uc)\.base, pb\.(wc|uc)_granted|\(const volatile uint64_t \*\)|\(uintptr_t\)m->base|void[ \t]+\*base;|(pb_view_set|pb_pass_ldp16|pb_copy_from_window|pb_unaligned)\([a-z]+(\.|->)base,' | \
	    grep -v -E ':[0-9]+:[[:space:]]*(/\*|\*)'
}

fail=0
found=$(tool_check "$src"; compat_check "$src"; kmod_check "$src")
if [ -n "$found" ]; then
	echo "no_write: a way to write to a device is in the source:"
	echo "$found"
	fail=1
fi

# The check must refuse each of these.
tmp=${TMPDIR:-/tmp}/no_write.$$
mkdir -p "$tmp"
try() {
	rm -rf "$tmp/c"
	mkdir -p "$tmp/c"
	cp -R "$src/kmod" "$src/shared" "$tmp/c/"
	cp "$src"/*.c "$tmp/c/"
	printf '%s\n' "$2" >> "$tmp/c/$1"
	if [ -z "$(tool_check "$tmp/c"; compat_check "$tmp/c"; kmod_check "$tmp/c")" ]; then
		echo "no_write: the check accepts: $2"
		fail=1
	fi
}
try cfgbench.c 'int w = PCIOCWRITE;'
try pciebench.c 'int w = PCIIO_BAR_MMAP_RW;'
try barbench.c 'void f(struct bench *b, int fd, struct options *o, struct devinfo *d, struct bar *r) { bar_write_run(b, fd, o, d, r, NULL); }'
try barbench.c 'void f(volatile uint64_t *p) { write_stores_8(p, 8, 1); }'
try cfgbench.c 'void f(volatile uint64_t *p) { write_stores_16((volatile __uint128_t *)p, 8, 1); }'
try barbench.c 'int w = PCIIO_BAR_MMAP_RW;'
try baralias.c 'void f(volatile uint64_t *p) { write_stores_8(p, 8, 1); }'
try baralias.c 'int f(void) { return (MAP_ACCESS_READ_WRITE); }'
try baralias.c 'void f(volatile uint64_t *p) { *p = 0; }'
try barbench.c 'void f(struct bench *b, int fd, const struct devinfo *d, const struct bar *r) { bar_copy_run(b, fd, d, r, 8, "x"); }'
try cfgbench.c 'void f(struct bench *b, int fd, const struct devinfo *d, const struct bar *r) { bar_copy_run(b, fd, d, r, 8, "x"); }'
try baraccess.c 'void f(volatile uint64_t *p) { write_stores_8(p, 8, 1); }'
try baraccess.c 'void f(void *p, const void *s) { memcpy(p, s, 8); }'
try baraccess.c 'void f(void *p) { *(volatile uint64_t *)p = 0; }'
try baraccess.c 'void f(void *p) { *(uint64_t *)p = 0; }'
try baraccess.c 'void f(void *p, void *s) { memmove(p, s, 8); }'
try kmod/pciebench_probe.c 'void f(void *va) { memset(__DEVOLATILE(void *, va), 0, 8); }'
try kmod/pciebench_probe.c 'void f(volatile uint64_t *va) { *va = 0; }'
try kmod/pciebench_probe.c 'void f(volatile uint64_t *va) { write_stores_8(va, 8, 1); }'
try kmod/pciebench_probe.c 'void f(void *va) { pb_write_run(NULL, 0, 0, 0); }'
try kmod/pciebench_write.c 'int f(void) { return (VM_MEMATTR_WRITE_COMBINING); }'
try kmod/pciebench_write.c 'int f(void) { return (VM_MEMATTR_UNCACHEABLE); }'
try barwrite.c 'int f(void) { return (VM_MEMATTR_WRITE_BACK); }'
try kmod/pciebench_probe.c 'void f(__uint128_t *va) { *va = 0; }'
try kmod/pciebench_probe.c 'void f(void *va) { bcopy(va, va, 8); }'
try kmod/pciebench_probe.c 'void f(void *d, void *s) { memcpy(__DEVOLATILE(void *, d), s, 8); }'
try kmod/pciebench_probe.c 'void f(device_t d) { pci_write_config(d, 4, 0, 2); }'
try kmod/pciebench_probe.c 'void f(struct pb_map *m, void *r) { memcpy(m->base, r, 8); }'
try kmod/pciebench_probe.c 'void f(struct pb_map *m) { *(uint64_t *)m->base = 0; }'
try kmod/pciebench_probe.c 'void f(struct pb_map wc) { *(char *)wc.base = 0; }'
try compat_rows_access.c '






















void f(struct compat_ctx *c, struct compat_view *v) { compat_do(c, v, ACCESS_STORE_ONE); }'
try compat_rows_map.c 'void f(volatile int *p) { *p = 0; }'
try compat_rows_protect.c 'void f(void *a, void *b) { memcpy(a, b, 8); }'
try compat_report.c 'int w = PCIIO_BAR_MMAP_RW;'
try barcompat.c 'void f(volatile uint64_t *p) { write_stores_8(p, 8, 1); }'
# Copies that are not behind the check of the attribute must be refused too.
rm -rf "$tmp/c"
mkdir -p "$tmp/c"
cp -R "$src/kmod" "$src/shared" "$tmp/c/"
cp "$src"/*.c "$tmp/c/"
sed 's/bar_attr_is_device(/bar_attr_is_other(/' "$src/barcopy.c" > "$tmp/c/barcopy.c"
if [ -z "$(tool_check "$tmp/c"; compat_check "$tmp/c"; kmod_check "$tmp/c")" ]; then
	echo "no_write: the check accepts copies with no check of the attribute"
	fail=1
fi
# The same with the check there and its refusal taken out.
sed 's/return (UNAVAILABLE_NOT_WRITABLE);/return (UNAVAILABLE_NONE);/' \
    "$src/barcopy.c" > "$tmp/c/barcopy.c"
if [ -z "$(tool_check "$tmp/c"; compat_check "$tmp/c"; kmod_check "$tmp/c")" ]; then
	echo "no_write: the check accepts a check of the attribute that refuses nothing"
	fail=1
fi
# The copies after a refusal that is not taken, with no else, are no copies behind it.
sed '/^\telse$/d' "$src/barcopy.c" > "$tmp/c/barcopy.c"
if [ -z "$(tool_check "$tmp/c"; compat_check "$tmp/c"; kmod_check "$tmp/c")" ]; then
	echo "no_write: the check accepts copies that follow the refusal unconditionally"
	fail=1
fi
# And a mention of the check in a comment, with the check gone, is no check.
{ echo '/* bar_attr_is_device(x) is the check that matters */'
    sed 's/if (!bar_attr_is_device(/if (!unrelated(/' "$src/barcopy.c"; } \
    > "$tmp/c/barcopy.c"
if [ -z "$(tool_check "$tmp/c"; compat_check "$tmp/c"; kmod_check "$tmp/c")" ]; then
	echo "no_write: the check accepts a mention of the check in a comment"
	fail=1
fi
# A gate whose return is taken out must be refused too.
rm -rf "$tmp/c"
mkdir -p "$tmp/c"
cp -R "$src/kmod" "$src/shared" "$tmp/c/"
cp "$src"/*.c "$tmp/c/"
sed 's/^\(.*allow_write != PB_WRITE_ON.*\)$/\1 {}/; /^\t\treturn;$/d' \
    "$src/kmod/pciebench_write.c" > "$tmp/c/kmod/pciebench_write.c"
if [ -z "$(tool_check "$tmp/c"; compat_check "$tmp/c"; kmod_check "$tmp/c")" ]; then
	echo "no_write: the check accepts a gate with no return"
	fail=1
fi
rm -rf "$tmp"
[ $fail -eq 0 ] && echo "no_write: ok"
exit $fail
