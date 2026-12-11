# The sources of the compatibility suite (barcompat and the ATF test), in one
# place so that the two Makefiles that build it cannot drift apart.
COMPATSRCS=	compat_words.c compat_access.c compat_rows_map.c \
		compat_rows_access.c compat_rows_protect.c \
		compat_rows_process.c compat_run.c
