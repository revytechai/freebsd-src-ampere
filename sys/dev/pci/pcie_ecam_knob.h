/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The knob that forces the aligned dword configuration read of every PCIe
 * host bridge, whatever the platforms say of it: its words, its parse and
 * its resolve, pure so that they can be tested from userland.  It is how the
 * read is measured on a machine whose root complex has no fault.  See
 * pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_ECAM_KNOB_H_
#define	_DEV_PCI_PCIE_ECAM_KNOB_H_

#include <sys/types.h>

#include <dev/pci/pci_host_generic_ecam.h>
#include <dev/pci/pcie_knob_word.h>
#include <dev/pci/pcie_platform.h>

/* The values of hw.pci.device_mappings.ecam_read. */
enum pcie_ecam_knob {
	PCIE_ECAM_KNOB_AUTO = 0,	/* as the platforms say */
	PCIE_ECAM_KNOB_AS_ASKED,	/* asks nothing: the platforms' answer stands */
	PCIE_ECAM_KNOB_ALIGNED_DWORD	/* the aligned dword read, everywhere */
};

/* The words of the knob, as the loader tunable is set and the sysctl reads. */
#define	PCIE_ECAM_KNOB_WORD_AUTO		"auto"
#define	PCIE_ECAM_KNOB_WORD_AS_ASKED		PCIE_ECAM_MODE_WORD_AS_ASKED
#define	PCIE_ECAM_KNOB_WORD_ALIGNED_DWORD	PCIE_ECAM_MODE_WORD_ALIGNED_DWORD

/* The values that the knob accepts, as ecam_read_values lists them. */
#define	PCIE_ECAM_KNOB_VALUES	\
	PCIE_ECAM_KNOB_WORD_AUTO " " PCIE_ECAM_KNOB_WORD_AS_ASKED " " \
	PCIE_ECAM_KNOB_WORD_ALIGNED_DWORD

/* The room for the word of the knob, with its end: more is not a word. */
#define	PCIE_ECAM_KNOB_WORD_MAX		16

/* The name of the loader tunable of the knob. */
#define	PCIE_ECAM_KNOB_TUNABLE	"hw.pci.device_mappings.ecam_read"

/*
 * The console line of a word of the knob that is not on the list: the first
 * argument is the word, the second the list of the words.
 */
#define	PCIE_ECAM_KNOB_UNKNOWN_WORD_FMT	\
	PCIE_ECAM_KNOB_TUNABLE "=\"%s\" is not one of \"%s\": it is taken for " \
	PCIE_ECAM_KNOB_WORD_AUTO ", so each host bridge reads configuration as " \
	"the platforms say; see " PCIE_PLATFORM_DOC "\n"

/* The word of a value of the knob, and the value of a word of it, exactly. */
PCIE_KNOB_FUNCS(pcie_ecam_knob, enum pcie_ecam_knob, PCIE_ECAM_KNOB_WORD_MAX,
    PCIE_ECAM_KNOB_WORD_AUTO, PCIE_ECAM_KNOB_WORD_AS_ASKED,
    PCIE_ECAM_KNOB_WORD_ALIGNED_DWORD)

/*
 * How a host bridge reads configuration: the stricter of what the platforms
 * say of it and what the knob asks.  The aligned dword read is the stricter,
 * and a knob that asks nothing (auto, as_asked) cannot take it away from a
 * platform that needs it.
 */
static __inline enum pcie_ecam_mode
pcie_ecam_knob_resolve(enum pcie_ecam_mode platforms, enum pcie_ecam_knob knob)
{

	if (knob == PCIE_ECAM_KNOB_ALIGNED_DWORD)
		return (PCIE_ECAM_MODE_ALIGNED_DWORD);
	return (platforms);
}

#endif	/* _DEV_PCI_PCIE_ECAM_KNOB_H_ */
