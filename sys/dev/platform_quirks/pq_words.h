/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The words of a knob: the value tables, and the helpers that read and
 * show them.  A domain that has a knob (the forced device mappings, the
 * alignment fault fixup) gives it a value table of its own and a name, and
 * the loader tunable, the sysctl and the tests of the knob read the same
 * table, so that they cannot disagree about what a value is called.  The
 * knobs of the domains are in the files of the domains.
 */

#ifndef	_DEV_PLATFORM_QUIRKS_PQ_WORDS_H_
#define	_DEV_PLATFORM_QUIRKS_PQ_WORDS_H_

#include <dev/platform_quirks/pq_bits.h>

/*
 * The value of a knob: automatic, on or off.  The words are the values:
 * a number is never taken, so that what a knob says is what it means.
 */
enum platform_value_word {
	PQ_VALUE_AUTO = -1,
	PQ_VALUE_OFF = 0,
	PQ_VALUE_ON = 1
};

/*
 * The sizes of what a write of a knob carries and what is said about it.
 * A word is at most PLATFORM_KNOB_WORD_SIZE - 1 bytes; each byte of it is
 * shown as one character or, when it is not printable, as four ("\x1f"),
 * so that the longest word, shown whole, fits in PLATFORM_KNOB_SHOWN_SIZE;
 * and the message that names the knob, shows the word, and lists the
 * words that are accepted and where to see the list fits in
 * PLATFORM_KNOB_MSG_SIZE, whatever the bytes of the word are.
 */
#define	PLATFORM_KNOB_WORD_SIZE		32
#define	PLATFORM_KNOB_SHOWN_SIZE	(4 * PLATFORM_KNOB_WORD_SIZE)
#define	PLATFORM_KNOB_MSG_SIZE		256

/*
 * The value table of a knob: the words a knob takes, ended by an entry
 * with no name.  Each knob has its own table, spelled out, so that the
 * words of one knob can be changed without changing the words of another.
 */
struct platform_value {
	const char	*name;
	int		value;
};

/*
 * The shared value-table helper: the index of a name in the table, or -1
 * when the name is not in it.
 */
static __inline int
platform_value_index(const struct platform_value *tab, const char *name)
{
	int i;

	if (name != NULL) {
		for (i = 0; tab[i].name != NULL; i++)
			if (strcasecmp(tab[i].name, name) == 0)
				return (i);
	}
	return (-1);
}

/*
 * The value a name stands for.  A name that is not in the table falls
 * back to "auto" and "known" is cleared, so that the caller can say so;
 * a name is never used raw.
 */
static __inline int
platform_value_setting(const struct platform_value *tab, const char *name,
    int *known)
{
	int i;

	i = platform_value_index(tab, name);
	if (i < 0) {
		if (known != NULL)
			*known = 0;
		return (PQ_VALUE_AUTO);
	}
	if (known != NULL)
		*known = 1;
	return (tab[i].value);
}

/* The name a value stands for, or NULL when it is not in the table. */
static __inline const char *
platform_value_name(const struct platform_value *tab, int value)
{
	int i;

	for (i = 0; tab[i].name != NULL; i++)
		if (tab[i].value == value)
			return (tab[i].name);
	return (NULL);
}

/* A value table as a printable list, for a _values sysctl. */
static __inline void
platform_value_list(const struct platform_value *tab, char *buf, size_t buflen)
{
	int i;

	if (buflen == 0)
		return;
	buf[0] = '\0';
	for (i = 0; tab[i].name != NULL; i++) {
		if (i > 0)
			strlcat(buf, " ", buflen);
		strlcat(buf, tab[i].name, buflen);
	}
}

/*
 * The word of an "active" sysctl: on or off, from the value table of the
 * knob, so that it says what the knob says.  A table that has no word for
 * the value falls back to the plain word.
 */
static __inline const char *
platform_active_word(const struct platform_value *tab, int active)
{
	const char *name;

	name = platform_value_name(tab, active ? PQ_VALUE_ON : PQ_VALUE_OFF);
	if (name != NULL)
		return (name);
	return (active ? "on" : "off");
}

/*
 * Is what a write carries one word, and nothing else?  The bytes are
 * copied by length and then read as a string, so a NUL inside the write
 * would hide whatever follows it: "on", a NUL and more bytes would be
 * taken as "on".  One NUL at the end is what a client that writes its
 * string with the terminator sends, and is tolerated.
 */
static __inline int
platform_word_is_clean(const char *word, size_t len)
{
	size_t n;

	n = strnlen(word, len);
	if (n == len)
		return (1);
	return (n + 1 == len);
}

/*
 * The word as it is shown: the control characters are escaped, so that a
 * value with a newline in it cannot make the message look like two
 * messages, and so that every byte of the value is seen.
 */
#define	PLATFORM_PRINTABLE_FIRST	0x20	/* the space */
#define	PLATFORM_PRINTABLE_LAST		0x7e	/* the tilde */
#define	PLATFORM_ESCAPE_SIZE		4	/* a backslash, x, two digits */
#define	PLATFORM_NIBBLE_SHIFT		4
#define	PLATFORM_NIBBLE_MASK		0xf

static __inline void
platform_value_escape(const char *word, char *buf, size_t buflen)
{
	static const char hex[] = "0123456789abcdef";
	size_t i, n;
	unsigned char c;

	if (buflen == 0)
		return;
	n = 0;
	for (i = 0; word[i] != '\0'; i++) {
		c = (unsigned char)word[i];
		if (c >= PLATFORM_PRINTABLE_FIRST &&
		    c <= PLATFORM_PRINTABLE_LAST) {
			/* One character, and the NUL that ends the text. */
			if (n + 1 >= buflen)
				break;
			buf[n++] = (char)c;
			continue;
		}
		/* "\\x" and two digits, and the NUL that ends the text. */
		if (n + PLATFORM_ESCAPE_SIZE >= buflen)
			break;
		buf[n++] = '\\';
		buf[n++] = 'x';
		buf[n++] = hex[c >> PLATFORM_NIBBLE_SHIFT];
		buf[n++] = hex[c & PLATFORM_NIBBLE_MASK];
	}
	buf[n] = '\0';
}

/*
 * The tail of the message: the words that are accepted, and where the
 * list is to be seen.
 */
static __inline void
platform_value_expected(const char *values_knob,
    const struct platform_value *tab, char *buf, size_t buflen)
{
	int i;

	for (i = 0; tab[i].name != NULL; i++) {
		strlcat(buf, i > 0 ? ", " : " ", buflen);
		strlcat(buf, tab[i].name, buflen);
	}
	strlcat(buf, " (", buflen);
	strlcat(buf, values_knob, buflen);
	strlcat(buf, ")", buflen);
}

/*
 * The message for a value that is not in the table: what was asked for,
 * what would have been accepted, and where the list is to be seen.  An
 * error that says nothing of the kind leaves the reader guessing.
 */
static __inline void
platform_value_invalid(const char *knob, const char *values_knob,
    const struct platform_value *tab, const char *value, char *buf,
    size_t buflen)
{
	char shown[PLATFORM_KNOB_SHOWN_SIZE];

	if (buflen == 0)
		return;
	platform_value_escape(value != NULL ? value : "", shown,
	    sizeof(shown));
	strlcpy(buf, knob, buflen);
	strlcat(buf, ": invalid value \"", buflen);
	strlcat(buf, shown, buflen);
	strlcat(buf, "\"; expected", buflen);
	platform_value_expected(values_knob, tab, buf, buflen);
}

/*
 * The message for a value that is too long to be a word: as much of it as
 * fits, and the words that are accepted.
 */
static __inline void
platform_value_too_long(const char *knob, const char *values_knob,
    const struct platform_value *tab, const char *word, char *buf,
    size_t buflen)
{
	char shown[PLATFORM_KNOB_SHOWN_SIZE];

	if (buflen == 0)
		return;
	platform_value_escape(word, shown, sizeof(shown));
	strlcpy(buf, knob, buflen);
	strlcat(buf, ": value too long (\"", buflen);
	strlcat(buf, shown, buflen);
	strlcat(buf, "\"); expected", buflen);
	platform_value_expected(values_knob, tab, buf, buflen);
}

/*
 * Is a knob in effect?  The platform wins: where a quirk is in effect,
 * "off" is refused, because the quirk is what keeps a fault from
 * happening.  Otherwise the setting decides.
 */
static __inline int
platform_knob_active(int setting, unsigned int flags, unsigned int mask)
{

	if ((flags & mask) != 0)
		return (1);
	return (setting == PQ_VALUE_ON);
}

/*
 * Was "off" refused, because the platform needs the quirk the knob
 * covers?
 */
static __inline int
platform_knob_off_refused(int setting, unsigned int flags, unsigned int mask)
{

	return (setting == PQ_VALUE_OFF && (flags & mask) != 0);
}

/*
 * A knob: what it is called, and the words it takes.
 */
struct platform_knob {
	const char	*name;		/* the name of the knob */
	const char	*values_name;	/* the name of its _values knob */
	const struct platform_value *values;	/* the words it takes */
};

/*
 * The words of one request: the word that was asked for, and the message
 * that says what was wrong with it.  They belong to the caller, so that
 * two requests cannot mix them up.
 */
struct platform_knob_words {
	char	word[PLATFORM_KNOB_WORD_SIZE];	/* the word that was asked for */
	/* The message for a word that is not one. */
	char	msg[PLATFORM_KNOB_MSG_SIZE];
};

#ifdef	_KERNEL
/*
 * A read-only string sysctl whose value is computed when it is read: the
 * value is copied into the buffer of the caller, which is where it comes
 * from.
 */
int	platform_string_sysctl(SYSCTL_HANDLER_ARGS, const char *value);

/*
 * The word of a knob, from a request: the value of the word, and the word
 * itself in "word".  A word that is not in the table is said on the
 * console, with the words that are accepted, and EINVAL is returned.
 */
int	platform_knob_word(SYSCTL_HANDLER_ARGS, const struct platform_knob *k,
	    struct platform_knob_words *w, int *value);

/* The node of the sysctls of the platform, hw.platform. */
SYSCTL_DECL(_hw_platform);
#endif	/* _KERNEL */

#endif	/* _DEV_PLATFORM_QUIRKS_PQ_WORDS_H_ */
