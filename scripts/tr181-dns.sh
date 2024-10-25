#!/bin/sh

. /usr/lib/amx/scripts/amx_init_functions.sh

name="tr181-dns"
datamodel_root="DNS"

case $1 in
    boot)
        process_boot ${name} -D
        ;;
    start)
        process_start ${name} -D
        ;;
    stop)
        process_stop ${name}
        ;;
    shutdown)
        process_shutdown ${name}
        ;;
    restart)
        $0 stop
        $0 start
        ;;
    debuginfo)
        process_debug_info ${datamodel_root}

        if [ -f /tmp/etc/unbound/unbound.conf ]; then
            printf "\ncat /tmp/etc/unbound/unbound.conf\n"
            cat /tmp/etc/unbound/unbound.conf
        fi
        if [ -f /etc/hosts ]; then
            printf "\ncat /etc/hosts\n";
            cat /etc/hosts;
        fi
        ;;
    *)
        echo "Usage : $0 [start|boot|stop|shutdown|debuginfo|restart]"
        ;;
esac
