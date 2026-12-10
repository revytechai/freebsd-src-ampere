#!/bin/sh
# The sixteen-byte stores of the write test must be sixteen-byte stores: the
# loop of probe_stores_16 holds stp (a store of two 64-bit registers) and no
# store of another kind, and the loop of probe_stores_8 holds str of one 64-bit
# register and no stp.  The check is run on the built code, because a compiler
# is free to split a 128-bit volatile store into two, and then the test would
# measure the wrong thing; a probe that is split on purpose must be refused.
# Only on aarch64; elsewhere it says so and passes.
# usage: write_asm_test.sh SRCDIR OBJDIR
src=${1:?usage: write_asm_test.sh SRCDIR OBJDIR}
obj=${2:?usage: write_asm_test.sh SRCDIR OBJDIR}
t=$obj/tests
mkdir -p "$t"
case $(uname -p) in
aarch64) ;;
*) echo "write_asm: skipped, the stores are checked on aarch64 only"; exit 0 ;;
esac
dump=${OBJDUMP:-llvm-objdump}
command -v "$dump" > /dev/null || { echo "write_asm: no $dump to read the code with"; exit 1; }

# The stores of the data, not the spills of registers on the stack: every
# store instruction whose address is not the stack pointer; one of the right
# width has 64-bit (x) registers.
stores() {
	grep -E '[[:space:]](str|strb|strh|stur|sturb|sturh|stp|stnp)[[:space:]]' "$1" | \
	    grep -v -E '\[sp[],]'
}
only() {		# the stores of file $1 that are not one of the mnemonics $2
	stores "$1" | grep -v -E "[[:space:]]($2)[[:space:]]+x[0-9]+,"
}
has() {
	stores "$1" | grep -q -E "[[:space:]]($2)[[:space:]]+x[0-9]+,"
}

# Compile $1 and report, one line each, what is wrong with the two loops.
analyse() {
	${CC:-cc} -O2 -std=gnu17 -c -o "$t/probe.o" "$1" || { echo "no build"; return; }
	for f in probe_stores_16 probe_stores_8; do
		"$dump" -d --no-show-raw-insn "$t/probe.o" | \
		    awk -v f="$f" '$0 ~ "<" f ">:" { on = 1; next } /^$/ { on = 0 } on' \
		    > "$t/$f.txt"
		[ -s "$t/$f.txt" ] || echo "$f is not in the object"
	done
	has "$t/probe_stores_16.txt" 'stp' || echo "probe_stores_16 has no stp"
	only "$t/probe_stores_16.txt" 'stp' | grep -q . && \
	    echo "probe_stores_16 has a store that is not a stp"
	has "$t/probe_stores_8.txt" 'str|stur' || echo "probe_stores_8 has no str"
	only "$t/probe_stores_8.txt" 'str|stur' | grep -q . && \
	    echo "probe_stores_8 has a store that is not an eight-byte str"
}

fail=0
found=$(analyse "$src/tests/write_asm_probe.c")
if [ -n "$found" ]; then
	echo "write_asm: $found"
	fail=1
fi
# A sixteen-byte store written as two eight-byte stores must be refused.
cat > "$t/split.c" <<EOS
#include "$src/shared/writepat.h"
void probe_stores_8(volatile uint64_t *p, uint64_t words, uint64_t seed);
void probe_stores_16(volatile __uint128_t *p, uint64_t pairs, uint64_t seed);
void probe_stores_8(volatile uint64_t *p, uint64_t words, uint64_t seed)
{ write_stores_8(p, words, seed); }
void probe_stores_16(volatile __uint128_t *p, uint64_t pairs, uint64_t seed)
{
	volatile uint64_t *w = (volatile uint64_t *)(uintptr_t)p;
	for (uint64_t i = 0; i + WRITE_UNROLL <= pairs * WRITE_WORDS_PER_16;
	     i += WRITE_UNROLL)
		for (uint64_t k = 0; k < WRITE_UNROLL; k++)
			w[i + k] = write_pattern(i + k, seed);
}
EOS
if ! analyse "$t/split.c" | grep -q "probe_stores_16 has no stp\|probe_stores_16 has a store that is not a stp"; then
	echo "write_asm: the check accepts sixteen-byte stores written as two eight-byte stores"
	fail=1
fi
[ $fail -eq 0 ] && echo "write_asm: ok"
exit $fail
