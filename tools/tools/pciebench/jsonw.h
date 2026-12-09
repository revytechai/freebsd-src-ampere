/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A writer of one JSON document to a stream.  It keeps the commas, the
 * nesting and the escaping, and refuses what would make an invalid document
 * (a value in an object with no key, a key outside an object, two values at
 * the top, a nesting that is too deep): the first refusal is kept, and
 * nothing more is written after it.
 */

#ifndef _PCIEBENCH_JSONW_H_
#define	_PCIEBENCH_JSONW_H_

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/* The deepest nesting of objects and arrays. */
#define	JSONW_DEPTH_MAX	16

enum jsonw_error {
	JSONW_OK = 0,
	JSONW_VALUE_WITHOUT_KEY,	/* a value in an object, no key before it */
	JSONW_KEY_OUTSIDE_OBJECT,
	JSONW_KEY_AFTER_KEY,		/* a key where a value is due */
	JSONW_SECOND_TOP_VALUE,
	JSONW_TOO_DEEP,
	JSONW_UNBALANCED_END,		/* an end with no begin of its kind */
};

struct jsonw_level {
	bool	is_object;
	bool	has_member;	/* a member was written at this level */
	bool	key_pending;	/* a key was written, its value is due */
};

struct jsonw {
	FILE			*out;
	int			depth;
	bool			top_done;
	enum jsonw_error	error;
	struct jsonw_level	level[JSONW_DEPTH_MAX];
};

void	jsonw_init(struct jsonw *w, FILE *out);
void	jsonw_object_begin(struct jsonw *w);
void	jsonw_object_end(struct jsonw *w);
void	jsonw_array_begin(struct jsonw *w);
void	jsonw_array_end(struct jsonw *w);
void	jsonw_key(struct jsonw *w, const char *key);
void	jsonw_string(struct jsonw *w, const char *s);
void	jsonw_bool(struct jsonw *w, bool v);
void	jsonw_u64(struct jsonw *w, uint64_t v);
void	jsonw_i64(struct jsonw *w, int64_t v);
/* A number; a value that is not finite is null, as JSON has no word for it. */
void	jsonw_double(struct jsonw *w, double v);
void	jsonw_null(struct jsonw *w);
/* The first refusal, JSONW_OK if none; true when the document is complete. */
enum jsonw_error	jsonw_error(const struct jsonw *w);
bool	jsonw_complete(const struct jsonw *w);
const char	*jsonw_error_word(enum jsonw_error e);

#endif	/* _PCIEBENCH_JSONW_H_ */
