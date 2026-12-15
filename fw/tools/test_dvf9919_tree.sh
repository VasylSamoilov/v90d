#!/bin/sh
# The device tree of the HT802 on the DVF9919 (dvf99-ht802-dvf9919.dts), as
# built, against what refs/dvf9919-facts.md says it must hold; and the
# HT802's own tree, which must not change with it. Run by make release
# DVF9919=1 once the kernel's build has made both.
#   tools/test_dvf9919_tree.sh DTC HT802.dtb DVF9919.dtb
dtc=$1; d=$(mktemp -d); fail=0; n=0
ok() { n=$((n+1)); if ! eval "$1"; then echo "  FAIL: $1"; fail=$((fail+1)); fi; }
"$dtc" -q -I dtb -O dts -o $d/802.dts "$2" && "$dtc" -q -I dtb -O dts -o $d/19.dts "$3" || { echo "dtc failed"; exit 1; }
# node NAME FILE: the node of that name (the first), braces and all
node() {
    awk -v n="$1" '!f && $1 == n && $2 == "{" { f = 1 }
        f { print; o += gsub(/{/, "{"); o -= gsub(/}/, "}"); if (!o) exit }' "$2"
}
for t in 802 19; do
    node clock-hclk $d/$t.dts > $d/$t.hclk
    node ethernet@6e00000 $d/$t.dts > $d/$t.eth
    ok "[ -s $d/$t.hclk ] && [ -s $d/$t.eth ]"
done

# the DVF9919's bus clock: 200 MHz (the UART at 1.5 times 115200 under
# 133.33 MHz, issue #115; U-Boot derives its UART and timer from it)
ok "grep -q 'clock-frequency = <0xbebc200>;' $d/19.hclk"
# its Ethernet as the stock kernel runs it: the PHY found on the MDIO bus,
# generic PHY driver; no fixed link, no PHY named by address
ok "! grep -q -e fixed-link -e phy-handle -e 'mdio {' -e ethernet-phy $d/19.eth"
ok "grep -q 'phy-mode = \"rmii\";' $d/19.eth"
# the HT802's own tree as it was
ok "grep -q 'clock-frequency = <0x7f28155>;' $d/802.hclk"
ok "grep -q 'phy-handle = ' $d/802.eth && grep -q 'ethernet-phy@0 {' $d/802.eth && ! grep -q fixed-link $d/802.eth"

rm -rf $d
echo "dvf9919 tree: $n checks, $fail failures"
[ $fail -eq 0 ]
