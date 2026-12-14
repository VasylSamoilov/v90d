# Keep the kernel's messages off the serial console once calls can run.
# Sourced by rcS; tested on the host by tools/test_quiet.sh.
#
# The console is written at 115200 with the port lock held and interrupts
# off: a 60-character line holds them for about 5 ms, while the TDM FIFO
# covers 2 ms. The highway then restarts and a trained modem on the other
# port fails (HARDWARE.md, "three log lines, and the next call fails").
# Level 4 lets errors and worse through; everything still goes to the
# kernel log (dmesg). A bring-up image (/etc/debug) keeps the full console.
quiet_console() {
    [ -f "${DEBUGNOTE:-/etc/debug}" ] && return 0
    [ -w "${PRINTK:-/proc/sys/kernel/printk}" ] || return 0
    echo 4 > "${PRINTK:-/proc/sys/kernel/printk}"
}
