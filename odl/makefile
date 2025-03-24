#
# This is the makefile building your odl files
#

-include ../makefile.inc

# Check if USER and GROUP should be overwritten to root
ifeq ($(strip $(CONFIG_FORCE_RUNNING_AS_ROOT)),y)
    CONFIG_SAH_AMX_TR181_DNS_RUN_AS_USER := root
    CONFIG_SAH_AMX_TR181_DNS_RUN_AS_GROUP := root
endif

# Set default values if CONFIG_SAH_AMX_TR181_DNS_RUN_AS_USER or CONFIG_SAH_AMX_TR181_DNS_RUN_AS_GROUP is empty
ifeq ($(strip $(CONFIG_SAH_AMX_TR181_DNS_RUN_AS_USER)),)
    CONFIG_SAH_AMX_TR181_DNS_RUN_AS_USER := "root"
endif

ifeq ($(strip $(CONFIG_SAH_AMX_TR181_DNS_RUN_AS_GROUP)),)
    CONFIG_SAH_AMX_TR181_DNS_RUN_AS_GROUP := "root"
endif

all:
	m4 -D USER_ID=$(CONFIG_SAH_AMX_TR181_DNS_RUN_AS_USER) -D GROUP_ID=$(CONFIG_SAH_AMX_TR181_DNS_RUN_AS_GROUP) tr181-dns_caps.odl.m4 > tr181-dns_caps.odl
clean:
	rm -rf tr181-dns_caps.odl

#
# All these targets must be run regardless of the presence of a file
# named after them.
#
.PHONY: all clean
