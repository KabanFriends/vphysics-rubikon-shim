#!/bin/sh
# usage: install.sh install SERVER_DIR RUBIKON_SO | uninstall SERVER_DIR | status SERVER_DIR
set -eu

TAG='\[rubikon-shim\] '
usage() { echo "usage: $0 install SERVER_DIR RUBIKON_SO | uninstall SERVER_DIR | status SERVER_DIR" >&2; exit 2; }
[ $# -ge 2 ] || usage
action=$1
server=$2
rubikon=${3:-}
[ "$action" != install ] || [ -n "$rubikon" ] || usage
here=$(dirname "$0")
bin=$server/bin/linux64
phys=$bin/vphysics_srv.so
module=$server/garrysmod/lua/bin/gmsv_wallbugfix_linux64.dll
autorun=$server/garrysmod/lua/autorun/server/rubikon_wallbugfix.lua

[ -f "$phys" ] || { echo "no $phys; is $server a GMod dev-branch server?" >&2; exit 1; }
is_shim() { grep -q "$TAG" "$phys"; }

# Replace by rename, so a running server keeps the file it has mapped.
put() {
    mkdir -p "$(dirname "$2")"
    cp "$1" "$2.tmp.$$"
    mv -f "$2.tmp.$$" "$2"
}

# Rubikon asks for TF2's library names; dev ships them with an _srv suffix.
link_tf2_names() {
    for lib in libtier0 libvstdlib; do
        [ -e "$bin/$lib.so" ] || ln -s "${lib}_srv.so" "$bin/$lib.so"
    done
}
unlink_tf2_names() {
    for lib in libtier0 libvstdlib; do
        [ "$(readlink "$bin/$lib.so" 2>/dev/null)" = "${lib}_srv.so" ] && rm "$bin/$lib.so"
    done
    return 0
}

case $action in
install)
    for f in "$here/build/vphysics_srv.so" "$here/build/gmsv_wallbugfix_linux64.dll" "$rubikon"; do
        [ -f "$f" ] || { echo "$f missing" >&2; exit 1; }
    done
    # Back up GMod's IVP library, never the shim or a raw Rubikon copy, so a
    # steamcmd update that replaced vphysics_srv.so refreshes the backup.
    if ! is_shim && ! cmp -s "$phys" "$rubikon"; then
        cp -p "$phys" "$bin/vphysics_srv_ivp.so"
    fi
    [ -f "$bin/vphysics_srv_ivp.so" ] || { echo "no IVP backup to restore later; aborting" >&2; exit 1; }
    put "$rubikon" "$bin/vphysics_rubikon.so"
    put "$here/build/vphysics_srv.so" "$phys"
    link_tf2_names
    put "$here/build/gmsv_wallbugfix_linux64.dll" "$module"
    put "$here/lua/rubikon_wallbugfix.lua" "$autorun"
    echo "installed Rubikon and wallbugfix; IVP saved as $bin/vphysics_srv_ivp.so"
    ;;
uninstall)
    if [ -f "$bin/vphysics_srv_ivp.so" ]; then
        put "$bin/vphysics_srv_ivp.so" "$phys"
        rm "$bin/vphysics_srv_ivp.so"
    fi
    rm -f "$bin/vphysics_rubikon.so" "$module" "$autorun"
    unlink_tf2_names
    echo "IVP active"
    ;;
status)
    if is_shim; then echo rubikon; elif [ -f "$bin/vphysics_rubikon.so" ] && cmp -s "$phys" "$bin/vphysics_rubikon.so"; then echo "rubikon (raw, no shim)"; else echo ivp; fi
    ;;
*) usage ;;
esac
