#!/bin/sh /etc/rc.common

. /usr/lib/amx/scripts/amx_procd_init_functions.sh

START=START_ORDER
STOP=STOP_ORDER
USE_PROCD=1

name="tr181-dns"
PROG="/usr/bin/tr181-dns"
datamodel_root="DNS"
PROG_OPTIONS=""

start_service() {
    register_service ${name} ${PROG} ${PROG_OPTIONS}
}

stop_service() {
    deregister_service ${name}
}

debuginfo() {
    process_debug_info ${datamodel_root}
    if [ -f /etc/unbound/unbound.conf ]; then
        printf "\ncat /etc/unbound/unbound.conf\n"
        cat /etc/unbound/unbound.conf
    fi
    for f in /etc/hosts /tmp/hosts/*; do
        printf "\ncat %s\n" "$f"
        cat "$f"
    done
}
