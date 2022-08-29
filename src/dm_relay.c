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
#include "dm_relay.h"

#include <amxm/amxm.h>
#include <amxd/amxd_transaction.h>

#define ME "relay"

static bool relay_configuration_changed(amxc_var_t* args);
static bool relay_open_firewall(amxd_object_t* obj);
static void relay_close_firewall(amxd_object_t* obj);
static void relay_add_extra_info(amxd_object_t* obj, amxc_var_t* data);

static dns_handlers_t relay_handlers = {
    .config_changed = relay_configuration_changed,
    .enable_changed = enable_changed,
    .get_template = forwarding_template,
    .open_firewall = relay_open_firewall,
    .close_firewall = relay_close_firewall,
    .add_extra_info = relay_add_extra_info,
};

amxd_object_t* forwarding_template(void) {
    return amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding.");
}

void _forwarding_added(UNUSED const char* const sig_name,
                       const amxc_var_t* const data,
                       UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    obj = amxd_object_get_instance(obj, NULL, GET_UINT32(data, "index"));

    common_new(obj, &relay_handlers);
}

void relay_start(void) {
    amxd_object_t* forwarding = forwarding_template();
    amxd_object_t* pp = amxd_object_get_parent(forwarding);

    pp->priv = &relay_handlers; // for DNS.Relay.Enable on-change event handler

    amxd_object_for_each(instance, it, forwarding) {
        amxd_object_t* obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        common_new(obj, &relay_handlers);
    }
}

void _lan_interfaces_changed(UNUSED const char* const sig_name,
                             const amxc_var_t* const data,
                             UNUSED void* const priv) {
    amxc_string_t str_to;
    amxc_string_t str_from;
    amxc_llist_t list_to;
    amxc_llist_t list_from;
    amxc_var_t* var = GETP_ARG(data, "parameters.LANInterfaces");

    amxc_string_init(&str_to, 0);
    amxc_string_init(&str_from, 0);
    amxc_llist_init(&list_to);
    amxc_llist_init(&list_from);
    amxc_string_set(&str_to, GET_CHAR(var, "to"));
    amxc_string_set(&str_from, GET_CHAR(var, "from"));
    amxc_string_split_to_llist(&str_to, &list_to, ',');
    amxc_string_split_to_llist(&str_from, &list_from, ',');

    amxc_llist_for_each(lit_from, &list_from) {
        const char* from = amxc_string_get(amxc_container_of(lit_from, amxc_string_t, it), 0);

        amxc_llist_for_each(lit_to, &list_to) {
            const char* to = amxc_string_get(amxc_container_of(lit_to, amxc_string_t, it), 0);
            if(strcmp(to, from) == 0) {
                amxc_llist_it_take(lit_to);
                amxc_string_list_it_free(lit_to);
                amxc_llist_it_take(lit_from);
                amxc_string_list_it_free(lit_from);
            }
        }
    }

    common_remove_firewall_interfaces(forwarding_template(), &list_from);
    common_add_firewall_interfaces(forwarding_template(), &list_to);

    amxc_string_clean(&str_to);
    amxc_string_clean(&str_from);
    amxc_llist_clean(&list_to, amxc_string_list_it_free);
    amxc_llist_clean(&list_from, amxc_string_list_it_free);
}

bool relay_configuration_changed(amxc_var_t* args) {
    bool rv = false;

    if(supports_failover()) {
        amxc_var_t ret;
        int result = -1;
        amxc_var_init(&ret);
        SAH_TRACEZ_INFO(ME, "Execute failover's reconfigure");
        result = amxm_execute_function("failover", "failover", "reconfigure", args, &ret);
        amxc_var_clean(&ret);
        rv = result == 0;
    } else {
        rv = configuration_changed(args);
    }

    return rv;
}

static bool _open_or_close_firewall(bool open) {
    amxd_object_t* obj = amxd_dm_findf(get_dm(), "DNS.Relay.");
    amxc_string_t str;
    amxc_llist_t list;
    const char* interfaces = object_da_string(obj, "LANInterfaces");
    bool rv = true;

    amxc_string_init(&str, 0);
    amxc_llist_init(&list);
    amxc_string_set(&str, interfaces);
    amxc_string_split_to_llist(&str, &list, ',');

    amxc_llist_for_each(lit, &list) {
        const char* interface = amxc_string_get(amxc_container_of(lit, amxc_string_t, it), 0);
        if(open) {
            rv &= open_firewall(interface);
        } else {
            close_firewall(interface);
        }
    }

    amxc_string_clean(&str);
    amxc_llist_clean(&list, amxc_string_list_it_free);
    return rv;
}

static bool relay_open_firewall(UNUSED amxd_object_t* obj) {
    return _open_or_close_firewall(true);
}

static void relay_close_firewall(UNUSED amxd_object_t* obj) {
    _open_or_close_firewall(false);
}

static void relay_add_extra_info(amxd_object_t* obj, amxc_var_t* data) {
    const char* tag = object_da_string(obj, "Tag");

    amxc_var_add_key(cstring_t, data, "tag", string_empty(tag) ? "" : tag);
}