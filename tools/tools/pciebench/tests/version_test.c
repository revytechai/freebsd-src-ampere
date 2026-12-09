/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <stdlib.h>

#include "check.h"
#include "../version.h"

static char *
json_of(const struct version *v)
{
	char *text;
	size_t len;
	FILE *f = open_memstream(&text, &len);
	struct jsonw w;

	jsonw_init(&w, f);
	version_write_json(&w, v);
	fclose(f);
	return (text);
}

int
main(void)
{
	struct version v;
	char *j;
	char longs[VERSION_STRING_MAX + 8];

	CHECK(version_parse("1.0.0", &v));
	CHECK(v.major == 1 && v.minor == 0 && v.patch == 0);
	CHECK_STR(v.string, "1.0.0");
	CHECK_STR(v.suffix, "");

	/* Leading zeros read as the number; the string is kept as given. */
	CHECK(version_parse("580.178.04", &v));
	CHECK(v.major == 580 && v.minor == 178 && v.patch == 4);
	CHECK_STR(v.string, "580.178.04");

	/* Missing parts read 0 and the string stays. */
	CHECK(version_parse("580.178", &v));
	CHECK(v.major == 580 && v.minor == 178 && v.patch == 0);
	CHECK_STR(v.string, "580.178");
	CHECK(version_parse("7", &v));
	CHECK(v.major == 7 && v.minor == 0 && v.patch == 0);

	/* Suffixes stay in the string and in the suffix. */
	CHECK(version_parse("1.2.3-rc1", &v));
	CHECK(v.major == 1 && v.minor == 2 && v.patch == 3);
	CHECK_STR(v.suffix, "-rc1");
	CHECK_STR(v.string, "1.2.3-rc1");
	CHECK(version_parse("1.2.3+build5", &v));
	CHECK_STR(v.suffix, "+build5");

	/* The widest part. */
	CHECK(version_parse("4294967295.0.0", &v));
	CHECK(v.major == 4294967295U);
	CHECK(!version_parse("4294967296.0.0", &v));
	CHECK(v.status == VERSION_PART_TOO_WIDE);
	CHECK(v.major == 0 && v.minor == 0 && v.patch == 0);

	/* Not a numeric scheme. */
	CHECK(!version_parse("", &v));
	CHECK(v.status == VERSION_NOT_NUMERIC);
	CHECK(!version_parse("abc", &v));
	CHECK(!version_parse("1.", &v));
	CHECK(!version_parse("1.2.3.4", &v));
	CHECK(!version_parse("1.2.3.", &v));
	CHECK(!version_parse("1.2.3.-rc", &v));
	CHECK(!version_parse(".1", &v));
	/* A date is one number. */
	CHECK(version_parse("20261209", &v) && v.major == 20261209U);
	CHECK(!version_parse("b98a104615", &v));
	CHECK(!version_parse(NULL, &v));

	/* Too long. */
	memset(longs, '1', sizeof(longs));
	longs[sizeof(longs) - 1] = '\0';
	CHECK(!version_parse(longs, &v));
	CHECK(v.status == VERSION_TOO_LONG);

	/* The JSON of a version, with and without a suffix, and unavailable. */
	version_parse("580.178.04", &v);
	j = json_of(&v);
	CHECK_STR(j, "{\"string\":\"580.178.04\",\"major\":580,\"minor\":178,"
	    "\"patch\":4}");
	free(j);
	version_parse("1.2.3-rc1", &v);
	j = json_of(&v);
	CHECK_STR(j, "{\"string\":\"1.2.3-rc1\",\"major\":1,\"minor\":2,"
	    "\"patch\":3,\"suffix\":\"-rc1\"}");
	free(j);
	version_parse("b98a104615", &v);
	j = json_of(&v);
	CHECK_STR(j, "{\"string\":\"b98a104615\",\"available\":false,"
	    "\"reason\":\"not numeric\"}");
	free(j);
	CHECK_STR(version_status_word(VERSION_OK), "ok");
	return (CHECK_DONE());
}
