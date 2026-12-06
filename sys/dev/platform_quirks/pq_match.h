/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The identity of a platform and how a row recognises it.
 */

#ifndef	_DEV_PLATFORM_QUIRKS_PQ_MATCH_H_
#define	_DEV_PLATFORM_QUIRKS_PQ_MATCH_H_

#include <dev/platform_quirks/pq_bits.h>

/*
 * The width of the fields of an ACPI table header, in bytes.  The
 * signature is four bytes, the OEM id six and the table id eight; the
 * last two are space padded.
 */
#define	PLATFORM_SIGNATURE_SIZE	4
#define	PLATFORM_OEM_ID_SIZE		6
#define	PLATFORM_OEM_TABLE_ID_SIZE	8

/* The size of the strings of a SMBIOS identity and of a device tree. */
#define	PLATFORM_SMBIOS_STRING_SIZE	64
#define	PLATFORM_FDT_COMPAT_SIZE	128

/*
 * Where the identity of a platform comes from.  The fields of the kind
 * that is used are the ones that are compared; the fields of the other
 * kinds are not.
 */
enum platform_match_kind {
	PMK_NONE = 0,
	/* The OEM fields of an ACPI table, e.g. the MCFG table. */
	PMK_ACPI_OEM,
	/* The system information of the SMBIOS tables. */
	PMK_SMBIOS,
	/* The "compatible" property of the root node of the device tree. */
	PMK_FDT_COMPAT
};

/*
 * How a row of the registry recognises its platform.
 */
struct platform_match {
	enum platform_match_kind	kind;
	/* PMK_ACPI_OEM: the header of the ACPI table. */
	char		signature[PLATFORM_SIGNATURE_SIZE + 1];
	char		oem_id[PLATFORM_OEM_ID_SIZE + 1];
	char		oem_table_id[PLATFORM_OEM_TABLE_ID_SIZE + 1];
	uint32_t	oem_revision;
	/* PMK_SMBIOS: the system manufacturer and product name. */
	char		smbios_manufacturer[PLATFORM_SMBIOS_STRING_SIZE];
	char		smbios_product[PLATFORM_SMBIOS_STRING_SIZE];
	/* PMK_FDT_COMPAT: the "compatible" property of the root node. */
	char		compatible[PLATFORM_FDT_COMPAT_SIZE];
};

/*
 * The identity of the platform the machine is, as its tables describe it:
 * the same fields a row is matched against, and the length of the
 * property they came from.
 */
struct platform_identity {
	struct platform_match	match;
	size_t			compatible_len;
};

/*
 * Does the ACPI table header match the row?  The fields are compared
 * over their full width: there is no prefix matching, so a variant of a
 * platform is not matched until it has been verified on hardware and
 * added to the registry.
 */
static __inline int
platform_match_acpi_oem(const struct platform_match *m, const char *signature,
    const char *oem_id, const char *oem_table_id, uint32_t oem_revision)
{

	if (memcmp(signature, m->signature, PLATFORM_SIGNATURE_SIZE) != 0)
		return (0);
	if (memcmp(oem_id, m->oem_id, PLATFORM_OEM_ID_SIZE) != 0)
		return (0);
	if (memcmp(oem_table_id, m->oem_table_id,
	    PLATFORM_OEM_TABLE_ID_SIZE) != 0)
		return (0);
	if (oem_revision != m->oem_revision)
		return (0);
	return (1);
}

/*
 * Does the SMBIOS system information match the row?  The manufacturer
 * and the product name are compared over their full width.
 */
static __inline int
platform_match_smbios(const struct platform_match *m,
    const char *manufacturer, const char *product)
{

	if (strcmp(manufacturer, m->smbios_manufacturer) != 0)
		return (0);
	if (strcmp(product, m->smbios_product) != 0)
		return (0);
	return (1);
}

/*
 * Does the "compatible" property of the device tree match the row?  The
 * property is a list of strings separated by NUL bytes; a row matches
 * when one of them is the string of the row, compared over its full
 * width.
 */
static __inline int
platform_match_fdt_compat(const struct platform_match *m, const char *property,
    size_t len)
{
	size_t i, plen, slen;

	slen = strlen(m->compatible);
	if (slen == 0)
		return (0);
	for (i = 0; i < len; i += plen + 1) {
		plen = strnlen(property + i, len - i);
		if (plen == slen && memcmp(property + i, m->compatible,
		    slen) == 0)
			return (1);
	}
	return (0);
}

/* Does the identity match the row? */
static __inline int
platform_identity_matches(const struct platform_match *m,
    const struct platform_identity *id)
{

	switch (m->kind) {
	case PMK_ACPI_OEM:
		if (id->match.kind != PMK_ACPI_OEM)
			return (0);
		return (platform_match_acpi_oem(m, id->match.signature,
		    id->match.oem_id, id->match.oem_table_id,
		    id->match.oem_revision));
	case PMK_SMBIOS:
		if (id->match.kind != PMK_SMBIOS)
			return (0);
		return (platform_match_smbios(m, id->match.smbios_manufacturer,
		    id->match.smbios_product));
	case PMK_FDT_COMPAT:
		if (id->match.kind != PMK_FDT_COMPAT)
			return (0);
		return (platform_match_fdt_compat(m, id->match.compatible,
		    id->compatible_len));
	default:
		return (0);
	}
}

/*
 * The vendor part of a "compatible" string: the text up to the first
 * comma, or all of it when there is none.
 */
static __inline size_t
platform_compat_vendor_len(const char *s)
{
	size_t i;

	for (i = 0; i < PLATFORM_FDT_COMPAT_SIZE && s[i] != '\0' &&
	    s[i] != ','; i++)
		continue;
	return (i);
}

/*
 * Is the identity of the same vendor as the row, whether or not the row
 * matches?  The kind of the two is the same, and for an ACPI table the OEM
 * id is equal over its full width, for the SMBIOS the manufacturer is
 * equal, and for a device tree the vendor part of the first "compatible"
 * string is equal.  It tells a platform that is a near miss of a row from
 * a platform the registry knows nothing about.
 */
static __inline int
platform_identity_same_vendor(const struct platform_match *row,
    const struct platform_identity *id)
{
	size_t len;

	if (row->kind != id->match.kind)
		return (0);
	switch (row->kind) {
	case PMK_ACPI_OEM:
		return (memcmp(row->oem_id, id->match.oem_id,
		    PLATFORM_OEM_ID_SIZE) == 0);
	case PMK_SMBIOS:
		return (strcmp(row->smbios_manufacturer,
		    id->match.smbios_manufacturer) == 0);
	case PMK_FDT_COMPAT:
		len = platform_compat_vendor_len(row->compatible);
		return (len != 0 && len == platform_compat_vendor_len(
		    id->match.compatible) && memcmp(row->compatible,
		    id->match.compatible, len) == 0);
	default:
		return (0);
	}
}

#endif	/* _DEV_PLATFORM_QUIRKS_PQ_MATCH_H_ */
