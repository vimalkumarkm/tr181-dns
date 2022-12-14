/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2022 SoftAtHome
**
** Redistribution and use in source and binary forms, with or
** without modification, are permitted provided that the following
** conditions are met:
**
** 1. Redistributions of source code must retain the above copyright
** notice, this list of conditions and the following disclaimer.
**
** 2. Redistributions in binary form must reproduce the above
** copyright notice, this list of conditions and the following
** disclaimer in the documentation and/or other materials provided
** with the distribution.
**
** Subject to the terms and conditions of this license, each
** copyright holder and contributor hereby grants to those receiving
** rights under this license a perpetual, worldwide, non-exclusive,
** no-charge, royalty-free, irrevocable (except for failure to
** satisfy the conditions of this license) patent license to make,
** have made, use, offer to sell, sell, import, and otherwise
** transfer this software, where such license applies only to those
** patent claims, already acquired or hereafter acquired, licensable
** by such copyright holder or contributor that are necessarily
** infringed by:
**
** (a) their Contribution(s) (the licensed copyrights of copyright
** holders and non-copyrightable additions of contributors, in
** source or binary form) alone; or
**
** (b) combination of their Contribution(s) with the work of
** authorship to which such Contribution(s) was added by such
** copyright holder or contributor, if, at the time the Contribution
** is added, such addition causes such combination to be necessarily
** infringed. The patent license shall not apply to any other
** combinations which include the Contribution.
**
** Except as expressly stated above, no rights or licenses from any
** copyright holder or contributor is granted under this license,
** whether expressly, by implication, estoppel or otherwise.
**
** DISCLAIMER
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND
** CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
** INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
** MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
** DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR
** CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
** SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
** LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
** USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
** AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
** LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
** ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
** POSSIBILITY OF SUCH DAMAGE.
**
****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tr181-dns.h"
#include "dm_common.h"
#include "dm_relay.h"
#include "dnsoptions.h"

#include <debug/sahtrace_macros.h>

#define ME "dns"

#define DNS_RA_RECURSIVE_DNS_SERVER_OPTION 25
#define DNS_DHCP_DOMAIN_SERVER_OPTION 6
#define DNS_DHCPv6_OPTION_DNS_SERVERS 23

typedef struct {
    amxc_var_t dns_servers;
    amxc_var_t* next;
    const char* name;
} iterator_t;

struct dns_option {
    netmodel_query_t* query;
    dns_type_t type;
    char* intf;
    int ref_count;
    iterator_t* iter;
    amxc_htable_it_t it;
};

static amxc_htable_t dns_options;
static amxd_object_t* forwarding = NULL;

static bool equals(iterator_t* iter, const amxc_var_t* dns_servers) {
    int result = 1;
    bool eq = false;

    if((amxc_var_compare(&iter->dns_servers, dns_servers, &result) == 0) &&
       (result == 0)) {
        eq = true;
    }

    return eq;
}

static void first(iterator_t* iter) {
    iter->next = amxc_var_get_first(&iter->dns_servers);
}

static const char* name(iterator_t* iter) {
    return iter != NULL ? iter->name : "";
}

static const char* next(iterator_t* iter) {
    const char* tmp = NULL;
    const char* address = NULL;

    if(iter->next != NULL) {
        tmp = amxc_var_constcast(cstring_t, iter->next);
        iter->next = amxc_var_get_next(iter->next);
    }

    address = (tmp != NULL) ? tmp : "";

    SAH_TRACEZ_INFO(ME, "Iterator[%s] returns DNSServer[%s]", name(iter), address);

    return address;
}

const char* dnsoption_next(dns_option_t* opt) {
    return next(opt->iter);
}

static void move(iterator_t* iter, amxc_var_t* dns_servers) {
    amxc_var_move(&iter->dns_servers, dns_servers);
    first(iter);
}

static iterator_t* new_iterator(amxc_var_t* dns_servers) {
    iterator_t* iter = NULL;
    iter = calloc(1, sizeof(*iter));
    iter->name = "unknown";
    amxc_var_init(&iter->dns_servers);
    if(dns_servers != NULL) {
        move(iter, dns_servers);
    }
    return iter;
}

static void free_iterator(iterator_t** iter) {
    amxc_var_clean(&(*iter)->dns_servers);
    free(*iter);
    *iter = NULL;
}

static dns_option_t* dnsoption_new(const char* intf, const char* type) {
    dns_option_t* opt = NULL;
    iterator_t* iter = NULL;
    char* intf_dup = NULL;

    intf_dup = strdup(intf);
    when_null(intf_dup, exit);

    iter = new_iterator(NULL);
    when_null(iter, exit);

    opt = calloc(1, sizeof(dns_option_t));
    when_null(opt, exit);

    opt->type = to_type(type);
    opt->intf = intf_dup;
    intf_dup = NULL;
    opt->iter = iter;
    iter = NULL;
exit:
    free(intf_dup);
    free(iter);
    return opt;
}

static void dnsoption_free(UNUSED const char* key, amxc_htable_it_t* it) {
    dns_option_t* opt = amxc_htable_it_get_data(it, dns_option_t, it);

    free_iterator(&opt->iter);
    netmodel_closeQuery(opt->query);
    free(opt->intf);
    free(opt);
}

static dns_option_t* dnsoption_find_or_create(const char* intf, const char* type) {
    dns_option_t* opt = NULL;
    amxc_htable_it_t* hit = NULL;
    amxc_string_t str;
    const char* key = NULL;

    amxc_string_init(&str, 0);
    amxc_string_setf(&str, "%s#%s", intf, type);
    key = amxc_string_get(&str, 0);

    hit = amxc_htable_get(&dns_options, key);
    if(hit != NULL) {
        opt = amxc_htable_it_get_data(hit, dns_option_t, it);
    } else {
        opt = dnsoption_new(intf, type);
        when_null_trace(opt, exit, ERROR, "Failed to create dns option");
        amxc_htable_insert(&dns_options, key, &opt->it);
        opt->iter->name = amxc_htable_it_get_key(&opt->it); // for debugging
    }

exit:
    amxc_string_clean(&str);
    return opt;
}

static void dhcp_options_query_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    dns_option_t* opt = (dns_option_t*) priv;
    iterator_t* iter = opt->iter;
    amxc_var_t copy;

    amxc_var_init(&copy);

    when_true(equals(iter, result), exit);

    SAH_TRACEZ_INFO(ME, "Query result update");
    amxc_var_copy(&copy, result);
    move(iter, &copy);

    dnsoption_update(opt);
exit:
    amxc_var_clean(&copy);
}

static void dns_servers_query_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    dns_option_t* opt = (dns_option_t*) priv;
    iterator_t* iter = opt->iter;
    amxc_string_t dnsservers;
    amxc_var_t var;

    amxc_var_init(&var);
    amxc_string_init(&dnsservers, 0);

    amxc_string_set(&dnsservers, GET_CHAR(result, NULL));
    amxc_string_csv_to_var(&dnsservers, &var, NULL);

    when_true(equals(iter, &var), exit);

    SAH_TRACEZ_INFO(ME, "Query result update");

    move(iter, &var);

    dnsoption_update(opt);
exit:
    amxc_string_clean(&dnsservers);
    amxc_var_clean(&var);
    return;
}

static inline netmodel_query_t* open_query(const char* intf, const char* type, uint16_t tag, void* priv) {
    return netmodel_openQuery_getDHCPOption(intf, "DNS", type, tag, netmodel_traverse_down, dhcp_options_query_cb, priv);
}

dns_option_t* dnsoption_open(amxd_object_t* forwarding_instance) {
    dns_option_t* opt = NULL;
    const char* type = object_da_string(forwarding_instance, "Type");
    const char* intf = object_da_string(forwarding_instance, "Interface");

    when_str_empty_trace(type, exit, INFO, "missing type");

    opt = dnsoption_find_or_create(intf, type);
    when_null_trace(opt, exit, ERROR, "Could not create dns option intf[%s] type[%s]", intf, type);

    if(opt->ref_count == 0) {
        switch(opt->type) {
        case DNS_DHCPv4:
            opt->query = open_query(intf, "req", DNS_DHCP_DOMAIN_SERVER_OPTION, opt);
            break;
        case DNS_DHCPv6:
            opt->query = open_query(intf, "req6", DNS_DHCPv6_OPTION_DNS_SERVERS, opt);
            break;
        case DNS_RA:
            opt->query = open_query(intf, "ra", DNS_RA_RECURSIVE_DNS_SERVER_OPTION, opt);
            break;
        case DNS_IPCP:
            opt->query = netmodel_openQuery_getFirstParameter(intf, "DNS", "DNSServers", "ppp-up", netmodel_traverse_down, dns_servers_query_cb, opt);
            break;
        default:
            SAH_TRACEZ_WARNING(ME, "Type[%s] is not supported", type);
            goto exit;
        }
        when_null_trace(opt->query, exit, ERROR, "Failed to open query for intf[%s] type[%s]", intf, type);
    }

    opt->ref_count++;

exit:
    return opt;
}

void dnsoption_close(dns_option_t** opt) {
    dns_option_t* tmp = NULL;

    when_null(*opt, exit);

    tmp = *opt;
    *opt = NULL;

    tmp->ref_count--;

    when_true(tmp->ref_count > 0, exit);

    SAH_TRACEZ_INFO(ME, "Iterator[%s] is removed", name(tmp->iter));
    amxc_htable_it_clean(&tmp->it, dnsoption_free);
exit:
    return;
}

bool dnsoption_init(void) {
    bool rv = false;
    amxc_htable_init(&dns_options, 0);
    forwarding = forwarding_template();
    when_null_trace(forwarding, exit, ERROR, "Failed to get template");
    rv = true;
exit:
    return rv;
}

void dnsoption_cleanup(void) {
    forwarding = NULL;
}