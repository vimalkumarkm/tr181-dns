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
#include "netdevname.h"
#include "dhcpoption.h"

#include <amxm/amxm.h>
#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>

#define ME "relay"

static bool relay_enable(amxd_object_t* obj);
static void relay_disable(amxd_object_t* obj);

static dns_handlers_t relay_handlers = {
    .enable = relay_enable,
    .disable = relay_disable,
    .enable_changed = enable_changed,
    .get_template = forwarding_template,
    .take_dnsserver_from_pool = take_dnsserver_from_relay_pool,
    .push_dnsserver_to_pool = push_dnsserver_to_relay_pool,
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
    bool debug_is_enabled = amxd_object_get_value(bool, pp, "Debug", NULL);

    if(debug_is_enabled) {
        set_debug(true);
    }

    pp->priv = &relay_handlers; // for DNS.Relay.Enable on-change event handler

    amxd_object_for_each(instance, it, forwarding) {
        amxd_object_t* obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        common_new(obj, &relay_handlers);
    }
}

static void set_status_error(amxd_object_t* obj) {
    amxd_trans_t trans;
    amxd_status_t trans_rv = amxd_status_unknown_error;

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_select_object(&trans, obj);
    amxd_trans_set_value(cstring_t, &trans, "Status", "Error");
    trans_rv = amxd_trans_apply(&trans, get_dm());
    amxd_trans_clean(&trans);
    if(trans_rv != amxd_status_ok) {
        SAH_TRACEZ_ERROR(ME, "Transaction failed: %d", trans_rv);
    }
}

static bool relay_enable(amxd_object_t* obj) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t params;
    amxd_status_t status = amxd_status_unknown_error;
    const char* server = NULL;
    const char* tag = NULL;
    const char* netdevname = "";
    const char* tr181_interface = NULL;
    int amxm_rv = -1;
    bool rv = false;

    amxc_var_init(&params);
    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    status = amxd_object_get_params(obj, &params, amxd_dm_access_protected);
    when_false_trace(status == amxd_status_ok, exit, ERROR, "Failed to access parameters: %d", status);

    tr181_interface = GET_CHAR(&params, "Interface");
    if(!string_empty(tr181_interface)) {
        netdevname = get_netdevname(tr181_interface);
        when_str_empty_trace(netdevname, exit, INFO, "Wait for netdevname");
    }

    server = GET_CHAR(&params, "DNSServer");
    when_str_empty_trace(server, exit, INFO, "Wait for DNSServer");

    amxc_var_add_key(cstring_t, &args, "name", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));
    amxc_var_add_key(cstring_t, &args, "server", server);
    amxc_var_add_key(cstring_t, &args, "interface", netdevname);
    tag = GET_CHAR(&params, "Tag");
    amxc_var_add_key(cstring_t, &args, "tag", string_empty(tag) ? "" : tag);
    amxc_var_add_key(bool, &args, "enable", GET_BOOL(&params, "Enable"));

    amxm_rv = add_server(&args, &ret, true);
    if(amxm_rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to add server '%s'", server);
        set_status_error(obj);
        goto exit;
    }

    rv = true;

exit:
    amxc_var_clean(&params);
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return rv;
}

static void relay_disable(amxd_object_t* obj) {
    amxc_var_t args;
    amxc_var_t ret;
    bool rv = false;
    const char* name = amxd_object_get_name(obj, AMXD_OBJECT_NAMED);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    amxc_var_add_key(cstring_t, &args, "name", name);

    rv = remove_server(&args, &ret, true);
    if(rv != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to disable '%s'", name);
        set_status_error(obj);
    }

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return;
}

void _debug_changed(UNUSED const char* const sig_name,
                    const amxc_var_t* const data,
                    UNUSED void* const priv) {
    bool debug = GETP_BOOL(data, "parameters.Debug.to");
    set_debug(debug);
}