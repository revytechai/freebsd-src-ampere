/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#define	_WITH_GETLINE
#include <stdlib.h>

#include "check.h"
#include "../jsonw.h"

/* Run a writer into a string; the caller frees it. */
struct doc {
	char		*text;
	size_t		len;
	struct jsonw	w;
};

static void
doc_open(struct doc *d)
{
	FILE *f = open_memstream(&d->text, &d->len);

	jsonw_init(&d->w, f);
}

static void
doc_close(struct doc *d)
{
	fclose(d->w.out);
}

int
main(void)
{
	struct doc d;

	/* A nested document, commas where they belong. */
	doc_open(&d);
	jsonw_object_begin(&d.w);
	jsonw_key(&d.w, "a");
	jsonw_u64(&d.w, 18446744073709551615ULL);
	jsonw_key(&d.w, "b");
	jsonw_array_begin(&d.w);
	jsonw_i64(&d.w, -5);
	jsonw_bool(&d.w, true);
	jsonw_null(&d.w);
	jsonw_object_begin(&d.w);
	jsonw_object_end(&d.w);
	jsonw_array_end(&d.w);
	jsonw_key(&d.w, "c");
	jsonw_double(&d.w, 1.5);
	jsonw_object_end(&d.w);
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_OK);
	CHECK(jsonw_complete(&d.w));
	CHECK_STR(d.text, "{\"a\":18446744073709551615,\"b\":[-5,true,null,{}],"
	    "\"c\":1.5}");
	free(d.text);

	/* Escapes: quote, backslash, newline, tab, a control byte. */
	doc_open(&d);
	jsonw_string(&d.w, "q\"b\\n\nt\tc\x01");
	doc_close(&d);
	CHECK_STR(d.text, "\"q\\\"b\\\\n\\nt\\tc\\u0001\"");
	free(d.text);

	/* A number that is not finite is null. */
	doc_open(&d);
	jsonw_array_begin(&d.w);
	jsonw_double(&d.w, HUGE_VAL);
	jsonw_double(&d.w, -HUGE_VAL);
	jsonw_double(&d.w, NAN);
	jsonw_double(&d.w, 0.0);
	jsonw_array_end(&d.w);
	doc_close(&d);
	CHECK_STR(d.text, "[null,null,null,0]");
	free(d.text);

	/* A value in an object with no key is refused, and nothing follows. */
	doc_open(&d);
	jsonw_object_begin(&d.w);
	jsonw_u64(&d.w, 1);
	jsonw_key(&d.w, "k");
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_VALUE_WITHOUT_KEY);
	CHECK_STR(d.text, "{");
	free(d.text);

	/* A key outside an object. */
	doc_open(&d);
	jsonw_array_begin(&d.w);
	jsonw_key(&d.w, "k");
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_KEY_OUTSIDE_OBJECT);
	free(d.text);

	/* A key where a value is due. */
	doc_open(&d);
	jsonw_object_begin(&d.w);
	jsonw_key(&d.w, "a");
	jsonw_key(&d.w, "b");
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_KEY_AFTER_KEY);
	free(d.text);

	/* Two values at the top. */
	doc_open(&d);
	jsonw_u64(&d.w, 1);
	jsonw_u64(&d.w, 2);
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_SECOND_TOP_VALUE);
	CHECK_STR(d.text, "1");
	free(d.text);

	/* An end that closes the wrong kind, and one with nothing open. */
	doc_open(&d);
	jsonw_array_begin(&d.w);
	jsonw_object_end(&d.w);
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_UNBALANCED_END);
	free(d.text);
	doc_open(&d);
	jsonw_array_end(&d.w);
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_UNBALANCED_END);
	free(d.text);

	/* Too deep. */
	doc_open(&d);
	for (int i = 0; i < JSONW_DEPTH_MAX + 1; i++)
		jsonw_array_begin(&d.w);
	doc_close(&d);
	CHECK(jsonw_error(&d.w) == JSONW_TOO_DEEP);
	free(d.text);

	/* A document with an object left open is not complete. */
	doc_open(&d);
	jsonw_object_begin(&d.w);
	CHECK(!jsonw_complete(&d.w));
	doc_close(&d);
	free(d.text);

	CHECK_STR(jsonw_error_word(JSONW_OK), "ok");
	CHECK_STR(jsonw_error_word(JSONW_TOO_DEEP), "too deep");
	return (CHECK_DONE());
}
