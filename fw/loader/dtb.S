/* v90d loader, DVF9919 build only: the board's device tree, which the
 * loader puts in place of the one the system image carries (boot.h,
 * LD_DTB_SWAP). LD_DTB_FILE is set by the Makefile. Ours; no vendor code. */
	.section .rodata.ld_dtb, "a"
	.balign	8
	.globl	ld_dtb
ld_dtb:
	.incbin	LD_DTB_FILE
	.globl	ld_dtb_end
ld_dtb_end:
#ifdef LD_DTB_RGMII_FILE
	.balign	8
	.globl	ld_dtb_rgmii
ld_dtb_rgmii:
	.incbin	LD_DTB_RGMII_FILE
	.globl	ld_dtb_rgmii_end
ld_dtb_rgmii_end:
#endif
	.section .note.GNU-stack,"",%progbits
