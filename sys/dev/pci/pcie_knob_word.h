/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The one place where the word of a knob of the Device mappings of PCIe
 * windows is matched against the words that the knob accepts: exactly, with a
 * cap on its length.  Pure, so that it can be tested from userland.
 */

#ifndef	_DEV_PCI_PCIE_KNOB_WORD_H_
#define	_DEV_PCI_PCIE_KNOB_WORD_H_

#include <sys/types.h>

/* What a word that is on no list comes to. */
#define	PCIE_KNOB_WORD_NOT_FOUND	(-1)

/*
 * The place of "word" in "words", which has "nwords" of them, or
 * PCIE_KNOB_WORD_NOT_FOUND: only a word that is exactly one of them, with no
 * prefix and no trailing text, and shorter than "room" (which holds its end),
 * is found.  A word too long to be one is not read past "room".
 */
static __inline int
pcie_knob_word_find(const char *word, const char *const *words, u_int nwords,
    u_int room)
{
	u_int i, n;

	for (n = 0; n < room && word[n] != '\0'; n++)
		;
	if (n >= room)
		return (PCIE_KNOB_WORD_NOT_FOUND);
	for (i = 0; i < nwords; i++)
		if (__builtin_strcmp(word, words[i]) == 0)
			return ((int)i);
	return (PCIE_KNOB_WORD_NOT_FOUND);
}

/*
 * The two functions of a knob whose values are numbered from 0 as its words
 * are listed, the first being its default: name_word(value) and
 * name_parse(word, &known).  A value that is none of them has the default's
 * word.  A word that is on no list, or is too long to be a word, is taken for
 * the default and "*known" says it was not on the list; no word at all is the
 * default, and is known.  One definition for every knob, so that none of them
 * matches a word its own way.
 */
#define	PCIE_KNOB_FUNCS(name, type, room, ...)				\
static __inline const char *						\
name##_word(type value)							\
{									\
	static const char *const words[] = { __VA_ARGS__ };		\
									\
	return ((u_int)value < sizeof(words) / sizeof(words[0]) ?	\
	    words[value] : words[0]);					\
}									\
									\
static __inline type							\
name##_parse(const char *word, bool *known)				\
{									\
	static const char *const words[] = { __VA_ARGS__ };		\
	int found;							\
									\
	*known = true;							\
	if (word == NULL || word[0] == '\0')				\
		return ((type)0);					\
	found = pcie_knob_word_find(word, words,			\
	    sizeof(words) / sizeof(words[0]), (room));			\
	if (found == PCIE_KNOB_WORD_NOT_FOUND) {			\
		*known = false;						\
		return ((type)0);					\
	}								\
	return ((type)found);						\
}

#endif	/* _DEV_PCI_PCIE_KNOB_WORD_H_ */
