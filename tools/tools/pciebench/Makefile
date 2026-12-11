# pciebench: reads of PCIe configuration space and BARs, timed over runs.
#
# The tool needs no kernel source: it uses /dev/pci (pci(4)) and the headers
# of the installed system.  "make test" builds and runs the unit tests of the
# statistics, the JSON writer, the version parser, the model, the selector
# parser and the streaming sum, and checks that no source of a device read can write.  The kernel
# module is in kmod/.

PROGS=		pciebench barcompat
.MAIN:		all
# The reads and the write test of the BARs.
BARSRCS=	barbench.c barready.c baraccess.c barattr.c barwrite.c \
		bartarget.c barwindow.c baralias.c barcopy.c guard.c
# What the compatibility suite is made of.
COMPATSRCS=	compat_words.c compat_access.c compat_rows_map.c \
		compat_rows_access.c compat_rows_protect.c \
		compat_rows_process.c compat_run.c
SRCS.pciebench=	pciebench.c bench.c devlist.c pcicfg.c stats.c jsonw.c \
		version.c cfgbench.c ${BARSRCS} ctlbench.c sysobs.c hostinfo.c \
		report_text.c report_json.c report_head.c
SRCS.barcompat=	barcompat.c ${COMPATSRCS} compat_report.c devlist.c pcicfg.c \
		jsonw.c version.c hostinfo.c report_head.c barready.c \
		baraccess.c barattr.c bartarget.c guard.c
MAN=		pciebench.8 barcompat.8
WARNS?=		6
CFLAGS+=	-Werror -std=gnu17
LIBADD.pciebench+=	m
LIBADD.barcompat+=	m

TESTDIR=	${.OBJDIR}/tests

# Every test: the source of the test, and the sources of the code it tests.  A
# test of a header alone (keepplan, window) lists stats.c, which it does not
# use: the rule below needs one source to link.
TESTS=		stats jsonw version bench devlist devlist_read stream sysnum \
		barsafe barpass barrw barwrite baralias barcopy writepat compat keepplan seriesnames window holdtab text cfg
TESTSRC_stats=	stats.c
TESTSRC_jsonw=	jsonw.c
TESTSRC_version=	version.c jsonw.c
TESTSRC_bench=	bench.c devlist.c pcicfg.c
TESTSRC_devlist=	devlist.c pcicfg.c
TESTSRC_devlist_read=	devlist.c pcicfg.c
TESTSRC_stream=	stats.c
TESTSRC_sysnum=	stats.c
TESTSRC_text=	report_text.c bench.c devlist.c pcicfg.c stats.c
TESTSRC_cfg=	cfgbench.c bench.c devlist.c
TESTSRC_barsafe=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_barpass=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_barrw=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_baralias=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_barcopy=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_barwrite=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_compat=	${COMPATSRCS} compat_report.c jsonw.c report_head.c \
		version.c guard.c baraccess.c barattr.c
TESTSRC_writepat=	${BARSRCS} report_text.c bench.c devlist.c stats.c
TESTSRC_seriesnames=	stats.c
TESTSRC_keepplan=	stats.c
TESTSRC_window=	stats.c
TESTSRC_holdtab=	stats.c

test: all
	@mkdir -p ${TESTDIR}
.for t in ${TESTS}
	@${CC} -Wall -Wextra -Werror -std=gnu17 -I${.CURDIR} -o ${TESTDIR}/${t}_test \
	    ${.CURDIR}/tests/${t}_test.c \
	    ${TESTSRC_${t}:S,^,${.CURDIR}/,} -lm
	@printf "%s: " ${t}
	@${TESTDIR}/${t}_test
.endfor
	@sh ${.CURDIR}/tests/no_write_test.sh ${.CURDIR}
	@sh ${.CURDIR}/tests/write_asm_test.sh ${.CURDIR} ${.OBJDIR}
	@sh ${.CURDIR}/tests/schema_test.sh ${.CURDIR} ${.OBJDIR}
	@python3 -I -m unittest discover -s ${.CURDIR}/kit/tests

.include <bsd.progs.mk>
