#!/bin/sh
# Once calls can run, the kernel keeps its messages off the serial console
# (fw/quiet.sh): a line at 115200 holds interrupts for 4 to 7 ms, the TDM
# FIFO covers 2 ms, and the highway restarts under a trained modem
# (HARDWARE.md). A bring-up image (/etc/debug) keeps everything.
#   tools/test_quiet.sh [SHELL]     (default sh; give "busybox sh" too)
SH=${1:-sh}; here=$(cd "$(dirname "$0")" && pwd); d=$(mktemp -d); fail=0; n=0
ok() { n=$((n+1)); if ! eval "$1"; then echo "  FAIL: $1"; fail=$((fail+1)); fi; }
quiet() { PRINTK=$d/printk DEBUGNOTE=$d/debug $SH -c ". $here/../quiet.sh; quiet_console"; }

printf '7\t4\t1\t7\n' > $d/printk
ok "quiet"
ok "[ \"\$(cat $d/printk)\" = 4 ]"             # errors and worse still reach the console
printf '7\t4\t1\t7\n' > $d/printk; : > $d/debug
ok "quiet"
ok "grep -q '^7' $d/printk"                    # bring-up: left as it was
rm -f $d/debug $d/printk
ok "quiet"                                     # no such file (a kernel without it): no failure
ok "grep -q quiet_console $here/../rcS"        # rcS calls it
ok "grep -q '/etc/quiet.sh' $here/../mkinitramfs.sh"

rm -rf $d
echo "quiet ($SH): $n checks, $fail failures"
[ $fail -eq 0 ]
