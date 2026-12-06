/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests of how the identity of the platform is read, on the code of the
 * kernel: extract_kernel.sh takes platform_identity_acpi(),
 * platform_identity_fdt() and platform_op_lookup() out of the files of the
 * framework, and this file supplies the ACPI table header, the device tree
 * and the console that they read.  Every result of every call, the lengths
 * of the "compatible" property at their limit and one past it, and header
 * fields of every content.
 */

#include <sys/param.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#define	DEV_ACPI	1
#define	FDT		1
#define	ARM64_BUS_ACPI	1
#define	ARM64_BUS_FDT	2
#define	AE_OK		0
#define	AE_NOT_FOUND	5
#define	AE_OTHER	9
#define	ACPI_SIG_MCFG	"MCFG"
#define	ACPI_FAILURE(s)	((s) != AE_OK)
#define	CONSOLE_SIZE	1024
#define	PROPERTY_ROOM	512
#define	ROOT_NODE	77

typedef int ACPI_STATUS;
typedef int phandle_t;

typedef struct {
	char		Signature[4];
	uint32_t	Length;
	uint8_t		Revision;
	uint8_t		Checksum;
	char		OemId[6];
	char		OemTableId[8];
	uint32_t	OemRevision;
} ACPI_TABLE_HEADER;

static int arm64_bus_method;
static char console[CONSOLE_SIZE];

/* What the firmware answers. */
static ACPI_STATUS acpi_status;
static ACPI_TABLE_HEADER acpi_header;
static int acpi_calls;
static phandle_t of_root;
static ssize_t of_len;			/* what OF_getprop returns */
static char of_prop[PROPERTY_ROOM];
static size_t of_buflen_seen;
static int of_calls;

static int
console_printf(const char *fmt, ...)
{
	va_list ap;
	size_t used = strlen(console);
	int n;

	va_start(ap, fmt);
	n = vsnprintf(console + used, sizeof(console) - used, fmt, ap);
	va_end(ap);
	return (n);
}

static ACPI_STATUS
AcpiGetTableHeader(const char *sig, int instance, ACPI_TABLE_HEADER *hdr)
{

	acpi_calls++;
	ATF_REQUIRE_STREQ(sig, "MCFG");
	ATF_REQUIRE_EQ(instance, 1);
	if (acpi_status == AE_OK)
		*hdr = acpi_header;
	return (acpi_status);
}

static const char *
AcpiFormatException(ACPI_STATUS s)
{

	return (s == AE_OTHER ? "AE_OTHER" : "AE_?");
}

static phandle_t
OF_peer(phandle_t node)
{

	ATF_REQUIRE_EQ(node, 0);
	return (of_root);
}

static ssize_t
OF_getprop(phandle_t node, const char *name, void *buf, size_t buflen)
{
	size_t n;

	of_calls++;
	ATF_REQUIRE_EQ(node, ROOT_NODE);
	ATF_REQUIRE_STREQ(name, "compatible");
	of_buflen_seen = buflen;
	if (of_len < 0)
		return (of_len);
	n = (size_t)of_len < buflen ? (size_t)of_len : buflen;
	memcpy(buf, of_prop, n);
	return (of_len);
}

int platform_quirks_md_bus_is_acpi(void);
int platform_identity_acpi(struct platform_identity *id);
int platform_identity_fdt(struct platform_identity *id);

/* The bus the machine was booted with, as the architecture says it. */
int
platform_quirks_md_bus_is_acpi(void)
{

	return (arm64_bus_method == ARM64_BUS_ACPI);
}

#define	printf	console_printf
#include "lookup_extract.inc"
#undef printf

static void
reset(void)
{

	console[0] = '\0';
	acpi_status = AE_OK;
	memset(&acpi_header, 0, sizeof(acpi_header));
	acpi_calls = of_calls = 0;
	of_root = ROOT_NODE;
	of_len = -1;
	memset(of_prop, 0, sizeof(of_prop));
	of_buflen_seen = 0;
}

static int
run(struct platform_identity *id)
{

	memset(id, 0x5a, sizeof(*id));
	memset(id, 0, sizeof(*id));
	return (platform_op_lookup(NULL, id));
}

/* The table is there: its fields are copied over their widths. */
ATF_TC_WITHOUT_HEAD(lookup_acpi_found);
ATF_TC_BODY(lookup_acpi_found, tc)
{
	struct platform_identity id;
	unsigned int pos, v;

	reset();
	arm64_bus_method = ARM64_BUS_ACPI;
	memcpy(acpi_header.Signature, "MCFG", 4);
	memcpy(acpi_header.OemId, FIXTURE_MCFG_OEM_ID, 6);
	memcpy(acpi_header.OemTableId, FIXTURE_MCFG_OEM_TABLE_ID, 8);
	acpi_header.OemRevision = 1;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FOUND);
	ATF_CHECK_EQ(id.match.kind, PMK_ACPI_OEM);
	ATF_CHECK(memcmp(id.match.signature, "MCFG", 4) == 0);
	ATF_CHECK(memcmp(id.match.oem_id, FIXTURE_MCFG_OEM_ID, 6) == 0);
	ATF_CHECK(memcmp(id.match.oem_table_id, FIXTURE_MCFG_OEM_TABLE_ID, 8) == 0);
	ATF_CHECK_EQ(id.match.oem_revision, 1);
	ATF_CHECK_EQ(acpi_calls, 1);
	ATF_CHECK_STREQ(console, "");
	/* Every byte of the fields arrives as it is, NUL and high bytes too. */
	for (pos = 0; pos < 6; pos++)
		for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
			acpi_header.OemId[pos] = (char)v;
			ATF_REQUIRE_EQ(run(&id), PQ_LOOKUP_FOUND);
			ATF_REQUIRE_EQ(id.match.oem_id[pos], (char)v);
		}
	for (pos = 0; pos < 8; pos++)
		for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
			acpi_header.OemTableId[pos] = (char)v;
			ATF_REQUIRE_EQ(run(&id), PQ_LOOKUP_FOUND);
			ATF_REQUIRE_EQ(id.match.oem_table_id[pos], (char)v);
		}
	acpi_header.OemRevision = UINT32_MAX;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FOUND);
	ATF_CHECK_EQ(id.match.oem_revision, UINT32_MAX);
}

/* No table is absent; any other failure is unreadable; each says so. */
ATF_TC_WITHOUT_HEAD(lookup_acpi_errors);
ATF_TC_BODY(lookup_acpi_errors, tc)
{
	struct platform_identity id;

	reset();
	arm64_bus_method = ARM64_BUS_ACPI;
	acpi_status = AE_NOT_FOUND;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_ABSENT);
	ATF_CHECK(strstr(console, "no ACPI MCFG table") != NULL);
	ATF_CHECK_EQ(id.match.kind, PMK_NONE);
	console[0] = '\0';
	acpi_status = AE_OTHER;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FAILED);
	ATF_CHECK(strstr(console, "could not be read (AE_OTHER)") != NULL);
	ATF_CHECK_EQ(id.match.kind, PMK_NONE);
}

/* The device tree: no root, no property, the property at its limits. */
ATF_TC_WITHOUT_HEAD(lookup_fdt);
ATF_TC_BODY(lookup_fdt, tc)
{
	struct platform_identity id;
	size_t limit = PLATFORM_FDT_COMPAT_SIZE;

	reset();
	arm64_bus_method = ARM64_BUS_FDT;
	/* No device tree at all: unreadable. */
	of_root = 0;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FAILED);
	ATF_CHECK_EQ(of_calls, 0);
	acpi_calls = 0;
	of_root = ROOT_NODE;
	/* No such property: absent. */
	of_len = -1;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_ABSENT);
	ATF_CHECK_EQ(acpi_calls, 0);
	/* The buffer given leaves room for the NUL. */
	ATF_CHECK_EQ(of_buflen_seen, limit - 1);
	/* The property that is there. */
	memcpy(of_prop, "acme,board\0other,x\0", 19);
	of_len = 19;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FOUND);
	ATF_CHECK_EQ(id.match.kind, PMK_FDT_COMPAT);
	ATF_CHECK_EQ(id.compatible_len, 19);
	ATF_CHECK(memcmp(id.match.compatible, of_prop, 19) == 0);
	ATF_CHECK_EQ(id.match.compatible[19], '\0');
	/* Empty property. */
	of_len = 0;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FOUND);
	ATF_CHECK_EQ(id.compatible_len, 0);
	/* The limit: 127 bytes fit with the NUL, 128 do not. */
	memset(of_prop, 'x', sizeof(of_prop));
	of_len = (ssize_t)(limit - 1);
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FOUND);
	ATF_CHECK_EQ(id.compatible_len, limit - 1);
	ATF_CHECK_EQ(id.match.compatible[limit - 1], '\0');
	of_len = (ssize_t)limit;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FAILED);
	ATF_CHECK_EQ(id.match.kind, PMK_NONE);
	of_len = (ssize_t)(limit + 1);
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FAILED);
	of_len = PROPERTY_ROOM;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_FAILED);
	/* Any negative answer is no property. */
	of_len = -22;
	ATF_CHECK_EQ(run(&id), PQ_LOOKUP_ABSENT);
}

/* A boot of neither kind (or the bus method of garbage) reads nothing. */
ATF_TC_WITHOUT_HEAD(lookup_neither_bus);
ATF_TC_BODY(lookup_neither_bus, tc)
{
	struct platform_identity id;
	int method;

	for (method = -1; method <= 5; method++) {
		if (method == ARM64_BUS_ACPI)
			continue;
		reset();
		arm64_bus_method = method;
		memcpy(of_prop, "a\0", 2);
		of_len = 2;
		/* With a device tree the property is read, ACPI never is. */
		(void)run(&id);
		ATF_CHECK_EQ(acpi_calls, 0);
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, lookup_acpi_found);
	ATF_TP_ADD_TC(tp, lookup_acpi_errors);
	ATF_TP_ADD_TC(tp, lookup_fdt);
	ATF_TP_ADD_TC(tp, lookup_neither_bus);

	return (atf_no_error());
}
