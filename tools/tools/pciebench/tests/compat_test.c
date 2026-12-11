/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The compatibility suite against a BAR that is shared memory: the test brings
 * its own ioctl(), which hands out mappings of it with the protection that the
 * request asks for and the attribute the test says the kernel gives.  What can
 * be checked here is what does not depend on a real Device mapping: the rows
 * there are, the words of the errors, that a store is made only where it may
 * be, that a store through a mapping that cannot write is refused, that the
 * kernel refuses to read into one.
 */

#include "fakebar.h"
#include "../compat_internal.h"

#define	WINDOWS		2
#define	BAR_BYTES	(COMPAT_SPAN * WINDOWS)
#define	BAR_REG		FB_REG

static int refuse_errno;	/* every request is refused with this errno */

static void
hook(const struct fb_ask *ask __unused, struct fb_give *give)
{

	give->err = refuse_errno;
}

static const struct compat_row *
row(const struct compat_bar *b, const char *id)
{

	for (size_t i = 0; i < b->nrows; i++)
		if (strcmp(b->row[i].id, id) == 0)
			return (&b->row[i]);
	return (NULL);
}

static bool
word_is(const struct compat_bar *b, const char *id, const char *word)
{
	char buf[COMPAT_WORD_MAX];
	const struct compat_row *r = row(b, id);

	return (r != NULL && strcmp(compat_row_word(r, buf, sizeof(buf)),
	    word) == 0);
}

static bool
ram_untouched(void)
{

	for (size_t i = 0; i < BAR_BYTES; i++)
		if (fb_ram[i] != 0)
			return (false);
	return (true);
}

static void
reset(int granted)
{

	memset(fb_ram, 0, BAR_BYTES);
	fb_attr = granted;
	refuse_errno = 0;
}

static void
run(struct compat_bar *b, bool may_write, uint64_t length)
{
	struct compat_target t = { .sel = { .pc_bus = 13 }, .reg = BAR_REG,
	    .length = length, .may_write = may_write };

	memset(b, 0, sizeof(*b));
	compat_run_bar(-1, &t, b, false);
}

/* The rows there are, in the order the document has them. */
static void
test_the_rows_there_are(void)
{
	static const char *const ids[] = {
		"map.ro.plain", "map.ro.excl", "map.ro.fixed",
		"map.ro.fixed_excl", "map.rw.plain", "map.rw.excl",
		"map.rw.fixed", "map.rw.fixed_excl", "granted.ro.wc",
		"granted.ro.uc", "granted.rw.wc", "granted.rw.uc",
		"load.aligned.ro", "load.unaligned8.ro",
		"load.unaligned_pair.ro", "load.aligned.rw",
		"load.unaligned8.rw", "load.unaligned_pair.rw", "store.one.ro",
		"store.aligned.rw", "libc.memcpy_aligned.rw",
		"libc.memcpy_offset1.rw", "libc.memset.rw",
		"mprotect.add.ro_unaligned", "mprotect.add.store",
		"mprotect.add.rw_unaligned", "mprotect.remove.unaligned",
		"mprotect.remove.store", "mlock.attribute", "promotion.window",
		"kernel.read_into_readonly", "devpci.open_readonly.map",
		"fork.child.ro_unaligned", "fork.child.rw_unaligned",
		"fork.child.rw_store",
	};
	struct compat_bar b;
	size_t at = 0;

	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, false, BAR_BYTES);
	CHECK(b.run);
	for (size_t i = 0; i < nitems(ids); i++) {
		/* Each id is there, after the one before it. */
		bool found = false;

		for (; at < b.nrows && !found; at++)
			found = strcmp(b.row[at].id, ids[i]) == 0;
		if (!found)
			printf("missing or out of order: %s\n", ids[i]);
		CHECK(found);
	}
	CHECK(b.nrows <= COMPAT_ROWS_MAX);
}

/* A kernel that refuses a request gives an errno, in words. */
static void
test_a_refusal_is_a_word(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_UNCACHEABLE);
	refuse_errno = EBUSY;
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "map.ro.plain", "EBUSY"));
	CHECK(word_is(&b, "map.rw.fixed", "EBUSY"));
	CHECK(row(&b, "load.aligned.ro") == NULL);
	refuse_errno = ENOMEM;
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "map.ro.excl", "ENOMEM"));
	refuse_errno = 1234;
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "map.ro.plain", "errno 1234"));
}

/* The granted word is the kernel's, as the tool names it. */
static void
test_the_granted_word_is_the_kernels(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_DEVICE_BULK);
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "granted.rw.wc", "device-nGnRE-bulk"));
	CHECK(row(&b, "granted.rw.wc") != NULL &&
	    row(&b, "granted.rw.wc")->cls == COMPAT_CLASS_GRANTED_WORD);
	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "granted.ro.uc", "uncacheable"));
}

/* Nothing is stored unless the run was told to, and the kernel gave Device. */
static void
test_a_store_is_made_only_where_it_may_be(void)
{
	struct compat_bar b;

	/* Not told to write: every store row is not run, the memory is as it was. */
	reset(VM_MEMATTR_DEVICE_BULK);
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "store.aligned.rw", "not run"));
	CHECK(word_is(&b, "libc.memset.rw", "not run"));
	CHECK(word_is(&b, "mprotect.add.store", "not run"));
	CHECK(word_is(&b, "fork.child.rw_store", "not run"));
	CHECK(ram_untouched());
	/* Told to write, but the kernel gave a Normal attribute: not run. */
	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, true, BAR_BYTES);
	CHECK(word_is(&b, "store.aligned.rw", "not run"));
	CHECK(word_is(&b, "libc.memcpy_aligned.rw", "not run"));
	CHECK(word_is(&b, "mprotect.add.store", "not run"));
	CHECK(ram_untouched());
	/* Told to write, and Device: the stores are made, in the last window. */
	reset(VM_MEMATTR_DEVICE_BULK);
	run(&b, true, BAR_BYTES);
	CHECK(word_is(&b, "store.aligned.rw", "ok"));
	CHECK(word_is(&b, "libc.memcpy_aligned.rw", "ok"));
	CHECK(word_is(&b, "mprotect.add.store", "ok"));
	CHECK(word_is(&b, "fork.child.rw_store", "ok"));
	CHECK(!ram_untouched());
	for (size_t i = 0; i < COMPAT_SPAN; i++)
		if (fb_ram[i] != 0)
			CHECK(false);
}

/* A store through a mapping that cannot write is refused, and so is a read. */
static void
test_a_read_only_mapping_refuses_writes(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, true, BAR_BYTES);
	CHECK(word_is(&b, "store.one.ro", "sigsegv"));
	CHECK(word_is(&b, "kernel.read_into_readonly", "efault"));
	CHECK(word_is(&b, "mprotect.remove.unaligned", "served"));
	CHECK(ram_untouched());
	/* Not told to write: no store is tried, not even a refused one. */
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "store.one.ro", "not run"));
	CHECK(word_is(&b, "kernel.read_into_readonly", "not run"));
}

/* An unaligned load is served by memory the test calls Normal: the row says so. */
static void
test_the_oracle_reads_the_memory_type(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "load.unaligned8.ro", "served"));
	CHECK(row(&b, "load.unaligned8.ro")->memtype == COMPAT_MEMTYPE_NORMAL);
	CHECK(row(&b, "load.unaligned8.ro")->cls == COMPAT_CLASS_SAME);
	CHECK(row(&b, "load.unaligned8.rw")->cls ==
	    COMPAT_CLASS_UNTIL_EL0_FIXUP);
	CHECK(row(&b, "libc.memset.rw")->cls == COMPAT_CLASS_UNTIL_EL0_FIXUP);
	CHECK(row(&b, "libc.memcpy_aligned.rw")->cls == COMPAT_CLASS_SAME);
	CHECK(word_is(&b, "fork.child.ro_unaligned", "served"));
}

static void
test_a_bar_that_is_too_small_is_said(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, true, COMPAT_SPAN);
	CHECK(!b.run);
	CHECK(b.nrows == 0);
	CHECK(strstr(b.why, "smaller than") != NULL);
	CHECK(ram_untouched());
}

static void
test_the_words(void)
{
	char buf[COMPAT_WORD_MAX];

	CHECK_STR(compat_outcome_word(COMPAT_SIGBUS), "sigbus");
	CHECK_STR(compat_outcome_word(COMPAT_OUTCOME_COUNT), "invalid");
	CHECK_STR(compat_class_word(COMPAT_CLASS_UNTIL_EL0_FIXUP),
	    "until the EL0 fixup");
	CHECK_STR(compat_class_word(COMPAT_CLASS_COUNT), "invalid");
	CHECK_STR(compat_memtype_word(COMPAT_MEMTYPE_DEVICE), "device");
	CHECK_STR(compat_errno_name(EEXIST, buf, sizeof(buf)), "EEXIST");
	CHECK_STR(compat_errno_name(9999, buf, sizeof(buf)), "errno 9999");
}

int
main(void)
{

	if (!fb_setup(BAR_BYTES))
		return (FB_EXIT_SETUP);
	fb_hook = hook;
	test_the_words();
	test_the_rows_there_are();
	test_a_refusal_is_a_word();
	test_the_granted_word_is_the_kernels();
	test_a_store_is_made_only_where_it_may_be();
	test_a_read_only_mapping_refuses_writes();
	test_the_oracle_reads_the_memory_type();
	test_a_bar_that_is_too_small_is_said();
	return (CHECK_DONE());
}
