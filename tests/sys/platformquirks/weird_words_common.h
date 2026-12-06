/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the weird tests of the words share: the value tables of the tests and
 * a buffer with a canary after it.
 */

#ifndef	_WEIRD_WORDS_COMMON_H_
#define	_WEIRD_WORDS_COMMON_H_

#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#define	WORD_LIMIT	(PLATFORM_KNOB_WORD_SIZE - 1)
#define	SHOWN_SIZE	PLATFORM_KNOB_SHOWN_SIZE
#define	MESSAGE_SIZE	PLATFORM_KNOB_MSG_SIZE
#define	FULL_SIZE	4096
#define	CANARY_SIZE	16
#define	BUF_SWEEP	600
#define	NUMBER_OF_REASONS	8
#define	ESCAPE_WIDTH	PLATFORM_ESCAPE_SIZE
#define	PRINTABLE_FIRST	PLATFORM_PRINTABLE_FIRST
#define	PRINTABLE_LAST	PLATFORM_PRINTABLE_LAST
#define	PRINTABLE_COUNT	(PRINTABLE_LAST - PRINTABLE_FIRST + 1)

static const struct platform_value mapping_values[] = {
	FIXTURE_KNOB_VALUES
};
static const struct platform_value fixup_values[] = {
	FIXTURE_KNOB_VALUES
};

/* A buffer of "size" bytes with a canary after it. */
struct canary_buf {
	char	bytes[FULL_SIZE + CANARY_SIZE];
};

static __inline void
canary_fill(struct canary_buf *b, size_t size)
{

	memset(b->bytes, WEIRD_CANARY, sizeof(b->bytes));
	(void)size;
}

/* Nothing was written after the first "size" bytes. */
static __inline int
canary_intact(const struct canary_buf *b, size_t size)
{
	size_t i;

	for (i = size; i < sizeof(b->bytes); i++)
		if ((unsigned char)b->bytes[i] != WEIRD_CANARY)
			return (0);
	return (1);
}

/* The text is the first n-1 bytes of the full text, and a NUL. */
static __inline void
check_truncation(const char *full, const struct canary_buf *b, size_t buflen,
    const char *what)
{
	size_t flen, want;

	ATF_REQUIRE(buflen > 0);
	flen = strlen(full);
	want = flen < buflen - 1 ? flen : buflen - 1;
	ATF_CHECK_MSG(canary_intact(b, buflen), "%s: wrote past %zu bytes",
	    what, buflen);
	ATF_CHECK_MSG(memchr(b->bytes, '\0', buflen) != NULL,
	    "%s: not terminated in %zu bytes", what, buflen);
	ATF_CHECK_MSG(strlen(b->bytes) <= want && memcmp(b->bytes, full,
	    strlen(b->bytes)) == 0, "%s: not a prefix at %zu: \"%s\"", what,
	    buflen, b->bytes);
}

/* The names of the quirks as the reference spells them. */
static __inline void
reference_names(unsigned int flags, char *out, size_t outlen)
{
	static const struct {
		unsigned int	bit;
		const char	*name;
	} ref[] = {
		{ PQ_PCIE_ECAM_32BIT_READS, "pcie_ecam_32bit_reads" },
		{ PQ_PCIE_DEVICE_MAPPINGS, "pcie_device_mappings" },
		{ PQ_ALIGN_FIXUP, "align_fixup" },
	};
	u_int i;

	out[0] = '\0';
	for (i = 0; i < nitems(ref); i++) {
		if ((flags & ref[i].bit) == 0)
			continue;
		if (out[0] != '\0')
			strlcat(out, " ", outlen);
		strlcat(out, ref[i].name, outlen);
	}
}

#endif	/* _WEIRD_WORDS_COMMON_H_ */
