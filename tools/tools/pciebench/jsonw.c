/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <math.h>

#include "jsonw.h"

/* A JSON string escapes the quote, the backslash and every byte below this. */
#define	JSON_FIRST_PRINTABLE	0x20

static const char *const error_words[] = {
	[JSONW_OK] = "ok",
	[JSONW_VALUE_WITHOUT_KEY] = "value without key",
	[JSONW_KEY_OUTSIDE_OBJECT] = "key outside an object",
	[JSONW_KEY_AFTER_KEY] = "key where a value is due",
	[JSONW_SECOND_TOP_VALUE] = "second value at the top",
	[JSONW_TOO_DEEP] = "too deep",
	[JSONW_UNBALANCED_END] = "end without a matching begin",
};

void
jsonw_init(struct jsonw *w, FILE *out)
{

	*w = (struct jsonw){ .out = out, .error = JSONW_OK };
}

static void
refuse(struct jsonw *w, enum jsonw_error e)
{

	if (w->error == JSONW_OK)
		w->error = e;
}

/*
 * The separator and the checks that go before a value (a scalar, or the
 * begin of an object or an array); false when the value is refused.
 */
static bool
value_prefix(struct jsonw *w)
{
	struct jsonw_level *l;

	if (w->error != JSONW_OK)
		return (false);
	if (w->depth == 0) {
		if (w->top_done) {
			refuse(w, JSONW_SECOND_TOP_VALUE);
			return (false);
		}
		w->top_done = true;
		return (true);
	}
	l = &w->level[w->depth - 1];
	if (l->is_object) {
		if (!l->key_pending) {
			refuse(w, JSONW_VALUE_WITHOUT_KEY);
			return (false);
		}
		l->key_pending = false;
		return (true);
	}
	if (l->has_member)
		fputc(',', w->out);
	l->has_member = true;
	return (true);
}

static void
begin(struct jsonw *w, bool is_object)
{

	if (!value_prefix(w))
		return;
	if (w->depth == JSONW_DEPTH_MAX) {
		refuse(w, JSONW_TOO_DEEP);
		return;
	}
	w->level[w->depth++] = (struct jsonw_level){ .is_object = is_object };
	fputc(is_object ? '{' : '[', w->out);
}

static void
end(struct jsonw *w, bool is_object)
{

	if (w->error != JSONW_OK)
		return;
	if (w->depth == 0 || w->level[w->depth - 1].is_object != is_object ||
	    w->level[w->depth - 1].key_pending) {
		refuse(w, JSONW_UNBALANCED_END);
		return;
	}
	w->depth--;
	fputc(is_object ? '}' : ']', w->out);
}

void
jsonw_object_begin(struct jsonw *w)
{

	begin(w, true);
}

void
jsonw_object_end(struct jsonw *w)
{

	end(w, true);
}

void
jsonw_array_begin(struct jsonw *w)
{

	begin(w, false);
}

void
jsonw_array_end(struct jsonw *w)
{

	end(w, false);
}

static void
put_string(struct jsonw *w, const char *s)
{

	fputc('"', w->out);
	for (; *s != '\0'; s++) {
		unsigned char c = (unsigned char)*s;

		switch (c) {
		case '"':
			fputs("\\\"", w->out);
			break;
		case '\\':
			fputs("\\\\", w->out);
			break;
		case '\n':
			fputs("\\n", w->out);
			break;
		case '\r':
			fputs("\\r", w->out);
			break;
		case '\t':
			fputs("\\t", w->out);
			break;
		default:
			if (c < JSON_FIRST_PRINTABLE)
				fprintf(w->out, "\\u%04x", c);
			else
				fputc(c, w->out);
			break;
		}
	}
	fputc('"', w->out);
}

void
jsonw_key(struct jsonw *w, const char *key)
{
	struct jsonw_level *l;

	if (w->error != JSONW_OK)
		return;
	if (w->depth == 0 || !w->level[w->depth - 1].is_object) {
		refuse(w, JSONW_KEY_OUTSIDE_OBJECT);
		return;
	}
	l = &w->level[w->depth - 1];
	if (l->key_pending) {
		refuse(w, JSONW_KEY_AFTER_KEY);
		return;
	}
	if (l->has_member)
		fputc(',', w->out);
	l->has_member = true;
	l->key_pending = true;
	put_string(w, key);
	fputc(':', w->out);
}

void
jsonw_string(struct jsonw *w, const char *s)
{

	if (value_prefix(w))
		put_string(w, s);
}

void
jsonw_bool(struct jsonw *w, bool v)
{

	if (value_prefix(w))
		fputs(v ? "true" : "false", w->out);
}

void
jsonw_u64(struct jsonw *w, uint64_t v)
{

	if (value_prefix(w))
		fprintf(w->out, "%ju", (uintmax_t)v);
}

void
jsonw_i64(struct jsonw *w, int64_t v)
{

	if (value_prefix(w))
		fprintf(w->out, "%jd", (intmax_t)v);
}

void
jsonw_double(struct jsonw *w, double v)
{

	if (!value_prefix(w))
		return;
	if (isfinite(v))
		fprintf(w->out, "%.9g", v);
	else
		fputs("null", w->out);
}

void
jsonw_null(struct jsonw *w)
{

	if (value_prefix(w))
		fputs("null", w->out);
}

enum jsonw_error
jsonw_error(const struct jsonw *w)
{

	return (w->error);
}

bool
jsonw_complete(const struct jsonw *w)
{

	return (w->error == JSONW_OK && w->depth == 0 && w->top_done);
}

const char *
jsonw_error_word(enum jsonw_error e)
{

	return (error_words[e]);
}
