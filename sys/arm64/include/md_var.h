/*-
 * Copyright (c) 1995 Bruce D. Evans.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the author nor the names of contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 *	from: FreeBSD: src/sys/i386/include/md_var.h,v 1.40 2001/07/12
 */

#ifndef	_MACHINE_MD_VAR_H_
#define	_MACHINE_MD_VAR_H_

extern long Maxmem;
extern char sigcode[];
extern int szsigcode;
extern u_long elf_hwcap;
extern u_long elf_hwcap2;
extern u_long elf_hwcap3;
extern u_long elf_hwcap4;
extern u_long linux_elf_hwcap;
extern u_long linux_elf_hwcap2;
extern u_long linux_elf_hwcap3;
extern u_long linux_elf_hwcap4;
#ifdef COMPAT_FREEBSD32
extern u_long elf32_hwcap;
extern u_long elf32_hwcap2;
#endif

struct dumperinfo;
struct minidumpstate;

int cpu_minidumpsys(struct dumperinfo *, const struct minidumpstate *);
void generic_bs_fault(void) __asm(__STRING(generic_bs_fault));
void generic_bs_peek_1(void) __asm(__STRING(generic_bs_peek_1));
void generic_bs_peek_2(void) __asm(__STRING(generic_bs_peek_2));
void generic_bs_peek_4(void) __asm(__STRING(generic_bs_peek_4));
void generic_bs_peek_8(void) __asm(__STRING(generic_bs_peek_8));
void generic_bs_poke_1(void) __asm(__STRING(generic_bs_poke_1));
void generic_bs_poke_2(void) __asm(__STRING(generic_bs_poke_2));
void generic_bs_poke_4(void) __asm(__STRING(generic_bs_poke_4));
void generic_bs_poke_8(void) __asm(__STRING(generic_bs_poke_8));

#ifdef _MD_WANT_SWAPWORD
/*
 * XXX These are implemented primarily for swp/swpb emulation at the moment, and
 * should be used sparingly with consideration -- they aren't implemented for
 * any other platform.  If we use them anywhere else, at a minimum they need
 * KASAN/KMSAN interceptors added.
 */
int	swapueword8(volatile uint8_t *base, uint8_t *val);
int	swapueword32(volatile uint32_t *base, uint32_t *val);
#endif

#ifdef _KERNEL
struct trapframe;
/* Emulate a misaligned access to a bulk window; 1 if it was done. */
int	arm64_kern_align_fixup(struct trapframe *frame, uint64_t far);
/* Are the Device mappings of PCIe windows in effect? */
int	arm64_pcie_device_mappings_active(void);
/*
 * The attribute of a mapping of the kernel's, of a range, asked for with
 * "attr"; see pcie_device_mappings(4).
 */
vm_memattr_t arm64_pcie_memattr(vm_paddr_t pa, vm_size_t size,
    vm_memattr_t attr);
/* Is the attribute one of the Device attributes, bulk and non-posted too? */
int	arm64_pcie_attr_is_device(vm_memattr_t attr);
/*
 * Keep [pa, pa + size), a range that is not RAM and that a driver owns, as the
 * driver asks for it: the rule leaves it alone, as it leaves RAM.  The range
 * is whole pages.  Returns 0, EINVAL (an empty range, one that ends at the
 * end of the address space or wraps, or one that does not start and end on a
 * page boundary) or ENOSPC (the room for ranges is used up).  Every call is
 * an entry of its own; not before SI_SUB_LOCK; see pcie_device_mappings(4).
 */
int	arm64_pcie_keep_range(vm_paddr_t pa, vm_size_t size);
/* Release one entry with exactly these bounds: 0, EINVAL or ENOENT. */
int	arm64_pcie_release_range(vm_paddr_t pa, vm_size_t size);
/* The same for a page of a window that a pager or a program maps. */
vm_memattr_t arm64_pcie_page_memattr(vm_paddr_t pa, vm_memattr_t attr);
/* Decide it all, once, before the first mapping of a window is made. */
void	arm64_pcie_device_mappings_init(void);
#endif

#endif /* !_MACHINE_MD_VAR_H_ */
