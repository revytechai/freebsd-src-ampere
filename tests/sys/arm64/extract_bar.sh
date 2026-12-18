#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Compile the actual BAR and fault paths with userland stand-ins for the VM.
set -eu
cd "$1/sys"
function_body()
{
	awk -v name="$2" '
	    $0 ~ "^" name "\\(" { printing = 1 }
	    printing { print }
	    printing && /^}/ { found = 1; exit }
	    END { if (!found) exit 1 }
	' "$1"
}

policy=dev/pci/pcie_device_mappings.c
echo 'static vm_memattr_t'
function_body "$policy" pcie_memattr_of
echo 'static vm_memattr_t'
function_body "$policy" pcie_page_memattr

sed -n "/^#define[[:space:]]*VPO_FAKE_READONLY[[:space:]]/p" vm/vm_page.h
pmap=arm64/arm64/pmap.c
echo 'static bool'
function_body "$pmap" pmap_memattr_is_device
echo 'static pt_entry_t'
function_body "$pmap" pmap_pte_memattr
echo 'static void'
function_body "$pmap" pmap_page_set_memattr

echo 'static void'
function_body vm/vm_page.c vm_page_initfake_access
echo 'static vm_page_t'
function_body vm/vm_page.c vm_page_getfake_access

echo 'static void bar_map(struct pci_bar_mmap *pbm, struct object *obj) {'
echo 'vm_paddr_t pbase = 0; vm_prot_t prot;'
sed -n '/^pci_bar_mmap(/,/^}/ {
	/^[[:space:]]*prot = VM_PROT_READ/,/;$/p
	/^[[:space:]]*if (obj == NULL)/,/^[[:space:]]*flags = MAP_SHARED;/ {
		/^[[:space:]]*}/,/^[[:space:]]*flags = MAP_SHARED;/ {
			/^[[:space:]]*}/d
			/^[[:space:]]*flags = MAP_SHARED;/d
			p
		}
	}
}' dev/pci/pci_user.c
echo '}'
echo 'static vm_page_t bar_fault(struct object *object, vm_paddr_t paddr) {'
echo 'vm_memattr_t memattr = object->memattr; vm_page_t page;'
sed -n '/^[[:space:]]*page = vm_page_getfake/,/^[[:space:]]*VM_OBJECT_WLOCK(object);/ {
	/VM_OBJECT_WLOCK/d
	p
}' vm/sg_pager.c
echo 'return (page); }'
