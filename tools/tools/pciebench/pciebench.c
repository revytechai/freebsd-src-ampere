/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * pciebench: reads of PCIe configuration space and of BARs, and controls,
 * timed and summarised over several runs.  See pciebench(8).
 */

#include <sys/types.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <unistd.h>

#include "pciebench.h"

/* The long options with no short form; their values are above any character. */
enum long_only {
	OPT_RUNS = 256,
	OPT_BAR_SPAN,
	OPT_MIN_BAR_SIZE,
	OPT_RANDOM_LOADS,
	OPT_CFG_PASSES,
	OPT_RAM_MIB,
	OPT_RAM_COPIES,
	OPT_EXEC_COUNT,
	OPT_NO_CFG,
	OPT_NO_BAR,
	OPT_NO_RAM,
	OPT_NO_EXEC,
	OPT_DEVICE,
	OPT_JSON,
	OPT_LIST,
	OPT_ALLOW_WRITE,
};

static const struct option longopts[] = {
	{ "runs", required_argument, NULL, OPT_RUNS },
	{ "bar-span", required_argument, NULL, OPT_BAR_SPAN },
	{ "min-bar-size", required_argument, NULL, OPT_MIN_BAR_SIZE },
	{ "random-loads", required_argument, NULL, OPT_RANDOM_LOADS },
	{ "cfg-passes", required_argument, NULL, OPT_CFG_PASSES },
	{ "ram-mib", required_argument, NULL, OPT_RAM_MIB },
	{ "ram-copies", required_argument, NULL, OPT_RAM_COPIES },
	{ "exec-count", required_argument, NULL, OPT_EXEC_COUNT },
	{ "no-cfg", no_argument, NULL, OPT_NO_CFG },
	{ "no-bar", no_argument, NULL, OPT_NO_BAR },
	{ "no-ram", no_argument, NULL, OPT_NO_RAM },
	{ "no-exec", no_argument, NULL, OPT_NO_EXEC },
	{ "device", required_argument, NULL, OPT_DEVICE },
	{ "json", no_argument, NULL, OPT_JSON },
	{ "list", no_argument, NULL, OPT_LIST },
	{ "allow-write", required_argument, NULL, OPT_ALLOW_WRITE },
	{ "help", no_argument, NULL, 'h' },
	{ "version", no_argument, NULL, 'V' },
	{ NULL, 0, NULL, 0 },
};

static void
usage(FILE *out)
{

	fprintf(out,
	    "usage: pciebench [--list] [--json] [--runs N] [--device D:B:S:F]\n"
	    "                 [--bar-span MiB] [--random-loads N] [--cfg-passes N]\n"
	    "                 [--ram-mib N] [--ram-copies N] [--exec-count N]\n"
	    "                 [--no-cfg] [--no-bar] [--no-ram] [--no-exec]\n"
	    "                 [--allow-write D:B:S:F:REG]...\n"
	    "       pciebench --version\n"
	    "\n"
	    "Reads PCIe configuration space and the prefetchable BARs of display\n"
	    "devices, and times RAM and fork/exec as controls.  Every measure only\n"
	    "reads.  Needs root: /dev/pci must be opened for reading and writing\n"
	    "for the configuration reads.  No write is ever made, except into a\n"
	    "BAR that --allow-write names (see pciebench(8), WRITES).\n"
	    "  --list           list the devices and their memory BARs, map nothing\n"
	    "  --json           one JSON document (schema %s %s; every version is\n"
	    "                   an object with string, major, minor and patch)\n"
	    "  --runs N         runs, 1 to %d (default %d); each measure reports the\n"
	    "                   median and the spread of its runs\n"
	    "  --device D:B:S:F only this device (decimal domain:bus:slot:function)\n"
	    "  --min-bar-size MiB\n"
	    "                   leave out a prefetchable BAR smaller than this\n"
	    "                   (default %d; 0 reads every one); --list marks\n"
	    "                   such BARs as skipped\n"
	    "  --bar-span MiB   bytes read of a BAR per run, rounded down to a power\n"
	    "                   of two (default %d)\n"
	    "  --random-loads N dependent random loads per BAR (default %ju)\n"
	    "  --cfg-passes N   passes over every device and register (default %d)\n"
	    "  --ram-mib N      size of each RAM copy buffer (default %d)\n"
	    "  --ram-copies N   copies per run (default %d)\n"
	    "  --exec-count N   fork and exec per run (default %d)\n"
	    "  --no-cfg, --no-bar, --no-ram, --no-exec   leave a group out\n"
	    "  --allow-write D:B:S:F:REG\n"
	    "                   write a pattern into the last window of this BAR\n"
	    "                   (a prefetchable BAR of a display device that no\n"
	    "                   driver but the display stub owns), read it back and\n"
	    "                   time the stores; repeat for more BARs, at most %d.\n"
	    "                   Without it nothing is written\n"
	    "  -V, --version    print the version\n"
	    "Exit status: 0 on success, 64 on a wrong option, 69 when /dev/pci\n"
	    "cannot be opened, 1 on other errors.\n",
	    PCIEBENCH_SCHEMA_NAME, PCIEBENCH_SCHEMA_VERSION, RUNS_MAX,
	    DEFAULT_RUNS, DEFAULT_MIN_BAR_MIB, DEFAULT_BAR_SPAN_MIB,
	    (uintmax_t)DEFAULT_RAND_LOADS, DEFAULT_CFG_PASSES, DEFAULT_RAM_MIB,
	    DEFAULT_RAM_COPIES, DEFAULT_EXEC_COUNT, WRITE_TARGETS_MAX);
}

/* A positive count within a limit, or the end of the program. */
static uint64_t
count_arg(const char *name, const char *s, uint64_t max)
{
	char *end;
	unsigned long long v;

	errno = 0;
	v = strtoull(s, &end, 10);
	if (errno != 0 || *s == '\0' || *end != '\0' || v == 0 || v > max)
		errx(EX_USAGE, "%s: a number from 1 to %ju, not \"%s\"", name,
		    (uintmax_t)max, s);
	return (v);
}

/* The largest count that keeps a size in bytes within 64 bits and the room. */
#define	COUNT_MAX	(1ULL << 20)

/* Like count_arg, but 0 is a value too. */
static uint64_t
count_zero_arg(const char *name, const char *s, uint64_t max)
{

	char *end;
	unsigned long long v;

	errno = 0;
	v = strtoull(s, &end, 10);
	if (errno != 0 || *s == '\0' || *end != '\0' || v > max)
		errx(EX_USAGE, "%s: a number from 0 to %ju, not \"%s\"", name,
		    (uintmax_t)max, s);
	return (v);
}

static void
options_default(struct options *o)
{

	*o = (struct options){
		.runs = DEFAULT_RUNS,
		.min_bar = DEFAULT_MIN_BAR_MIB * UNIT_BYTES_PER_MIB,
		.bar_span = DEFAULT_BAR_SPAN_MIB * UNIT_BYTES_PER_MIB,
		.rand_loads = DEFAULT_RAND_LOADS,
		.cfg_passes = DEFAULT_CFG_PASSES,
		.ram_bytes = DEFAULT_RAM_MIB * UNIT_BYTES_PER_MIB,
		.ram_copies = DEFAULT_RAM_COPIES,
		.exec_count = DEFAULT_EXEC_COUNT,
		.do_cfg = true, .do_bar = true, .do_ram = true, .do_exec = true,
	};
}

/* The options that take a number; false if ch is not one of them. */
static bool
parse_number_option(struct options *o, int ch, const char *arg)
{

	switch (ch) {
	case OPT_RUNS:
		o->runs = (int)count_arg("--runs", arg, RUNS_MAX);
		break;
	case OPT_MIN_BAR_SIZE:
		o->min_bar = count_zero_arg("--min-bar-size", arg,
		    COUNT_MAX) * UNIT_BYTES_PER_MIB;
		break;
	case OPT_BAR_SPAN:
		o->bar_span = count_arg("--bar-span", arg,
		    COUNT_MAX) * UNIT_BYTES_PER_MIB;
		break;
	case OPT_RANDOM_LOADS:
		o->rand_loads = count_arg("--random-loads", arg,
		    COUNT_MAX * COUNT_MAX);
		break;
	case OPT_CFG_PASSES:
		o->cfg_passes = (int)count_arg("--cfg-passes", arg,
		    COUNT_MAX);
		break;
	case OPT_RAM_MIB:
		o->ram_bytes = count_arg("--ram-mib", arg,
		    COUNT_MAX) * UNIT_BYTES_PER_MIB;
		break;
	case OPT_RAM_COPIES:
		o->ram_copies = (int)count_arg("--ram-copies", arg,
		    COUNT_MAX);
		break;
	case OPT_EXEC_COUNT:
		o->exec_count = (int)count_arg("--exec-count", arg,
		    COUNT_MAX);
		break;
	default:
		return (false);
	}
	return (true);
}

static void
options_parse(struct options *o, int argc, char **argv)
{
	int ch;

	options_default(o);
	while ((ch = getopt_long(argc, argv, "hV", longopts, NULL)) != -1) {
		switch (ch) {
		case OPT_NO_CFG:
			o->do_cfg = false;
			break;
		case OPT_NO_BAR:
			o->do_bar = false;
			break;
		case OPT_NO_RAM:
			o->do_ram = false;
			break;
		case OPT_NO_EXEC:
			o->do_exec = false;
			break;
		case OPT_DEVICE:
			if (!sel_parse(optarg, &o->dev))
				errx(EX_USAGE, "--device: domain:bus:slot:"
				    "function in decimal, not \"%s\"", optarg);
			o->have_dev = true;
			break;
		case OPT_JSON:
			o->json = true;
			break;
		case OPT_LIST:
			o->list = true;
			break;
		case OPT_ALLOW_WRITE:
			if (o->nallow == WRITE_TARGETS_MAX)
				errx(EX_USAGE, "--allow-write: at most %d "
				    "BARs", WRITE_TARGETS_MAX);
			if (!write_target_parse(optarg, &o->allow[o->nallow]))
				errx(EX_USAGE, "--allow-write: expected "
				    "domain:bus:slot:function:register in "
				    "decimal, for example 0:13:1:0:20, where "
				    "the register is the BAR offset that "
				    "--list prints (16, 20, ... 36), got "
				    "\"%s\"", optarg);
			o->nallow++;
			break;
		case 'V':
			printf("pciebench %s\n", PCIEBENCH_VERSION);
			exit(EXIT_SUCCESS);
		case 'h':
			usage(stdout);
			exit(EXIT_SUCCESS);
		default:
			if (parse_number_option(o, ch, optarg))
				break;
			usage(stderr);
			exit(EX_USAGE);
		}
	}
	if (optind != argc) {
		usage(stderr);
		exit(EX_USAGE);
	}
	if (o->nallow > 0 && !o->do_bar)
		errx(EX_USAGE, "--allow-write writes into BARs and --no-bar "
		    "leaves them out: use one or the other");
}

int
main(int argc, char **argv)
{
	struct options o;
	struct bench b;
	struct hostinfo h;
	int fd, error;

	options_parse(&o, argc, argv);
	hostinfo_read(&h);
	/*
	 * The configuration reads need the device opened for writing (the
	 * kernel treats a read-only open as a promise of no side effects at
	 * all); the tool issues no write.
	 */
	fd = open(PCI_DEVICE_NODE, O_RDWR);
	if (fd < 0) {
		if (errno == EACCES || errno == EPERM)
			errx(EX_UNAVAILABLE, "%s: %s; run as root",
			    PCI_DEVICE_NODE, strerror(errno));
		err(EX_UNAVAILABLE, "%s", PCI_DEVICE_NODE);
	}
	bench_init(&b, o.runs);
	error = devlist_read(fd, &b.devs);
	if (error != 0)
		errc(EXIT_FAILURE, error, "listing the devices");
	if (o.have_dev) {
		bool found = false;

		for (size_t i = 0; i < b.devs.n; i++)
			found |= sel_equal(&b.devs.dev[i].sel, &o.dev);
		if (!found)
			errx(EX_USAGE, "--device: no such device; see pciebench --list");
	}
	if (o.list) {
		if (o.json)
			list_json(stdout, &b.devs, &o, &h);
		else
			list_text(stdout, &b.devs, &o);
		bench_free(&b);
		close(fd);
		return (EXIT_SUCCESS);
	}
	for (int run = 0; run < o.runs; run++) {
		b.run = run;
		cfg_run(&b, fd, &o);
		bar_run(&b, fd, &o);
		ctl_run(&b, &o);
		sysobs_run(&b);
	}
	if (o.json)
		report_json(stdout, &b, &o, &h);
	else
		report_text(stdout, &b, &o, &h);
	bench_free(&b);
	close(fd);
	return (EXIT_SUCCESS);
}
