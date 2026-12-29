#!/bin/sh
# The two device trees of the HT812, as built: against the HT802's on the
# DVF9919, on which they are based, and against each other.
#   tools/test_ht812_tree.sh DTC DVF9919.dtb HT812.dtb HT812-GMII.dtb
dtc=$1; d=$(mktemp -d); fail=0; n=0
ok() { n=$((n+1)); if ! eval "$1"; then echo "  FAIL: $1"; fail=$((fail+1)); fi; }
"$dtc" -q -I dtb -O dts -o $d/19 "$2" && "$dtc" -q -I dtb -O dts -o $d/rmii "$3" && "$dtc" -q -I dtb -O dts -o $d/gmii "$4" || { echo "dtc failed"; exit 1; }
# node NAME FILE: the first node of that name, braces and all
node() {
    awk -v n="$1" '!f && $1 == n && $2 == "{" { f = 1 }
        f { print; o += gsub(/{/, "{"); o -= gsub(/}/, "}"); if (!o) exit }' "$2"
}
led() { node "led-$1" "$2" | sed -n 's/.*gpios = <0x02 \(0x[0-9a-f]*\) 0x01>;.*/\1/p'; }
for t in rmii gmii; do
    f=$d/$t
    node ethernet@6e00000 $f > $f.eth
    # lights: PHONE1 EGPIO23, PHONE2 EGPIO24, WAN EGPIO25, RJ45 EGPIO26
    ok "[ \"\$(led phone1 $f) \$(led phone2 $f) \$(led wan $f) \$(led rj45 $f)\" = '0x97 0x98 0x99 0x9a' ]"
    ok "grep -q 'compatible = \"grandstream,ht812.*dspg,dvf9919.*dspg,dvf99\"' $f"
    ok "grep -q 'fixed-link {' $f.eth && grep -q full-duplex $f.eth && ! grep -q -e phy-handle -e 'mdio {' $f.eth"
    # the clocks and the line are the ones of the HT802 on the DVF9919
    for x in clock-hclk line@5f00000; do
        node $x $d/19 > $f.a; node $x $f > $f.b
        ok "[ -s $f.a ] && cmp -s $f.a $f.b"
    done
done
ok "grep -q 'phy-mode = \"rmii\";' $d/rmii.eth && grep -q 'speed = <0x64>;' $d/rmii.eth"
ok "grep -q 'phy-mode = \"gmii\";' $d/gmii.eth && grep -q 'speed = <0x3e8>;' $d/gmii.eth"
# nothing but the Ethernet differs between the two
ok "[ \$(diff $d/rmii $d/gmii | grep -c '^[<>]') -eq 4 ]"
rm -rf $d
echo "ht812 trees: $n checks, $fail failures"
[ $fail -eq 0 ]
