#!/bin/sh
# The settings and the VPN profile travel to the flash as one file
# (fw/confpack.sh): packed and split again they are what they were, and a
# packed file is still a settings file to a firmware that knows no profile.
#   tools/test_confpack.sh [SHELL]     (default sh; give "busybox sh" too)
SH=${1:-sh}; here=$(cd "$(dirname "$0")" && pwd); d=$(mktemp -d); fail=0; n=0
ok() { n=$((n+1)); if ! eval "$1"; then echo "  FAIL: $1"; fail=$((fail+1)); fi; }
run() { CONF=$d/conf VPN=$d/vpn $SH -c ". $here/../confpack.sh; $1"; }

printf '[line]\nnumber = 5551234\n# a comment\n\n[status]\nport = 80\n' > $d/conf.orig
printf 'client\r\nremote vpn.example 1194\n\n<ca>\n-----BEGIN CERTIFICATE-----\nab+/cd==\n</ca>\n#%%vpn odd line\n  indented\n' > $d/vpn.orig

# with a profile
cp $d/conf.orig $d/conf; cp $d/vpn.orig $d/vpn
run "conf_pack > $d/all"
ok "grep -q '^number = 5551234' $d/all"
ok "[ \$(grep -vc '^#' $d/all) -eq \$(grep -vc '^#' $d/conf.orig) ]"      # nothing but comments was added
rm $d/conf $d/vpn; cp $d/all $d/conf
run "conf_split"
ok "cmp -s $d/conf $d/conf.orig"
ok "cmp -s $d/vpn $d/vpn.orig"
ok "[ \$(stat -c %a $d/vpn) = 600 ]"
# packed again: the same file
run "conf_pack > $d/all2"; ok "cmp -s $d/all $d/all2"

# without one: the settings as they are, and no profile appears
cp $d/conf.orig $d/conf; rm -f $d/vpn
run "conf_pack > $d/all"
ok "cmp -s $d/all $d/conf.orig"
run "conf_split"
ok "cmp -s $d/conf $d/conf.orig"; ok "[ ! -e $d/vpn ]"
# an empty profile file counts as none
: > $d/vpn; run "conf_pack > $d/all"; ok "cmp -s $d/all $d/conf.orig"
# a profile that was there is gone after a split of settings without one
cp $d/vpn.orig $d/vpn; cp $d/conf.orig $d/conf; run "conf_split"; ok "[ ! -e $d/vpn ]"

# a full /tmp: said, so that half a file never goes to the flash
cp $d/conf.orig $d/conf; rm -f $d/vpn
ok "! run 'conf_pack > /dev/full' 2>/dev/null"
cp $d/vpn.orig $d/vpn; : > $d/conf
ok "! run 'conf_pack > /dev/full' 2>/dev/null"
cp $d/conf.orig $d/conf

# to the flash (conf_keep): when they changed, and only then. v90nv stands
# in for the program: conf-save FILE
mkdir $d/bin
printf '#!/bin/sh\n[ -e %s/broken ] && exit 1\ncp "$2" %s/flash; echo x >> %s/writes\n' $d $d $d > $d/bin/v90nv
chmod 755 $d/bin/v90nv; PATH=$d/bin:$PATH; : > $d/writes
keep() { run "conf_keep $1"; r=$?; }
writes() { wc -l < $d/writes | tr -d ' '; }
echo "the owner's own" > $d/flash; run "conf_pack > $d/conf.kept"
# as a start leaves it when this firmware did not understand the owner's
# settings and took the factory's: a restart leaves the owner's in flash
keep restart; ok "[ $r = 1 ]"; ok "[ $(writes) = 0 ]"; ok "grep -q own $d/flash"
# saved on the settings page
echo 'number = 5550000' >> $d/conf
keep new; ok "[ $r = 0 ]"; ok "[ $(writes) = 1 ]"
run "conf_pack > $d/all"; ok "cmp -s $d/flash $d/all"; ok "cmp -s $d/conf.kept $d/all"
ok "[ \$(stat -c %a $d/conf.kept) = 600 ]"
keep new; ok "[ $r = 1 ]"; ok "[ $(writes) = 1 ]"
# another profile, and a flash that will not take it: tried again next time
echo 'verb 3' >> $d/vpn; : > $d/broken
keep new; ok "[ $r = 2 ]"
rm $d/broken; keep restart; ok "[ $r = 0 ]"; ok "[ $(writes) = 2 ]"
ok "[ ! -e $d/conf.new ] && [ ! -e $d/conf.restart ]"

rm -rf $d
echo "test_confpack ($SH): $n checks, $fail failures"
[ $fail -eq 0 ]
