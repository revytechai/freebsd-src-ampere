/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The module: it does nothing at load but make the sysctl tree debug.pciebench.
 * The inputs are set through the tree and a write of 1 to debug.pciebench.run
 * starts a measurement.  See pciebench(8).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/sx.h>
#include <sys/sysctl.h>

#include <dev/pci/pcireg.h>

#include "pciebench_kmod.h"

MALLOC_DEFINE(M_PCIEBENCH, "pciebench", "pciebench probe buffers");

struct pb_state pb = {
	.bar = PCIR_BAR(0),
	.span = PB_SPAN_DEFAULT,
	.map_loops = PB_MAP_LOOPS_DEFAULT,
	.keep = PB_KEEP_OFF,
	.allow_write = PB_WRITE_OFF,
	.write_status = "not run",
	.status = "idle",
	.selftest = "not run",
	.read_view = "not run",
	.rule = PB_RULE_ABSENT,
};

static struct sx pb_lock;
static struct sysctl_ctx_list pb_ctx;
static struct sysctl_oid *pb_root;

static int
pb_sysctl_run(SYSCTL_HANDLER_ARGS)
{
	int v = 0, error;

	error = sysctl_handle_int(oidp, &v, 0, req);
	if (error != 0 || req->newptr == NULL)
		return (error);
	if (v != 1)
		return (EINVAL);
	sx_xlock(&pb_lock);
	error = pb_run();
	sx_xunlock(&pb_lock);
	return (error);
}

static int
pb_sysctl_selftest(SYSCTL_HANDLER_ARGS)
{
	int v = 0, error;

	error = sysctl_handle_int(oidp, &v, 0, req);
	if (error != 0 || req->newptr == NULL)
		return (error);
	if (v != 1)
		return (EINVAL);
	sx_xlock(&pb_lock);
	error = pb_selftest();
	sx_xunlock(&pb_lock);
	return (error);
}

/*
 * The device and the BAR are read by a run with the lock held, so they are
 * written with it held too: a run never sees one change under it.
 */
static int
pb_sysctl_device(SYSCTL_HANDLER_ARGS)
{
	char v[PB_SEL_MAX];
	int error;

	sx_xlock(&pb_lock);
	strlcpy(v, pb.device, sizeof(v));
	error = sysctl_handle_string(oidp, v, sizeof(v), req);
	if (error == 0 && req->newptr != NULL)
		strlcpy(pb.device, v, sizeof(pb.device));
	sx_xunlock(&pb_lock);
	return (error);
}

static int
pb_sysctl_bar(SYSCTL_HANDLER_ARGS)
{
	int v, error;

	sx_xlock(&pb_lock);
	v = pb.bar;
	error = sysctl_handle_int(oidp, &v, 0, req);
	if (error == 0 && req->newptr != NULL)
		pb.bar = v;
	sx_xunlock(&pb_lock);
	return (error);
}

/* The input that keeps the range of the BAR: a word, see keep_values. */
static int
pb_sysctl_keep(SYSCTL_HANDLER_ARGS)
{
	char v[PB_KEEP_WORD_MAX];
	enum pb_keep k;
	int error;

	sx_xlock(&pb_lock);
	strlcpy(v, pb_keep_word(pb.keep), sizeof(v));
	error = sysctl_handle_string(oidp, v, sizeof(v), req);
	if (error == 0 && req->newptr != NULL) {
		if (!pb_keep_parse(v, &k))
			error = EINVAL;
		else if (k == PB_KEEP_ON && !pb_have_keep()) {
			/* Said now, not at the next run. */
			strlcpy(pb.status, PB_KEEP_ABSENT_STATUS,
			    sizeof(pb.status));
			error = EOPNOTSUPP;
		} else
			pb.keep = k;
	}
	sx_xunlock(&pb_lock);
	return (error);
}

/*
 * The input that holds the range of the BAR of the inputs kept, so that a
 * program that maps it between runs gets the attributes it asks for: a word.
 * A read says whether that BAR is held now.
 */
static int
pb_sysctl_hold(SYSCTL_HANDLER_ARGS)
{
	char v[PB_KEEP_WORD_MAX];
	enum pb_keep k;
	int error;

	sx_xlock(&pb_lock);
	strlcpy(v, pb_keep_word(pb_hold_get() ? PB_KEEP_ON : PB_KEEP_OFF),
	    sizeof(v));
	error = sysctl_handle_string(oidp, v, sizeof(v), req);
	if (error == 0 && req->newptr != NULL) {
		if (pb_keep_parse(v, &k))
			error = pb_hold_set(k);
		else
			error = EINVAL;
	}
	sx_xunlock(&pb_lock);
	return (error);
}

/* The input that allows the stores of the write test: a word. */
static int
pb_sysctl_allow_write(SYSCTL_HANDLER_ARGS)
{
	char v[PB_WRITE_WORD_MAX];
	enum pb_write w;
	int error;

	sx_xlock(&pb_lock);
	strlcpy(v, pb_write_word(pb.allow_write), sizeof(v));
	error = sysctl_handle_string(oidp, v, sizeof(v), req);
	if (error == 0 && req->newptr != NULL) {
		if (pb_write_parse(v, &w))
			pb.allow_write = w;
		else
			error = EINVAL;
	}
	sx_xunlock(&pb_lock);
	return (error);
}

/* An input that is a count, bounded. */
static int
pb_sysctl_bounded(SYSCTL_HANDLER_ARGS)
{
	u_int v = *(u_int *)arg1;
	int error;

	error = sysctl_handle_int(oidp, &v, 0, req);
	if (error != 0 || req->newptr == NULL)
		return (error);
	if (v > (u_int)arg2)
		return (EINVAL);
	sx_xlock(&pb_lock);
	*(u_int *)arg1 = v;
	sx_xunlock(&pb_lock);
	return (0);
}

/* The results that are 64-bit counts: a name, where it lives, what it is. */
static const struct {
	const char	*name;
	uint64_t	*value;
	const char	*descr;
} pb_u64_results[] = {
	{ "bar_length", &pb.bar_length,
	    "Length of the BAR of the last run, bytes" },
	{ "wc_stream_first_kibps", &pb.wc_stream_first_kibps,
	    "Aligned 8-byte loads, write-combining, first pass over a window, "
	    "KiB/s" },
	{ "wc_stream_second_kibps", &pb.wc_stream_second_kibps,
	    "Aligned 8-byte loads, write-combining, second pass, KiB/s" },
	{ "uc_stream_first_kibps", &pb.uc_stream_first_kibps,
	    "Aligned 8-byte loads, uncacheable, first pass over a window, "
	    "KiB/s" },
	{ "uc_stream_second_kibps", &pb.uc_stream_second_kibps,
	    "Aligned 8-byte loads, uncacheable, second pass, KiB/s" },
	{ "wc_memcpy_kibps", &pb.wc_memcpy_kibps,
	    "memcpy out of the mapping, write-combining, KiB/s" },
	{ "uc_memcpy_kibps", &pb.uc_memcpy_kibps,
	    "memcpy out of the mapping, uncacheable, KiB/s" },
	{ "ram_memcpy_kibps", &pb.ram_memcpy_kibps,
	    "memcpy between buffers of RAM, KiB/s (control)" },
	{ "wc_stream_first_ldp16_kibps", &pb.wc_stream_first_ldp16_kibps,
	    "Aligned 16-byte loads (a pair of registers), a mapping that can "
	    "write, first pass over a window, KiB/s; 0 where the architecture "
	    "has none" },
	{ "wc_stream_second_ldp16_kibps", &pb.wc_stream_second_ldp16_kibps,
	    "Aligned 16-byte loads, a mapping that can write, second pass, "
	    "KiB/s" },
	{ "copy_fromio_matched_kibps", &pb.copy_fromio_kibps[PB_COPY_MATCHED],
	    "Copy of a page out of a window into RAM, both ends at one place "
	    "modulo 16, KiB/s" },
	{ "copy_fromio_mismatched_kibps",
	    &pb.copy_fromio_kibps[PB_COPY_MISMATCHED],
	    "Copy of a page out of a window into RAM, the ends not at one place "
	    "modulo 16, KiB/s" },
	{ "copy_toio_matched_kibps", &pb.copy_toio_kibps[PB_COPY_MATCHED],
	    "Copy of a page from RAM into a window, ends matched, KiB/s; 0 if "
	    "the write test did not run" },
	{ "copy_toio_mismatched_kibps",
	    &pb.copy_toio_kibps[PB_COPY_MISMATCHED],
	    "Copy of a page from RAM into a window, ends not matched, KiB/s; 0 "
	    "if the write test did not run" },
	{ "copy_memset_matched_kibps", &pb.copy_memset_kibps[PB_COPY_MATCHED],
	    "Fill of a page of a window with zeros at an aligned offset, KiB/s; "
	    "0 if the write test did not run" },
	{ "copy_memset_mismatched_kibps",
	    &pb.copy_memset_kibps[PB_COPY_MISMATCHED],
	    "Fill of a page of a window with zeros at an unaligned offset, KiB/s; "
	    "0 if the write test did not run" },
	{ "copy_fixups_matched", &pb.copy_fixups[PB_COPY_MATCHED],
	    "Accesses the kernel served for the copies whose ends match "
	    "(pcie_device_mappings)" },
	{ "copy_fixups_mismatched", &pb.copy_fixups[PB_COPY_MISMATCHED],
	    "Accesses the kernel served for the copies whose ends do not match" },
	{ "write_mismatches", &pb.write_mismatches,
	    "Words of the write test that did not read back; 0 if not run" },
	{ "dev_write8_kibps", &pb.dev_write8_kibps,
	    "Aligned 8-byte stores, Device mapping, KiB/s; 0 if not run" },
	{ "dev_write16_kibps", &pb.dev_write16_kibps,
	    "Aligned 16-byte stores, Device mapping, KiB/s; 0 if not run" },
	{ "wc_unaligned_ps", &pb.wc_unaligned_ps,
	    "Unaligned 8-byte load, write-combining mapping, ps; 0 if not run" },
	{ "wc_unaligned_fixups", &pb.wc_unaligned_fixups,
	    "Emulated accesses during the unaligned loop (pcie_device_mappings)" },
	{ "wc_map_ps", &pb.wc_map_ps,
	    "pmap_mapdev_attr and pmap_unmapdev, write-combining, ps per pair" },
	{ "uc_map_ps", &pb.uc_map_ps,
	    "pmap_mapdev_attr and pmap_unmapdev, uncacheable, ps per pair" },
};

static void
pb_add_results(struct sysctl_oid_list *l)
{

	SYSCTL_ADD_STRING(&pb_ctx, l, OID_AUTO, "status", CTLFLAG_RD,
	    pb.status, sizeof(pb.status), "ok, or why the last run refused");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "rule", CTLFLAG_RD, &pb.rule, 0,
	    "Device mappings of PCIe windows at the last run: 0 absent, 1 off, 2 on");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "fixups_present", CTLFLAG_RD,
	    &pb.fixups_present, 0, "1 when the kernel counts emulated accesses "
	    "(align_fixups exists), 0 when it does not: wc_unaligned_fixups is "
	    "then not measured");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "misaligned_ok", CTLFLAG_RD,
	    &pb.misaligned_ok, 0, "1 when the run made misaligned accesses to "
	    "the windows (the hardware serves them, or the kernel has the "
	    "fixup), 0 when it made none for want of the fixup: the rows of "
	    "those accesses are then not run and stay 0");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "runs", CTLFLAG_RD,
	    &pb.runs_done, 0, "Runs that finished");
	SYSCTL_ADD_STRING(&pb_ctx, l, OID_AUTO, "write_status", CTLFLAG_RD,
	    pb.write_status, sizeof(pb.write_status),
	    "not run, ok, or why the write test did not store");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "wc_windows_fresh", CTLFLAG_RD,
	    &pb.wc_windows_fresh, 0, "1 when the window of the write-combining "
	    "mapping was read by no earlier run on this BAR, 0 when it may have "
	    "been (the first pass is then not cold); means something only when "
	    "status is ok");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "uc_windows_fresh", CTLFLAG_RD,
	    &pb.uc_windows_fresh, 0, "1 when the window of the uncacheable "
	    "mapping was read by no earlier run on this BAR, 0 when it may have "
	    "been (the first pass is then not cold); means something only when "
	    "status is ok");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "ldp16_windows_fresh", CTLFLAG_RD,
	    &pb.ldp16_windows_fresh, 0, "1 when the window of the sixteen-byte "
	    "loads was read by no earlier run on this BAR, 0 when it may have "
	    "been (the first pass is then not cold); means something only when "
	    "status is ok");
	SYSCTL_ADD_STRING(&pb_ctx, l, OID_AUTO, "read_view", CTLFLAG_RD,
	    pb.read_view, sizeof(pb.read_view), "on when the passes of the "
	    "write-combining and uncacheable mappings were made through a read "
	    "view of them, or why not");
	SYSCTL_ADD_CONST_STRING(&pb_ctx, l, OID_AUTO, "copy_framework",
	    CTLFLAG_RD, pb_copy_framework_word(), "yes when this module was built "
	    "against a kernel that has a copy of its own for windows, no "
	    "otherwise: with yes the copy fixups must be 0");
	SYSCTL_ADD_STRING(&pb_ctx, l, OID_AUTO, "selftest_status", CTLFLAG_RD,
	    pb.selftest, sizeof(pb.selftest), "not run, ok, or what the "
	    "self-test of the kernel's refusals found");
	SYSCTL_ADD_STRING(&pb_ctx, l, OID_AUTO, "wc_granted", CTLFLAG_RD,
	    pb.wc_granted, sizeof(pb.wc_granted),
	    "Attribute the write-combining mapping got, as a word, or unknown");
	SYSCTL_ADD_STRING(&pb_ctx, l, OID_AUTO, "uc_granted", CTLFLAG_RD,
	    pb.uc_granted, sizeof(pb.uc_granted),
	    "Attribute the uncacheable mapping got, as a word, or unknown");
	for (size_t i = 0; i < nitems(pb_u64_results); i++)
		SYSCTL_ADD_U64(&pb_ctx, l, OID_AUTO, pb_u64_results[i].name,
		    CTLFLAG_RD, pb_u64_results[i].value, 0,
		    pb_u64_results[i].descr);
}

static void
pb_add_inputs(struct sysctl_oid_list *l)
{

	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "device",
	    CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_MPSAFE, pb.device,
	    sizeof(pb.device), pb_sysctl_device, "A",
	    "The display device, domain:bus:slot:function in decimal");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "bar",
	    CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_MPSAFE, &pb.bar, 0,
	    pb_sysctl_bar, "I",
	    "The BAR register (16, 20, ... 36), a prefetchable memory BAR");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "span",
	    CTLTYPE_UINT | CTLFLAG_RW | CTLFLAG_MPSAFE, &pb.span,
	    PB_SPAN_MAX, pb_sysctl_bounded, "IU",
	    "Bytes of the BAR that one run reads, at most 64 MiB");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "unaligned_loads",
	    CTLTYPE_UINT | CTLFLAG_RW | CTLFLAG_MPSAFE, &pb.unaligned_loads,
	    PB_LOADS_MAX, pb_sysctl_bounded, "IU",
	    "Unaligned loads on the write-combining mapping; 0 leaves them out");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "map_loops",
	    CTLTYPE_UINT | CTLFLAG_RW | CTLFLAG_MPSAFE, &pb.map_loops,
	    PB_MAP_LOOPS_MAX, pb_sysctl_bounded, "IU",
	    "Map and unmap pairs that time the cost of the mapping; 0 leaves it out");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "keep",
	    CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0,
	    pb_sysctl_keep, "A",
	    "Keep the range of the BAR around the mappings, so that they get "
	    "the attributes asked for: see keep_values; refused on a kernel "
	    "without kept ranges");
	SYSCTL_ADD_CONST_STRING(&pb_ctx, l, OID_AUTO, "keep_values", CTLFLAG_RD,
	    PB_KEEP_VALUES, "The words that keep accepts");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "hold",
	    CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0,
	    pb_sysctl_hold, "A",
	    "Keep the range of the BAR named by device and bar until set off or "
	    "unloaded, so that programs that map it get the attributes they ask "
	    "for: see hold_values; refused on a kernel without kept ranges");
	SYSCTL_ADD_CONST_STRING(&pb_ctx, l, OID_AUTO, "hold_values", CTLFLAG_RD,
	    PB_KEEP_VALUES, "The words that hold accepts");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "allow_write",
	    CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0,
	    pb_sysctl_allow_write, "A",
	    "Allow the write test: stores into the last window of the BAR, see "
	    "allow_write_values; off by default, and the module never writes "
	    "to a device otherwise");
	SYSCTL_ADD_CONST_STRING(&pb_ctx, l, OID_AUTO, "allow_write_values",
	    CTLFLAG_RD, PB_WRITE_VALUES, "The words that allow_write accepts");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "selftest",
	    CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0,
	    pb_sysctl_selftest, "I", "Write 1 to run the self-test of the "
	    "kernel's refusals on the window named above; it changes the "
	    "protection of a mapping of its own and stores nothing; "
	    "selftest_status says what it found");
	SYSCTL_ADD_PROC(&pb_ctx, l, OID_AUTO, "run",
	    CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0, pb_sysctl_run,
	    "I", "Write 1 to measure the BAR named above; status says why not");
}

static void
pb_add_version(struct sysctl_oid_list *l)
{

	SYSCTL_ADD_CONST_STRING(&pb_ctx, l, OID_AUTO, "version", CTLFLAG_RD,
	    PB_VERSION, "Version of the module");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "version_major", CTLFLAG_RD,
	    NULL, PB_VERSION_MAJOR, "Major part of the version");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "version_minor", CTLFLAG_RD,
	    NULL, PB_VERSION_MINOR, "Minor part of the version");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "version_patch", CTLFLAG_RD,
	    NULL, PB_VERSION_PATCH, "Patch part of the version");
	SYSCTL_ADD_CONST_STRING(&pb_ctx, l, OID_AUTO, "version_suffix",
	    CTLFLAG_RD, "", "Suffix of the version, empty for a release");
	SYSCTL_ADD_UINT(&pb_ctx, l, OID_AUTO, "version_available",
	    CTLFLAG_RD, NULL, 1, "1 when the version is a number scheme");
}

static int
pb_load(void)
{
	struct sysctl_oid_list *l;

	sx_init(&pb_lock, "pciebench");
	sysctl_ctx_init(&pb_ctx);
	pb_root = SYSCTL_ADD_NODE(&pb_ctx, SYSCTL_STATIC_CHILDREN(_debug),
	    OID_AUTO, "pciebench", CTLFLAG_RD | CTLFLAG_MPSAFE, NULL,
	    "Read-only probe of a BAR of a display device; see pciebench(8)");
	if (pb_root == NULL) {
		sysctl_ctx_free(&pb_ctx);
		sx_destroy(&pb_lock);
		return (ENOMEM);
	}
	l = SYSCTL_CHILDREN(pb_root);
	pb_add_version(l);
	pb_add_inputs(l);
	pb_add_results(l);
	return (0);
}

static int
pb_unload(void)
{
	int error;

	if (!sx_try_xlock(&pb_lock))
		return (EBUSY);
	error = sysctl_ctx_free(&pb_ctx);
	if (error != 0) {
		sx_xunlock(&pb_lock);
		return (error);
	}
	pb_hold_release_all();
	sx_xunlock(&pb_lock);
	sx_destroy(&pb_lock);
	return (0);
}

static int
pb_modevent(module_t mod __unused, int what, void *arg __unused)
{

	switch (what) {
	case MOD_LOAD:
		return (pb_load());
	case MOD_UNLOAD:
		return (pb_unload());
	default:
		return (EOPNOTSUPP);
	}
}

static moduledata_t pb_mod = {
	"pciebench_kmod",
	pb_modevent,
	NULL
};
DECLARE_MODULE(pciebench_kmod, pb_mod, SI_SUB_KLD, SI_ORDER_ANY);
MODULE_VERSION(pciebench_kmod, 1);
MODULE_DEPEND(pciebench_kmod, pci, 1, 1, 1);
