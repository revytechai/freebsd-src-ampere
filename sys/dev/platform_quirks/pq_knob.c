/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The words of a knob, from a request, and the string sysctl that shows
 * a value: what the knobs of every domain share.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/platform_quirks.h>
#include <dev/platform_quirks/pq_words.h>

/*
 * A read-only string sysctl whose value is computed when it is read: the
 * value is copied into the buffer of the caller, which is where it comes
 * from.
 */
int
platform_string_sysctl(SYSCTL_HANDLER_ARGS, const char *value)
{
	size_t len;

	len = strlen(value) + 1;
	return (SYSCTL_OUT(req, __DECONST(char *, value), len));
}

/*
 * The word of a knob, from a request: the value of the word, and the word
 * itself.  A word that is not in the table is said on the console, with
 * the words that are accepted, and EINVAL is returned: an error that says
 * nothing of the kind leaves the reader guessing.  A request that is not a
 * write has no word to take: it is EINVAL, and nothing is said.
 */
int
platform_knob_word(SYSCTL_HANDLER_ARGS, const struct platform_knob *k,
    struct platform_knob_words *w, int *value)
{
	const struct platform_value *tab = k->values;
	int known;
	size_t len, n;

	if (req->newptr == NULL) {
		/* Not a write: there is no word to take. */
		return (EINVAL);
	}
	len = req->newidx < req->newlen ? req->newlen - req->newidx : 0;
	if (len == 0) {
		platform_value_invalid(k->name, k->values_name, tab, "",
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	if (len > sizeof(w->word) - 1) {
		/*
		 * The word is too long to be a word: say as much of it as
		 * fits, so that the reader knows which value was refused.
		 */
		n = sizeof(w->word) - 1;
		if (SYSCTL_IN(req, w->word, n) != 0)
			return (EINVAL);
		w->word[n] = '\0';
		platform_value_too_long(k->name, k->values_name, tab, w->word,
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	/*
	 * The word is copied in with the sysctl machinery: at run time the
	 * request carries a user address, and reading it directly would
	 * take a fault in kernel mode.
	 */
	if (SYSCTL_IN(req, w->word, len) != 0)
		return (EINVAL);
	w->word[len] = '\0';
	if (!platform_word_is_clean(w->word, len)) {
		/*
		 * A NUL inside the write: it is not a word, and nothing
		 * after the NUL may be ignored.
		 */
		platform_value_invalid(k->name, k->values_name, tab, w->word,
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	*value = platform_value_setting(tab, w->word, &known);
	if (!known) {
		platform_value_invalid(k->name, k->values_name, tab, w->word,
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	return (0);
}
