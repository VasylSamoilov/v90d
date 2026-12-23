# Sourced by rcS (and by tools/test_confpack.sh). The flash keeps one file
# for the box: the settings ($CONF) and, when the owner has given one on the
# Dreamcast page, the VPN profile ($VPN). The profile rides behind the
# settings, every line of it after "#%vpn ": to a settings reader those are
# comments, so the file is still a settings file.

# the file for the flash, on standard output; not 0 when it could not all be
# written (/tmp full)
conf_pack() {
    cat "$CONF" || return 1
    [ ! -s "$VPN" ] || sed 's/^/#%vpn /' "$VPN"
}

# What $CONF and $VPN hold now goes to the flash, unless it is what was taken
# from there or put there last ($CONF.kept). That holds the factory settings
# when this firmware did not understand the owner's: those stay in flash
# until somebody saves on the settings page. $1 names the caller's own copy,
# since two may be at it at once; the flash has one writer at a time.
# 0 = in flash now, 1 = nothing to write, 2 = not kept.
conf_keep() {
    if ! (umask 077; conf_pack > "$CONF.$1"); then rm -f "$CONF.$1"; return 2; fi
    if cmp -s "$CONF.$1" "$CONF.kept"; then rm -f "$CONF.$1"; return 1; fi
    if ! flock "$CONF.lock" v90nv conf-save "$CONF.$1"; then rm -f "$CONF.$1"; return 2; fi
    mv "$CONF.$1" "$CONF.kept"
}

# $CONF holds such a file: take the profile out of it into $VPN (or remove
# $VPN when it carries none)
conf_split() {
    if grep -q '^#%vpn ' "$CONF"; then
        ( umask 077; sed -n 's/^#%vpn //p' "$CONF" > "$VPN" )
        grep -v '^#%vpn ' "$CONF" > "$CONF.split"
        cat "$CONF.split" > "$CONF"
        rm -f "$CONF.split"
    else
        rm -f "$VPN"
    fi
}
