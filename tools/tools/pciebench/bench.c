/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bench.h"
#include "shared/units.h"

/* The room that the arrays start with, and double from. */
#define	GROW_START	16

static const char *const unavailable_words[] = {
	[UNAVAILABLE_NONE] = "none",
	[UNAVAILABLE_NO_DEVICE] = "no device",
	[UNAVAILABLE_MAP_REFUSED] = "map refused",
	[UNAVAILABLE_NOT_READABLE] = "not readable",
	[UNAVAILABLE_TOO_SMALL] = "too small",
	[UNAVAILABLE_SKIPPED] = "skipped",
	[UNAVAILABLE_ERROR] = "error",
	[UNAVAILABLE_NOT_COLD] = "not cold",
	[UNAVAILABLE_NOT_WRITABLE] = "not writable",
	[UNAVAILABLE_FAULTED] = "faulted",
};

_Static_assert(sizeof(unavailable_words) / sizeof(unavailable_words[0]) ==
    UNAVAILABLE_COUNT, "a word for every code of enum unavailable_code");

const char *
unavailable_word(enum unavailable_code c)
{

	return (unavailable_words[c]);
}

const char *
role_word(enum measure_role r)
{

	return (r == ROLE_PROBE ? "probe" : "control");
}

const char *
direction_word(enum measure_direction d)
{

	return (d == DIR_HIGHER_IS_BETTER ? "higher_is_better" :
	    "lower_is_better");
}

const char *
sysctl_kind_word(enum sysctl_kind k)
{

	switch (k) {
	case SYSCTL_KIND_U64:
		return ("u64");
	case SYSCTL_KIND_BOOL:
		return ("bool");
	case SYSCTL_KIND_STRING:
		return ("string");
	}
	return ("u64");
}

uint64_t
now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * UNIT_NS_PER_SEC + (uint64_t)ts.tv_nsec);
}

void
bench_add_rate(struct bench *b, const char *id, const char *title,
    const char *unit, enum measure_role role, double units, uint64_t t0,
    uint64_t t1)
{

	if (t1 <= t0) {
		bench_unavailable(b, id, title, UNAVAILABLE_ERROR,
		    "the clock did not advance during the measure");
		return;
	}
	bench_add(b, id, title, unit, role, DIR_HIGHER_IS_BETTER,
	    units / ((double)(t1 - t0) / (double)UNIT_NS_PER_SEC));
}

void
bench_init(struct bench *b, int runs)
{

	*b = (struct bench){ .runs = runs };
}

void
bench_free(struct bench *b)
{

	free(b->m);
	free(b->map);
	free(b->sc);
	devlist_free(&b->devs);
	*b = (struct bench){ .runs = 0 };
}

/* Room for one more element of an array of a given size; false if none. */
static bool
grow(void **arr, size_t n, size_t *cap, size_t size)
{
	void *p;

	size_t newcap;

	if (n < *cap)
		return (true);
	newcap = *cap == 0 ? GROW_START : *cap * 2;
	p = realloc(*arr, newcap * size);
	if (p == NULL)
		return (false);
	*arr = p;
	*cap = newcap;
	return (true);
}

static struct measure *
measure_find(struct bench *b, const char *id)
{

	for (size_t i = 0; i < b->nm; i++)
		if (strcmp(b->m[i].id, id) == 0)
			return (&b->m[i]);
	return (NULL);
}

static struct measure *
measure_get(struct bench *b, const char *id, const char *title)
{
	struct measure *m = measure_find(b, id);

	if (m != NULL)
		return (m);
	if (!grow((void **)&b->m, b->nm, &b->cap, sizeof(*b->m)))
		return (NULL);
	m = &b->m[b->nm++];
	memset(m, 0, sizeof(*m));
	strlcpy(m->id, id, sizeof(m->id));
	strlcpy(m->title, title, sizeof(m->title));
	return (m);
}

void
bench_add(struct bench *b, const char *id, const char *title,
    const char *unit, enum measure_role role, enum measure_direction direction,
    double value)
{
	struct measure *m = measure_get(b, id, title);

	if (m == NULL || m->nvalues >= RUNS_MAX) {
		b->dropped++;
		return;
	}
	/* A measure with values is not unavailable, whatever an earlier run said. */
	m->unavailable = UNAVAILABLE_NONE;
	strlcpy(m->unit, unit, sizeof(m->unit));
	m->role = role;
	m->direction = direction;
	m->values[m->nvalues++] = value;
}

void
bench_unavailable(struct bench *b, const char *id, const char *title,
    enum unavailable_code code, const char *reason)
{
	struct measure *m = measure_get(b, id, title);

	if (m == NULL)
		return;
	/* A run that fails is counted, whenever it comes; the last reason stays. */
	m->nfailed++;
	m->unavailable = code;
	strlcpy(m->reason, reason, sizeof(m->reason));
}

const char *
map_access_word(enum map_access a)
{

	switch (a) {
	case MAP_ACCESS_READ_ONLY:
		return ("read-only");
	case MAP_ACCESS_READ_WRITE:
		return ("read-write");
	default:
		return ("invalid");
	}
}

void
bench_add_mapping(struct bench *b, const struct mapping *m)
{

	/* A mapping whose access is no access is not kept, and is counted. */
	if ((unsigned)m->access >= MAP_ACCESS_COUNT) {
		b->dropped++;
		return;
	}
	if (!grow((void **)&b->map, b->nmap, &b->mapcap, sizeof(*b->map)))
		return;
	b->map[b->nmap++] = *m;
}

struct sysctl_obs *
bench_sysctl(struct bench *b, const char *name, enum sysctl_kind kind)
{
	struct sysctl_obs *s;

	for (size_t i = 0; i < b->nsc; i++)
		if (strcmp(b->sc[i].name, name) == 0)
			return (&b->sc[i]);
	if (!grow((void **)&b->sc, b->nsc, &b->sccap, sizeof(*b->sc)))
		return (NULL);
	s = &b->sc[b->nsc++];
	memset(s, 0, sizeof(*s));
	strlcpy(s->name, name, sizeof(s->name));
	s->kind = kind;
	return (s);
}
