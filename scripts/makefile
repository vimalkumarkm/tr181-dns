all:
	m4 -D START_ORDER=$(CONFIG_SAH_AMX_TR181_DNS_ORDER) -D STOP_ORDER=$(CONFIG_SAH_AMX_TR181_DNS_ORDER) tr181-dns.sh.m4 > tr181-dns.sh

clean:
	rm -rf tr181-dns.sh

#
# All these targets must be run regardless of the presence of a file
# named after them.
#
.PHONY: all clean

