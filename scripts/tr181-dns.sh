#!/bin/sh
[ -f /etc/environment ] && source /etc/environment
ulimit -c ${ULIMIT_CONFIGURATION:-0}
name="tr181-dns"

case $1 in
    start|boot)
	${name} -D
        ;;
    stop|shutdown)
        if [ -f /var/run/${name}.pid ]; then
            kill "$(cat /var/run/${name}.pid)"
        else
            killall ${name}
        fi
        ;;
    debuginfo)
        ba-cli "ubus-protected; pcb-protected; DNS.?"
        if [ -f /etc/unbound/unbound.conf ]; then
            printf "\ncat /etc/unbound/unbound.conf\n"
            cat /etc/unbound/unbound.conf
        fi
        printf "\nuci show dhcp\n"
        uci show dhcp
        for f in /var/etc/dnsmasq* /tmp/hosts/*; do
            printf "\ncat %s\n" "$f"
            cat "$f"
        done
        ;;
    restart)
        $0 stop
        $0 start
        ;;
    *)
        echo "Usage : $0 [start|boot|stop|shutdown|debuginfo|restart]"
        ;;
esac
