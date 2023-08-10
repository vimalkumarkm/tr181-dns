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
#include "dhcpoption.h"

#include <debug/sahtrace_macros.h>
#include <amxd/amxd_object_event.h>

#define ME "dns"

#define RA_RECURSIVE_DNS_SERVER 25
#define DHCP_DOMAIN_SERVER 6
#define DNS_DHCPv6_OPTION_DNS_SERVERS 23

typedef struct {
    netmodel_query_t* query;
    amxc_var_t result;
    amxc_llist_t client_pool;
    amxc_llist_t relay_pool;
    char* type;
    char* tr181_interface;
    uint32_t ref_count;
    amxc_htable_it_t it;
} interface_t;

static amxc_htable_t interfaces;

static const char* get_key(amxc_string_t* buf, const char* tr181_interface, const char* type) {
    amxc_string_init(buf, 0);
    amxc_string_setf(buf, "%s#%s", tr181_interface, type);
    return amxc_string_get(buf, 0);
}

static void reset_dnsserver_pool(interface_t* interface) {
    amxc_string_t buf;

    amxc_llist_clean(&interface->client_pool, amxc_string_list_it_free);
    amxc_llist_clean(&interface->relay_pool, amxc_string_list_it_free);

    amxc_string_init(&buf, 128);
    amxc_string_setf(&buf, "%s", GET_CHAR(&interface->result, NULL));
    amxc_string_split_to_llist(&buf, &interface->client_pool, ',');
    amxc_string_split_to_llist(&buf, &interface->relay_pool, ',');
    amxc_string_clean(&buf);
}

static char* take_dnsserver_from_pool(const char* tr181_interface, const char* type, bool client) {
    interface_t* interface = NULL;
    amxc_htable_it_t* interface_it = NULL;
    amxc_llist_t* pool = NULL;
    amxc_llist_it_t* pool_it = NULL;
    amxc_string_t* pool_buf = NULL;
    amxc_string_t key_buf;
    const char* key = NULL;
    char* dnsserver = NULL;

    key = get_key(&key_buf, tr181_interface, type);

    interface_it = amxc_htable_get(&interfaces, key);
    when_null_trace(interface_it, exit, ERROR, "No query for %s", key);

    interface = amxc_htable_it_get_data(interface_it, interface_t, it);
    pool = client ? &interface->client_pool : &interface->relay_pool;

    pool_it = amxc_llist_take_first(pool);
    when_null_trace(pool_it, exit, INFO, "%s pool for %s is empty", client ? "Client" : "Server", key);

    pool_buf = amxc_llist_it_get_data(pool_it, amxc_string_t, it);
    dnsserver = amxc_string_take_buffer(pool_buf);
    amxc_llist_it_clean(pool_it, amxc_string_list_it_free);

exit:
    amxc_string_clean(&key_buf);
    return dnsserver;
}

char* take_dnsserver_from_client_pool(const char* tr181_interface, const char* type) {
    return take_dnsserver_from_pool(tr181_interface, type, true);
}

char* take_dnsserver_from_relay_pool(const char* tr181_interface, const char* type) {
    return take_dnsserver_from_pool(tr181_interface, type, false);
}

char* take_dnsserver_from_fwzone_pool(const char* tr181_interface, const char* type) {
    interface_t* interface = NULL;
    amxc_htable_it_t* interface_it = NULL;
    amxc_string_t key_buf;
    const char* key = NULL;
    char* dnsserver = NULL;

    key = get_key(&key_buf, tr181_interface, type);

    interface_it = amxc_htable_get(&interfaces, key);
    when_null_trace(interface_it, exit, ERROR, "No query for %s", key);
    interface = amxc_htable_it_get_data(interface_it, interface_t, it);
    if(GET_CHAR(&interface->result, NULL) != NULL) {
        dnsserver = strdup(GET_CHAR(&interface->result, NULL));
    }
exit:
    amxc_string_clean(&key_buf);
    return dnsserver;
}

static void query_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    interface_t* interface = (interface_t*) priv;
    amxc_var_t args;
    amxc_var_t* servers = NULL;
    amxc_var_t* from = NULL;
    amxc_var_t* to = NULL;
    amxc_var_t result_csv;

    amxc_var_init(&args);
    amxc_var_init(&result_csv);
    servers = GET_ARG(result, "Servers"); // In case of RouterAdvertisement
    if(servers != NULL) {
        result = servers;
    }
    amxc_var_convert(&result_csv, result, AMXC_VAR_ID_CSV_STRING);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "tr181_interface", interface->tr181_interface);
    amxc_var_add_key(cstring_t, &args, "type", interface->type);
    from = amxc_var_add_key(cstring_t, &args, "from", GET_CHAR(&interface->result, NULL) == NULL ? "" : GET_CHAR(&interface->result, NULL));
    to = amxc_var_add_key(cstring_t, &args, "to", GET_CHAR(&result_csv, NULL) == NULL ? "" : GET_CHAR(&result_csv, NULL));

    SAH_TRACEZ_INFO(ME, "DHCPOption/DNSServers of %s changed (type=%s): '%s' -> '%s'", interface->tr181_interface, interface->type, GET_CHAR(from, NULL), GET_CHAR(to, NULL));

    when_false_trace(strcmp(GET_CHAR(from, NULL), GET_CHAR(to, NULL)) != 0, exit, INFO, "Nothing changed");

    amxc_var_move(&interface->result, &result_csv);
    reset_dnsserver_pool(interface);
    amxd_object_send_signal(amxd_dm_get_root(get_dm()), "dns:dnsservers-changed", &args, true);

exit:
    amxc_var_clean(&result_csv);
    amxc_var_clean(&args);
}

static void interface_clean(interface_t** interface) {
    amxc_htable_it_clean(&(*interface)->it, NULL);
    netmodel_closeQuery((*interface)->query);
    FREE((*interface)->type);
    FREE((*interface)->tr181_interface);
    amxc_var_clean(&(*interface)->result);
    amxc_llist_clean(&(*interface)->client_pool, amxc_string_list_it_free);
    amxc_llist_clean(&(*interface)->relay_pool, amxc_string_list_it_free);
    FREE(*interface);
}

bool query_dnsservers(const char* tr181_interface, const char* type) {
    amxc_htable_it_t* it = NULL;
    interface_t* interface = NULL;
    bool rv = false;
    amxc_string_t buf;
    const char* key = NULL;

    key = get_key(&buf, tr181_interface, type);

    it = amxc_htable_get(&interfaces, key);
    if(it != NULL) {
        interface = amxc_container_of(it, interface_t, it);
    } else {
        interface = (interface_t*) calloc(1, sizeof(interface_t));
        when_null(interface, exit);
        interface->tr181_interface = strdup(tr181_interface);
        interface->type = strdup(type);
        amxc_llist_init(&interface->client_pool);
        amxc_llist_init(&interface->relay_pool);
        amxc_htable_it_init(&interface->it);
        if(amxc_htable_insert(&interfaces, key, &interface->it) != 0) {
            SAH_TRACEZ_ERROR(ME, "Unable to instert interface struct");
            interface_clean(&interface);
            goto exit;
        }

        switch(to_type(type)) {
        case DNS_DHCPv4:
            interface->query = netmodel_openQuery_getDHCPOption(tr181_interface, "DNS", "req", DHCP_DOMAIN_SERVER, netmodel_traverse_down, query_cb, interface);
            break;
        case DNS_DHCPv6:
            interface->query = netmodel_openQuery_getDHCPOption(tr181_interface, "DNS", "req6", DNS_DHCPv6_OPTION_DNS_SERVERS, netmodel_traverse_down, query_cb, interface);
            break;
        case DNS_RA:
            interface->query = netmodel_openQuery_getDHCPOption(tr181_interface, "DNS", "ra", RA_RECURSIVE_DNS_SERVER, netmodel_traverse_down, query_cb, interface);
            break;
        case DNS_IPCP:
            interface->query = netmodel_openQuery_getFirstParameter(tr181_interface, "DNS", "DNSServers", "ppp-up", netmodel_traverse_down, query_cb, interface);
            break;
        default:
            SAH_TRACEZ_WARNING(ME, "Type[%s] is not supported", type);
        }
        if(interface->query == NULL) {
            SAH_TRACEZ_ERROR(ME, "Failed to open query for '%s'", key);
            interface_clean(&interface);
            goto exit;
        }
        SAH_TRACEZ_INFO(ME, "Opened query for '%s'", key);
    }
    interface->ref_count++;

    rv = true;

exit:
    amxc_string_clean(&buf);
    return rv;
}

void close_query_dnsservers(const char* tr181_interface, const char* type) {
    amxc_htable_it_t* it = NULL;
    interface_t* interface = NULL;
    amxc_string_t buf;
    const char* key = NULL;

    key = get_key(&buf, tr181_interface, type);

    it = amxc_htable_get(&interfaces, key);
    when_null_trace(it, exit, INFO, "Query not found for interface '%s' type '%s'", tr181_interface, type);

    interface = amxc_htable_it_get_data(it, interface_t, it);
    interface->ref_count--;

    if(interface->ref_count == 0) {
        interface_clean(&interface);
    }
exit:
    amxc_string_clean(&buf);
}

static void push_dnsserver_to_pool(const char* tr181_interface, const char* type, bool client, const char* dnsserver) {
    interface_t* interface = NULL;
    amxc_htable_it_t* interface_it = NULL;
    amxc_llist_t* pool = NULL;
    amxc_string_t key_buf;
    amxc_string_t* pool_buf = NULL;
    const char* key = NULL;

    amxc_string_new(&pool_buf, 0);

    key = get_key(&key_buf, tr181_interface, type);

    interface_it = amxc_htable_get(&interfaces, key);
    when_null_trace(interface_it, exit, ERROR, "No query for %s", key);

    interface = amxc_htable_it_get_data(interface_it, interface_t, it);
    pool = client ? &interface->client_pool : &interface->relay_pool;

    amxc_string_set(pool_buf, dnsserver);
    amxc_llist_prepend(pool, &pool_buf->it);
    pool_buf = NULL; // don't delete it now

exit:
    amxc_string_clean(&key_buf);
    amxc_string_delete(&pool_buf);
}

void push_dnsserver_to_client_pool(const char* tr181_interface, const char* type, const char* dnsserver) {
    push_dnsserver_to_pool(tr181_interface, type, true, dnsserver);
}

void push_dnsserver_to_relay_pool(const char* tr181_interface, const char* type, const char* dnsserver) {
    push_dnsserver_to_pool(tr181_interface, type, false, dnsserver);
}

static void interfaces_it_clean(UNUSED const char* key, UNUSED amxc_htable_it_t* it) {
    interface_t* interface = amxc_container_of(it, interface_t, it);
    interface_clean(&interface);
}

void clean_dhcpoption(void) {
    amxc_htable_clean(&interfaces, interfaces_it_clean);
}

void initialize_dhcpoption(void) {
    amxc_htable_init(&interfaces, 3);
}