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
#include "netdevname.h"

#include <debug/sahtrace_macros.h>
#include <amxd/amxd_object_event.h>

#define ME "dns"

typedef struct {
    netmodel_query_t* netdevname_query;
    char* netdevname;
    uint32_t ref_count;
    amxc_htable_it_t it;
} interface_t;

static amxc_htable_t interfaces;

const char* get_netdevname(const char* tr181_interface) {
    amxc_htable_it_t* it = NULL;
    interface_t* interface = NULL;
    const char* netdevname = NULL;

    it = amxc_htable_get(&interfaces, tr181_interface);
    when_null_trace(it, exit, ERROR, "No query for %s", tr181_interface);

    interface = amxc_container_of(it, interface_t, it);
    netdevname = interface->netdevname;

exit:
    return netdevname;
}

static void netdevname_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    interface_t* interface = (interface_t*) priv;
    const char* netdevname = GET_CHAR(result, NULL);
    const char* tr181_interface = amxc_htable_it_get_key(&interface->it);
    amxc_var_t args;
    amxc_var_t* from = NULL;
    amxc_var_t* to = NULL;
    int compare = 0;
    int rv = -1;

    if(netdevname == NULL) {
        netdevname = "";
    }

    amxc_var_init(&args);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "tr181_interface", tr181_interface);
    from = amxc_var_add_key(cstring_t, &args, "from", interface->netdevname == NULL ? "" : interface->netdevname);
    to = amxc_var_add_key(cstring_t, &args, "to", netdevname);

    SAH_TRACEZ_INFO(ME, "NetDevName of %s changed: '%s' -> '%s'", tr181_interface, interface->netdevname, netdevname);

    FREE(interface->netdevname);
    interface->netdevname = strdup(netdevname); // must be done before amxd_object_send_signal otherwise the event handlers get the old value from get_netdevname

    rv = amxc_var_compare(from, to, &compare);
    when_false_trace(rv == 0, exit, ERROR, "Could not compare results");
    if(compare != 0) { // only create event when something changed
        amxd_object_send_signal(amxd_dm_get_root(get_dm()), "dns:netdevname-changed", &args, true);
    }

exit:
    amxc_var_clean(&args);
}

static void interface_clean(interface_t** interface) {
    when_null(interface, exit);
    when_null(*interface, exit);

    amxc_htable_it_clean(&(*interface)->it, NULL);
    netmodel_closeQuery((*interface)->netdevname_query);
    FREE((*interface)->netdevname);
    FREE(*interface);

exit:
    return;
}

bool query_netdevname(const char* tr181_interface, const char** netdevname) {
    amxc_htable_it_t* it = NULL;
    interface_t* interface = NULL;
    bool rv = false;

    it = amxc_htable_get(&interfaces, tr181_interface);
    if(it != NULL) {
        interface = amxc_htable_it_get_data(it, interface_t, it);
        if(netdevname != NULL) {
            *netdevname = interface->netdevname;
        }
    } else {
        interface = (interface_t*) calloc(1, sizeof(interface_t));
        amxc_htable_it_init(&interface->it);
        amxc_htable_insert(&interfaces, tr181_interface, &interface->it);
        if(netdevname != NULL) {
            *netdevname = NULL;
        }
        interface->netdevname_query = netmodel_openQuery_getFirstParameter(tr181_interface, "DNS", "NetDevName", "netdev-up", netmodel_traverse_down, netdevname_cb, interface);
        if(interface->netdevname_query == NULL) {
            SAH_TRACEZ_ERROR(ME, "Failed to open netdevname query for '%s'", tr181_interface);
            interface_clean(&interface);
            goto exit;
        }
        SAH_TRACEZ_INFO(ME, "Opened netdevname query for '%s'", tr181_interface);
    }
    interface->ref_count++;

    rv = true;

exit:
    return rv;
}

void close_query_netdevname(const char* tr181_interface) {
    amxc_htable_it_t* it = NULL;
    interface_t* interface = NULL;

    it = amxc_htable_get(&interfaces, tr181_interface);
    when_null_trace(it, exit, INFO, "Query not found for interface '%s'", tr181_interface);

    interface = amxc_htable_it_get_data(it, interface_t, it);
    interface->ref_count--;

    if(interface->ref_count == 0) {
        interface_clean(&interface);
    }

exit:
    return;
}

static void interfaces_it_clean(UNUSED const char* key, UNUSED amxc_htable_it_t* it) {
    interface_t* interface = amxc_container_of(it, interface_t, it);
    interface_clean(&interface);
}

void clean_netdevname(void) {
    amxc_htable_clean(&interfaces, interfaces_it_clean);
}

void initialize_netdevname(void) {
    amxc_htable_init(&interfaces, 5);
}