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
    node line@5f00000 $d/$t.dts > $d/$t.line
    ok "[ -s $d/$t.hclk ] && [ -s $d/$t.eth ] && [ -s $d/$t.line ]"
done
# led NAME FILE: the line (Linux GPIO number, hex) of that light
led() { node "led-$1" "$2" | sed -n 's/.*gpios = <0x02 \(0x[0-9a-f]*\) 0x01>;.*/\1/p'; }

# the DVF9919's line as its factory tree has it (issue #115): SPI1, the
# select on BGPIO10 (42), the reset on DGPIO25 (121), the TDM block at
# 0x05F00000; one part, so one select and one reset; none of the HT813's
# lines; switched on
ok "grep -q 'compatible = \"v90d,dvf9919-line\";' $d/19.line"
ok "grep -q 'reg = <0x5f00000 0x2000 0x5d00000 0x200>;' $d/19.line"
ok "grep -q 'cs-gpios = <0x02 0x2a 0x00>;' $d/19.line"
ok "grep -q 'reset-gpios = <0x02 0x79 0x00>;' $d/19.line"
ok "grep -q 'clocks = <' $d/19.line && grep -q 'interrupts = <0x3c>;' $d/19.line"
ok "! grep -q -e status -e relay-gpios -e fxo-reset-gpios $d/19.line"
# its lights: WAN EGPIO24, RJ45 EGPIO23, PHONE1 EGPIO25, PHONE2 EGPIO26
ok "[ \"\$(led wan $d/19.dts) \$(led rj45 $d/19.dts) \$(led phone1 $d/19.dts) \$(led phone2 $d/19.dts)\" = '0x98 0x97 0x99 0x9a' ]"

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
ok "grep -q 'compatible = \"v90d,ht802-line\";' $d/802.line && grep -q 'reg = <0x5f00000 0x2000 0x5e00000 0x100>;' $d/802.line"
ok "grep -q 'cs-gpios = <0x02 0x70 0x00 0x02 0x71 0x00>;' $d/802.line && ! grep -q clocks $d/802.line"
ok "[ \"\$(led wan $d/802.dts) \$(led rj45 $d/802.dts) \$(led phone1 $d/802.dts) \$(led phone2 $d/802.dts)\" = '0x98 0x99 0x9a 0x9b' ]"

rm -rf $d
echo "dvf9919 tree: $n checks, $fail failures"
[ $fail -eq 0 ]
