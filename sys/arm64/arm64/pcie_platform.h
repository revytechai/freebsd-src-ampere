/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The registration of the platforms that declare properties of the PCIe host
 * bridges they have: pure, so that it can be tested from userland.  The
 * generic host bridge driver asks it once for each bridge it attaches, and the
 * boot asks each platform whether the machine is its own; see
 * pcie_device_mappings(4).
 */

#ifndef	_ARM64_PCIE_PLATFORM_H_
#define	_ARM64_PCIE_PLATFORM_H_

#include <sys/types.h>
#include <sys/linker_set.h>

#include <dev/pci/pci_host_generic_ecam.h>

/* The manual page that describes the properties and their knobs. */
#define	ARM64_PCIE_PLATFORM_DOC	"pcie_device_mappings(4)"

/* The size of the OEM ID field of an ACPI table header, in bytes. */
#define	ARM64_PCIE_OEM_ID_SIZE		6
/* The size of the OEM table ID field of an ACPI table header, in bytes. */
#define	ARM64_PCIE_OEM_TABLE_ID_SIZE	8

/* How the memory windows behind a host bridge are mapped. */
enum arm64_pcie_windows {
	ARM64_PCIE_WINDOWS_AS_ASKED = 0,	/* as each caller asks */
	ARM64_PCIE_WINDOWS_DEVICE		/* as Device mappings */
};

/* The words of the values, as a sysctl shows them. */
#define	ARM64_PCIE_WINDOWS_WORD_AS_ASKED	"as_asked"
#define	ARM64_PCIE_WINDOWS_WORD_DEVICE		"device"
#define	ARM64_PCIE_WINDOWS_VALUES	\
	ARM64_PCIE_WINDOWS_WORD_AS_ASKED " " ARM64_PCIE_WINDOWS_WORD_DEVICE

/* The word of a value; a value that is not one has the word "invalid". */
static __inline const char *
arm64_pcie_windows_word(enum arm64_pcie_windows windows)
{

	switch (windows) {
	case ARM64_PCIE_WINDOWS_AS_ASKED:
		return (ARM64_PCIE_WINDOWS_WORD_AS_ASKED);
	case ARM64_PCIE_WINDOWS_DEVICE:
		return (ARM64_PCIE_WINDOWS_WORD_DEVICE);
	}
	return ("invalid");
}

/*
 * What the firmware says about one host bridge: the identity of the table
 * that describes it, and the segment and the bus range it has.  The two
 * identifiers are fields of fixed width that are not terminated.
 */
struct arm64_pcie_bridge_id {
	const char	*oem_id;
	const char	*oem_table_id;
	u_int		segment;
	u_int		bus_start;
	u_int		bus_end;
};

/* The properties of a host bridge that a platform declares. */
struct arm64_pcie_bridge_props {
	enum pcie_ecam_mode	ecam_read;	/* how it reads configuration */
	enum arm64_pcie_windows	windows;	/* how its windows are mapped */
};

/* What the detection of a platform comes to. */
enum arm64_pcie_detect {
	ARM64_PCIE_DETECT_NO = 0,	/* the machine is not the platform's */
	ARM64_PCIE_DETECT_YES,		/* the machine is the platform's */
	ARM64_PCIE_DETECT_UNKNOWN	/* the platform could not tell */
};

/*
 * The answer of the detection of a platform.  Where it could not tell, the
 * reason is in words that name no platform, and the console says it.
 */
struct arm64_pcie_detection {
	enum arm64_pcie_detect	verdict;
	const char		*reason;	/* with UNKNOWN; may be NULL */
};

/* The words for a platform that could not tell and gave no reason. */
#define	ARM64_PCIE_NO_REASON	"a platform could not tell, and gave no reason"

/*
 * A platform that declares properties.  Its file registers one of these with
 * ARM64_PCIE_PLATFORM(); the generic driver asks each registered platform
 * whether a bridge is one of its own, and names none of them.
 */
struct arm64_pcie_platform {
	const char	*name;		/* what the console calls it */
	/* Is this host bridge one of the platform's?  NULL: none is. */
	bool (*claims_bridge)(const struct arm64_pcie_bridge_id *);
	/* Is this machine the platform's?  NULL: it never says so. */
	struct arm64_pcie_detection (*detect)(void);
	struct arm64_pcie_bridge_props	props;	/* each bridge it claims has */
};

SET_DECLARE(arm64_pcie_platforms, const struct arm64_pcie_platform);
#define	ARM64_PCIE_PLATFORM(platform)	\
	DATA_SET(arm64_pcie_platforms, platform)

/* What the registration comes to for one host bridge. */
struct arm64_pcie_bridge_resolved {
	struct arm64_pcie_bridge_props	props;
	u_int		nclaims;	/* how many platforms claim the bridge */
	const char	*first_claim;	/* the first one that does, or NULL */
};

/*
 * Combine the properties of every platform that claims a bridge: where they
 * differ, the stricter wins (the aligned dword read over the read as asked,
 * the Device mappings over the mappings as asked), because a platform asks
 * for either only to get correct data, and a platform that does not ask has
 * nothing to lose by it.  A bridge that no platform claims is read and mapped
 * as asked, as it always was.  Each bridge is resolved alone: there is no
 * state shared between bridges.
 */
static __inline struct arm64_pcie_bridge_resolved
arm64_pcie_bridge_resolve(const struct arm64_pcie_bridge_id *id)
{
	const struct arm64_pcie_platform **p;
	struct arm64_pcie_bridge_resolved r;

	r.props.ecam_read = PCIE_ECAM_MODE_AS_ASKED;
	r.props.windows = ARM64_PCIE_WINDOWS_AS_ASKED;
	r.nclaims = 0;
	r.first_claim = NULL;
	SET_FOREACH(p, arm64_pcie_platforms) {
		if ((*p)->claims_bridge == NULL || !(*p)->claims_bridge(id))
			continue;
		if (r.nclaims++ == 0)
			r.first_claim = (*p)->name;
		if ((*p)->props.ecam_read == PCIE_ECAM_MODE_ALIGNED_DWORD)
			r.props.ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD;
		if ((*p)->props.windows == ARM64_PCIE_WINDOWS_DEVICE)
			r.props.windows = ARM64_PCIE_WINDOWS_DEVICE;
	}
	return (r);
}

/* What the registration comes to for the machine. */
struct arm64_pcie_machine {
	u_int		nclaims;	/* platforms that claim the machine */
	const char	*first_claim;	/* the first one that does, or NULL */
	const char	*cannot_tell;	/* why one could not tell, or NULL */
};

/*
 * Ask every registered platform whether the machine is its own.  A platform
 * claims it when it says yes and declares Device mappings; one that says yes
 * and declares none claims nothing here.  Where none claims it and a platform
 * could not tell, "cannot_tell" is the reason of the first one that could not,
 * or ARM64_PCIE_NO_REASON where it gave none; a claim by one platform wins
 * over another's doubt.  Every platform is asked, however many there are.
 */
static __inline struct arm64_pcie_machine
arm64_pcie_machine_scan(void)
{
	const struct arm64_pcie_platform **p;
	struct arm64_pcie_detection d;
	struct arm64_pcie_machine m;
	const char *reason = NULL;

	m.nclaims = 0;
	m.first_claim = NULL;
	SET_FOREACH(p, arm64_pcie_platforms) {
		if ((*p)->detect == NULL)
			continue;
		d = (*p)->detect();
		if (d.verdict == ARM64_PCIE_DETECT_YES &&
		    (*p)->props.windows == ARM64_PCIE_WINDOWS_DEVICE) {
			if (m.nclaims++ == 0)
				m.first_claim = (*p)->name;
		} else if (d.verdict == ARM64_PCIE_DETECT_UNKNOWN &&
		    reason == NULL) {
			reason = d.reason != NULL ? d.reason :
			    ARM64_PCIE_NO_REASON;
		}
	}
	m.cannot_tell = m.nclaims == 0 ? reason : NULL;
	return (m);
}

#endif	/* _ARM64_PCIE_PLATFORM_H_ */
