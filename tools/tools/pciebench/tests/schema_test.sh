#!/bin/sh
# The JSON of the tool is a contract: its output, from made-up data, must
# validate against the schema, and the checker must reject a document that
# breaks the schema.  usage: schema_test.sh SRCDIR OBJDIR
src=${1:?usage: schema_test.sh SRCDIR OBJDIR}
obj=${2:?usage: schema_test.sh SRCDIR OBJDIR}
t=$obj/tests
mkdir -p "$t"
${CC:-cc} -Wall -Wextra -Werror -std=gnu17 -I"$src" -o "$t/report_test" \
    "$src/tests/report_test.c" "$src/bench.c" "$src/devlist.c" "$src/pcicfg.c" \
    "$src/stats.c" "$src/jsonw.c" "$src/version.c" "$src/report_json.c" \
    -lm || exit 1
check() { python3 -I "$src/tests/schema_check.py" "$@"; }
fail=0
# The schemas here are what the generator writes, and the versions in the
# generator are the ones the tool writes.
python3 -I "$src/schema/gen_schema.py" "$t/gen" || fail=1
for f in pciebench.result pciebench.list pciebench.compare.devices pciebench.devperf; do
	if ! cmp -s "$t/gen/$f.schema.json" "$src/schema/$f.schema.json"; then
		echo "schema: $f.schema.json differs from the output of gen_schema.py"
		fail=1
	fi
done
for pair in "RESULT_VERSION:PCIEBENCH_SCHEMA_VERSION" \
    "LIST_VERSION:PCIEBENCH_LIST_SCHEMA_VERSION"; do
	py=${pair%%:*}; c=${pair##*:}
	a=$(sed -n "s/^$py = \"\(.*\)\"/\1/p" "$src/schema/gen_schema.py")
	b=$(sed -n "s/^#define.$c.*\"\(.*\)\"/\1/p" "$src/pciebench.h")
	if [ -z "$a" ] || [ "$a" != "$b" ]; then
		echo "schema: $py is \"$a\" in gen_schema.py and \"$b\" in pciebench.h"
		fail=1
	fi
done
"$t/report_test" result > "$t/result.json" || fail=1
"$t/report_test" list > "$t/list.json" || fail=1
check "$src/schema/pciebench.result.schema.json" "$t/result.json" || fail=1
check "$src/schema/pciebench.list.schema.json" "$t/list.json" || fail=1
# The checker must say no to documents that break the contract.
sed 's/"runs":3,//' "$t/result.json" > "$t/no_runs.json"
sed 's/"major":1,/"major":"1",/' "$t/result.json" > "$t/major_string.json"
sed 's/"role":"probe"/"role":"other"/' "$t/result.json" > "$t/bad_role.json"
for bad in no_runs major_string bad_role; do
	if check "$src/schema/pciebench.result.schema.json" "$t/$bad.json" \
	    > /dev/null; then
		echo "schema: $bad passed the checker"
		fail=1
	fi
done
[ $fail -eq 0 ] && echo "schema: ok"
exit $fail
