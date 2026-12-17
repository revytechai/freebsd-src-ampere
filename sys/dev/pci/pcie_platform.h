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

#ifndef	_DEV_PCI_PCIE_PLATFORM_H_
#define	_DEV_PCI_PCIE_PLATFORM_H_

#include <sys/types.h>
#include <sys/linker_set.h>

#include <dev/pci/pci_host_generic_ecam.h>

/* The manual page that describes the properties and their knobs. */
#define	PCIE_PLATFORM_DOC	"pcie_device_mappings(4)"

/* The size of the OEM ID field of an ACPI table header, in bytes. */
#define	PCIE_OEM_ID_SIZE		6
/* The size of the OEM table ID field of an ACPI table header, in bytes. */
#define	PCIE_OEM_TABLE_ID_SIZE	8

/* How the memory windows behind a host bridge are mapped. */
enum pcie_windows {
	PCIE_WINDOWS_AS_ASKED = 0,	/* as each caller asks */
	PCIE_WINDOWS_DEVICE		/* as Device mappings */
};

/* The words of the values, as a sysctl shows them. */
#define	PCIE_WINDOWS_WORD_AS_ASKED	"as_asked"
#define	PCIE_WINDOWS_WORD_DEVICE		"device"
#define	PCIE_WINDOWS_VALUES	\
	PCIE_WINDOWS_WORD_AS_ASKED " " PCIE_WINDOWS_WORD_DEVICE

/* The word of a value; a value that is not one has the word "invalid". */
static __inline const char *
pcie_windows_word(enum pcie_windows windows)
{

	switch (windows) {
	case PCIE_WINDOWS_AS_ASKED:
		return (PCIE_WINDOWS_WORD_AS_ASKED);
	case PCIE_WINDOWS_DEVICE:
		return (PCIE_WINDOWS_WORD_DEVICE);
	}
	return ("invalid");
}

/*
 * What the firmware says about one host bridge: the identity of the table
 * that describes it, and the segment and the bus range it has.  The two
 * identifiers are fields of fixed width that are not terminated.
 */
struct pcie_bridge_id {
	const char	*oem_id;
	const char	*oem_table_id;
	u_int		segment;
	u_int		bus_start;
	u_int		bus_end;
};

/* The properties of a host bridge that a platform declares. */
struct pcie_bridge_props {
	enum pcie_ecam_mode	ecam_read;	/* how it reads configuration */
	enum pcie_windows	windows;	/* how its windows are mapped */
};

/* What the detection of a platform comes to. */
enum pcie_detect {
	PCIE_DETECT_NO = 0,	/* the machine is not the platform's */
	PCIE_DETECT_YES,		/* the machine is the platform's */
	PCIE_DETECT_UNKNOWN	/* the platform could not tell */
};

/*
 * The answer of the detection of a platform.  Where it could not tell, the
 * reason is in words that name no platform, and the console says it.
 */
struct pcie_detection {
	enum pcie_detect	verdict;
	const char		*reason;	/* with UNKNOWN; may be NULL */
};

/* The words for a platform that could not tell and gave no reason. */
#define	PCIE_NO_REASON	"a platform could not tell, and gave no reason"

/*
 * A platform that declares properties.  Its file registers one of these with
 * PCIE_PLATFORM(); the generic driver asks each registered platform
 * whether a bridge is one of its own, and names none of them.
 */
struct pcie_platform {
	const char	*name;		/* what the console calls it */
	/* Is this host bridge one of the platform's?  NULL: none is. */
	bool (*claims_bridge)(const struct pcie_bridge_id *);
	/* Is this machine the platform's?  NULL: it never says so. */
	struct pcie_detection (*detect)(void);
	struct pcie_bridge_props	props;	/* each bridge it claims has */
};

SET_DECLARE(pcie_platforms, const struct pcie_platform);
#define	PCIE_PLATFORM(platform)	\
	DATA_SET(pcie_platforms, platform)

/* What the registration comes to for one host bridge. */
struct pcie_bridge_resolved {
	struct pcie_bridge_props	props;
	u_int		nclaims;	/* platforms that claim the bridge */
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
static __inline struct pcie_bridge_resolved
pcie_bridge_resolve(const struct pcie_bridge_id *id)
{
	const struct pcie_platform **p;
	struct pcie_bridge_resolved r;

	r.props.ecam_read = PCIE_ECAM_MODE_AS_ASKED;
	r.props.windows = PCIE_WINDOWS_AS_ASKED;
	r.nclaims = 0;
	r.first_claim = NULL;
	SET_FOREACH(p, pcie_platforms) {
		if ((*p)->claims_bridge == NULL || !(*p)->claims_bridge(id))
			continue;
		if (r.nclaims++ == 0)
			r.first_claim = (*p)->name;
		if ((*p)->props.ecam_read == PCIE_ECAM_MODE_ALIGNED_DWORD)
			r.props.ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD;
		if ((*p)->props.windows == PCIE_WINDOWS_DEVICE)
			r.props.windows = PCIE_WINDOWS_DEVICE;
	}
	return (r);
}

/* What the registration comes to for the machine. */
struct pcie_machine {
	u_int		nclaims;	/* platforms that claim the machine */
	const char	*first_claim;	/* the first one that does, or NULL */
	const char	*cannot_tell;	/* why one could not tell, or NULL */
};

/*
 * Ask every registered platform whether the machine is its own.  A platform
 * claims it when it says yes and declares Device mappings; one that says yes
 * and declares none claims nothing here.  Where none claims it and a platform
 * could not tell, "cannot_tell" is the reason of the first one that could not,
 * or PCIE_NO_REASON where it gave none; a claim by one platform wins
 * over another's doubt.  Every platform is asked, however many there are.
 */
static __inline struct pcie_machine
pcie_machine_scan(void)
{
	const struct pcie_platform **p;
	struct pcie_detection d;
	struct pcie_machine m;
	const char *reason = NULL;

	m.nclaims = 0;
	m.first_claim = NULL;
	SET_FOREACH(p, pcie_platforms) {
		if ((*p)->detect == NULL)
			continue;
		d = (*p)->detect();
		if (d.verdict == PCIE_DETECT_YES &&
		    (*p)->props.windows == PCIE_WINDOWS_DEVICE) {
			if (m.nclaims++ == 0)
				m.first_claim = (*p)->name;
		} else if (d.verdict == PCIE_DETECT_UNKNOWN &&
		    reason == NULL) {
			reason = d.reason != NULL ? d.reason :
			    PCIE_NO_REASON;
		}
	}
	m.cannot_tell = m.nclaims == 0 ? reason : NULL;
	return (m);
}

#ifdef	_KERNEL
struct _device;

/*
 * Publish the properties of one host bridge as sysctls of its device, and say
 * them on a verbose boot: "ecam_read" is the way its configuration reads are
 * made, which is the bridge's own to know, and "windows" how its memory
 * windows are mapped on this machine.
 */
void	pcie_bridge_sysctls(struct _device *dev, const struct pcie_bridge_id *id,
	    const struct pcie_bridge_resolved *r, enum pcie_ecam_mode ecam_read);
#endif	/* _KERNEL */

#endif	/* _DEV_PCI_PCIE_PLATFORM_H_ */
