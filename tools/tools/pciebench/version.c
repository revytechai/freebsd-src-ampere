/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/param.h>

#include <string.h>

#include "version.h"

/* A part is a 32-bit unsigned number. */
#define	VERSION_PART_MAX	UINT32_MAX
/* The number base of a part. */
#define	VERSION_BASE		10

static const char *const status_words[] = {
	[VERSION_OK] = "ok",
	[VERSION_TOO_LONG] = "too long",
	[VERSION_NOT_NUMERIC] = "not numeric",
	[VERSION_PART_TOO_WIDE] = "part too wide",
};

static bool
is_digit(char c)
{

	return (c >= '0' && c <= '9');
}

/* Read a part; false if there is no digit or it is wider than 32 bits. */
static enum version_status
read_part(const char **sp, uint32_t *out)
{
	const char *s = *sp;
	uint64_t acc = 0;

	if (!is_digit(*s))
		return (VERSION_NOT_NUMERIC);
	for (; is_digit(*s); s++) {
		acc = acc * VERSION_BASE + (uint64_t)(*s - '0');
		if (acc > VERSION_PART_MAX)
			return (VERSION_PART_TOO_WIDE);
	}
	*sp = s;
	*out = (uint32_t)acc;
	return (VERSION_OK);
}

bool
version_parse(const char *s, struct version *v)
{
	uint32_t *parts[] = { &v->major, &v->minor, &v->patch };
	enum version_status st;
	const char *p;

	memset(v, 0, sizeof(*v));
	if (s == NULL) {
		v->status = VERSION_NOT_NUMERIC;
		return (false);
	}
	if (strlen(s) >= VERSION_STRING_MAX) {
		v->status = VERSION_TOO_LONG;
		return (false);
	}
	strlcpy(v->string, s, sizeof(v->string));
	p = s;
	for (size_t i = 0; i < nitems(parts); i++) {
		st = read_part(&p, parts[i]);
		if (st != VERSION_OK)
			goto fail;
		/* A dot is only taken when another part can follow it. */
		if (*p != '.' || i == nitems(parts) - 1)
			break;
		p++;
	}
	if (*p != '\0' && *p != '-' && *p != '+') {
		st = VERSION_NOT_NUMERIC;
		goto fail;
	}
	if (strlcpy(v->suffix, p, sizeof(v->suffix)) >= sizeof(v->suffix)) {
		st = VERSION_TOO_LONG;
		goto fail;
	}
	v->status = VERSION_OK;
	return (true);
fail:
	v->major = v->minor = v->patch = 0;
	v->suffix[0] = '\0';
	v->status = st;
	return (false);
}

const char *
version_status_word(enum version_status s)
{

	return (status_words[s]);
}

void
version_write_json(struct jsonw *w, const struct version *v)
{

	jsonw_object_begin(w);
	jsonw_key(w, "string");
	jsonw_string(w, v->string);
	if (v->status != VERSION_OK) {
		jsonw_key(w, "available");
		jsonw_bool(w, false);
		jsonw_key(w, "reason");
		jsonw_string(w, version_status_word(v->status));
		jsonw_object_end(w);
		return;
	}
	jsonw_key(w, "major");
	jsonw_u64(w, v->major);
	jsonw_key(w, "minor");
	jsonw_u64(w, v->minor);
	jsonw_key(w, "patch");
	jsonw_u64(w, v->patch);
	if (v->suffix[0] != '\0') {
		jsonw_key(w, "suffix");
		jsonw_string(w, v->suffix);
	}
	jsonw_object_end(w);
}
