/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * barcompat: what an application sees through the windows of the prefetchable
 * BARs of the display devices, as words, row by row, for comparing two kernels.
 * See barcompat(8).  It writes only into a BAR that --allow-write names, and
 * there only through a mapping the kernel gave a Device attribute.
 */

#include <sys/types.h>
#include <sys/param.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>
#include <sysexits.h>
#include <unistd.h>

#include "compat.h"
#include "shared/writepat.h"

enum long_only {
	OPT_JSON = 256,
	OPT_DEVICE,
	OPT_ALLOW_WRITE,
};

static const struct option longopts[] = {
	{ "json", no_argument, NULL, OPT_JSON },
	{ "device", required_argument, NULL, OPT_DEVICE },
	{ "allow-write", required_argument, NULL, OPT_ALLOW_WRITE },
	{ "help", no_argument, NULL, 'h' },
	{ "version", no_argument, NULL, 'V' },
	{ NULL, 0, NULL, 0 },
};

static void
usage(FILE *out)
{

	fprintf(out,
	    "usage: barcompat [--json] [--device D:B:S:F] [--allow-write "
	    "D:B:S:F:REG]...\n"
	    "       barcompat --version\n"
	    "\n"
	    "What an application sees through the windows of the prefetchable "
	    "BARs of the\n"
	    "display devices: mappings, loads, stores, changes of protection, "
	    "fork, lock.\n"
	    "Each row is a word; two kernels are compared with compare.py "
	    "--compat.  Needs\n"
	    "root.  Nothing is written, except into a BAR that --allow-write "
	    "names, and\n"
	    "there only through a mapping that the kernel gave a Device "
	    "attribute.\n"
	    "  --json           one JSON document (schema %s %s)\n"
	    "  --device D:B:S:F only this device (decimal)\n"
	    "  --allow-write D:B:S:F:REG\n"
	    "                   store into the last window of this BAR; at most %d\n"
	    "  -V, --version    print the version\n"
	    "Exit status: 0 on success, 64 on a wrong option, 69 when /dev/pci "
	    "cannot be\nopened, 1 on other errors, including a run that tested "
	    "no BAR.\n",
	    COMPAT_SCHEMA_NAME, COMPAT_SCHEMA_VERSION, WRITE_TARGETS_MAX);
}

static void
parse(struct options *o, bool *json, int argc, char **argv)
{
	int ch;

	*o = (struct options){ .runs = 0 };
	while ((ch = getopt_long(argc, argv, "hV", longopts, NULL)) != -1) {
		switch (ch) {
		case OPT_JSON:
			*json = true;
			break;
		case OPT_DEVICE:
			if (!sel_parse(optarg, &o->dev))
				errx(EX_USAGE, "--device: domain:bus:slot:"
				    "function in decimal, not \"%s\"", optarg);
			o->have_dev = true;
			break;
		case OPT_ALLOW_WRITE:
			if (o->nallow == WRITE_TARGETS_MAX)
				errx(EX_USAGE, "--allow-write: at most %d "
				    "BARs", WRITE_TARGETS_MAX);
			if (!write_target_parse(optarg, &o->allow[o->nallow]))
				errx(EX_USAGE, "--allow-write: expected "
				    "domain:bus:slot:function:register in "
				    "decimal, got \"%s\"", optarg);
			o->nallow++;
			break;
		case 'V':
			printf("barcompat %s\n", COMPAT_TOOL_VERSION);
			exit(EXIT_SUCCESS);
		case 'h':
			usage(stdout);
			exit(EXIT_SUCCESS);
		default:
			usage(stderr);
			exit(EX_USAGE);
		}
	}
	if (optind != argc) {
		usage(stderr);
		exit(EX_USAGE);
	}
}

/* The BARs to run: display devices, prefetchable, readable, as asked for. */
static void
run_device(int fd, const struct options *o, const struct devinfo *di,
    struct compat_result *r)
{
	char why[REASON_MAX];
	bool readable = bar_readable(fd, &di->sel, why, sizeof(why));

	for (size_t i = 0; i < di->nbar && r->nbars < nitems(r->bar); i++) {
		const struct bar *bar = &di->bar[i];
		struct compat_target t = { .sel = di->sel, .reg = bar->reg,
		    .length = bar->length };
		struct compat_bar *out = &r->bar[r->nbars];

		if (!bar->prefetchable || !bar->enabled)
			continue;
		r->nbars++;
		*out = (struct compat_bar){ .sel = di->sel };
		out->sel = di->sel;
		out->reg = bar->reg;
		out->length = bar->length;
		if (!readable) {
			strlcpy(out->why, why, sizeof(out->why));
			continue;
		}
		t.may_write = write_target_allowed(o, &di->sel, bar->reg) &&
		    write_driver_ok(di->driver);
		compat_run_bar(fd, &t, out, r->counter);
	}
}

int
main(int argc, char **argv)
{
	struct options o;
	struct devlist dl = { 0 };
	struct hostinfo h;
	static struct compat_result r;
	bool json = false;
	int fd, error, status = EXIT_SUCCESS;

	parse(&o, &json, argc, argv);
	hostinfo_read(&h);
	fd = open(PCI_DEVICE_NODE, O_RDWR);
	if (fd < 0) {
		if (errno == EACCES || errno == EPERM)
			errx(EX_UNAVAILABLE, "%s: %s; run as root",
			    PCI_DEVICE_NODE, strerror(errno));
		err(EX_UNAVAILABLE, "%s", PCI_DEVICE_NODE);
	}
	error = devlist_read(fd, &dl);
	if (error != 0)
		errc(EXIT_FAILURE, error, "listing the devices");
	if (o.have_dev) {
		bool found = false;

		for (size_t d = 0; d < dl.n; d++)
			found |= sel_equal(&dl.dev[d].sel, &o.dev);
		if (!found)
			errx(EX_USAGE, "--device: no such device; see "
			    "pciebench --list (the selector is "
			    "domain:bus:slot:function in decimal)");
	}
	r.counter = compat_have_counter();
	for (size_t d = 0; d < dl.n; d++)
		if (dl.dev[d].display && (!o.have_dev ||
		    sel_equal(&dl.dev[d].sel, &o.dev)))
			run_device(fd, &o, &dl.dev[d], &r);
	status = compat_finish(&r, &h, json, stdout, stderr);
	devlist_free(&dl);
	close(fd);
	return (status);
}
