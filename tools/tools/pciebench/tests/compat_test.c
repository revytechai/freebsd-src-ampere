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

#include <stdlib.h>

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

/* The suite stores into the last window only: the first keeps its pattern. */
#define	FIRST_WINDOW_PATTERN	0xa5
static bool
first_window_is(unsigned char pattern)
{

	for (size_t i = 0; i < COMPAT_SPAN; i++)
		if (fb_ram[i] != pattern)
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

/* Told to write, but the kernel gave Normal: every store row is not run. */
static void
normal_grant_stores_not_run(struct compat_bar *b)
{

	reset(VM_MEMATTR_UNCACHEABLE);
	run(b, true, BAR_BYTES);
	CHECK(word_is(b, "store.aligned.rw", "not run"));
	CHECK(word_is(b, "store.one.ro", "not run"));
	CHECK(word_is(b, "kernel.read_into_readonly", "not run"));
	CHECK(word_is(b, "libc.memcpy_aligned.rw", "not run"));
	CHECK(word_is(b, "mprotect.add.store", "not run"));
	CHECK(ram_untouched());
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
	normal_grant_stores_not_run(&b);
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

/*
 * A store through a mapping that cannot write is refused, and so is a read;
 * but only through a mapping the kernel gave a Device attribute: a Normal one
 * is exactly what the suite exists to catch, and it is not stored through.
 */
static void
test_a_read_only_mapping_refuses_writes(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_DEVICE_BULK);
	memset(fb_ram, FIRST_WINDOW_PATTERN, COMPAT_SPAN);
	CHECK(first_window_is(FIRST_WINDOW_PATTERN));
	fb_ram[0] = 0;		/* the check can fail: a zero store is seen */
	CHECK(!first_window_is(FIRST_WINDOW_PATTERN));
	memset(fb_ram, FIRST_WINDOW_PATTERN, COMPAT_SPAN);
	run(&b, true, BAR_BYTES);
	CHECK(word_is(&b, "store.one.ro", "sigsegv"));
	CHECK(word_is(&b, "kernel.read_into_readonly", "efault"));
	CHECK(word_is(&b, "mprotect.remove.unaligned", "served"));
	CHECK(first_window_is(FIRST_WINDOW_PATTERN));
	/* Told to write, but the kernel gave Normal: the probes are not run. */
	normal_grant_stores_not_run(&b);
	/* Not told to write: no store is tried, not even a refused one. */
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "store.one.ro", "not run"));
	CHECK(word_is(&b, "kernel.read_into_readonly", "not run"));
}

/*
 * The oracle, where the kernel does not count the accesses it serves: an
 * unaligned load that is served says nothing, because the kernel may serve it
 * for a Device mapping too (the EL0 fixup).  Only a counted access says.
 */
static void
test_the_oracle_without_a_counter_says_nothing(void)
{
	struct compat_bar b;

	reset(VM_MEMATTR_UNCACHEABLE);
	run(&b, false, BAR_BYTES);
	CHECK(word_is(&b, "load.unaligned8.ro", "served"));
	CHECK(row(&b, "load.unaligned8.ro")->memtype == COMPAT_MEMTYPE_NONE);
	CHECK(row(&b, "load.aligned.ro")->memtype == COMPAT_MEMTYPE_NONE);
	CHECK(row(&b, "load.unaligned8.ro")->cls == COMPAT_CLASS_SAME);
	CHECK(row(&b, "load.unaligned8.rw")->cls ==
	    COMPAT_CLASS_UNTIL_EL0_FIXUP);
	CHECK(row(&b, "libc.memset.rw")->cls == COMPAT_CLASS_UNTIL_EL0_FIXUP);
	CHECK(row(&b, "libc.memcpy_aligned.rw")->cls == COMPAT_CLASS_SAME);
	CHECK(word_is(&b, "fork.child.ro_unaligned", "served"));
}

/* A run with nothing that ran is told from one that ran something. */
static void
test_a_run_with_no_bar_is_said(void)
{
	struct compat_result r;

	memset(&r, 0, sizeof(r));
	CHECK(!compat_any_run(&r));
	r.nbars = 1;
	CHECK(!compat_any_run(&r));	/* a BAR that was not run does not count */
	r.bar[0].run = true;
	CHECK(!compat_any_run(&r));	/* a run with no row is no evidence */
	CHECK(compat_add(&r.bar[0], "map.ro.plain", COMPAT_OK, 0,
	    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL));
	CHECK(compat_any_run(&r));
}

/* Every BAR that could not run is named, with its reason, however many. */
static void
test_the_message_names_every_bar_that_could_not_run(void)
{
	struct compat_result r;
	struct hostinfo h = { .hostname = "host", .machine = "arm64" };
	FILE *out = tmpfile(), *err = tmpfile();
	char text[8192], pad[120], sel[32];
	size_t n;

	CHECK(out != NULL && err != NULL);
	memset(&r, 0, sizeof(r));
	r.nbars = COMPAT_BARS_MAX;
	memset(pad, 'x', sizeof(pad) - 1);
	pad[sizeof(pad) - 1] = '\0';
	for (size_t i = 0; i < r.nbars; i++) {
		r.bar[i].sel = (struct pcisel){ .pc_bus = 13,
		    .pc_dev = (uint8_t)i };
		r.bar[i].reg = FB_REG;
		snprintf(r.bar[i].why, sizeof(r.bar[i].why),
		    "reason %02zu %s", i, pad);
	}
	CHECK(compat_finish(&r, &h, false, out, err) == EXIT_FAILURE);
	rewind(err);
	n = fread(text, 1, sizeof(text) - 1, err);
	text[n] = '\0';
	for (size_t i = 0; i < r.nbars; i++) {
		snprintf(sel, sizeof(sel), "pci0:13:%zu:0", i);
		CHECK(strstr(text, sel) != NULL);
		CHECK(strstr(text, r.bar[i].why) != NULL);
	}
	CHECK(strstr(text, "no BAR was tested") != NULL);
	fclose(out);
	fclose(err);
}

/* The document is printed, and the exit status follows the run. */
static void
test_the_status_of_a_run(void)
{
	struct compat_result r;
	struct hostinfo h = { .hostname = "host", .machine = "arm64" };
	FILE *out = tmpfile(), *err = tmpfile(), *err2 = tmpfile();
	char text[256];

	CHECK(out != NULL && err != NULL && err2 != NULL);
	memset(&r, 0, sizeof(r));
	CHECK(compat_finish(&r, &h, false, out, err) == EXIT_FAILURE);
	rewind(err);
	CHECK(fgets(text, sizeof(text), err) != NULL);
	CHECK(strstr(text, "no display device") != NULL);
	/* One that ran, with a row, exits 0 and says nothing on stderr. */
	memset(&r, 0, sizeof(r));
	r.nbars = 1;
	r.bar[0].run = true;
	r.bar[0].sel = (struct pcisel){ .pc_bus = 13 };
	r.bar[0].reg = FB_REG;
	r.bar[0].length = BAR_BYTES;
	CHECK(compat_add(&r.bar[0], "map.ro.plain", COMPAT_OK, 0,
	    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL));
	CHECK(compat_finish(&r, &h, false, out, err2) == EXIT_SUCCESS);
	rewind(err2);
	CHECK(fgets(text, sizeof(text), err2) == NULL);
	fclose(out);
	fclose(err);
	fclose(err2);
}

/* The counter says Device when it advanced, Normal when it did not, and
   nothing when there is no count or it went backwards. */
static void
test_the_counter_classifies_an_unaligned_load(void)
{

	CHECK(compat_memtype_from_counter(10, 11, true) ==
	    COMPAT_MEMTYPE_DEVICE);
	CHECK(compat_memtype_from_counter(10, 10, true) ==
	    COMPAT_MEMTYPE_NORMAL);
	CHECK(compat_memtype_from_counter(10, 9, true) ==
	    COMPAT_MEMTYPE_NONE);
	CHECK(compat_memtype_from_counter(0, 5, false) ==
	    COMPAT_MEMTYPE_NONE);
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
	test_the_oracle_without_a_counter_says_nothing();
	test_the_counter_classifies_an_unaligned_load();
	test_a_run_with_no_bar_is_said();
	test_the_message_names_every_bar_that_could_not_run();
	test_the_status_of_a_run();
	test_a_bar_that_is_too_small_is_said();
	return (CHECK_DONE());
}
