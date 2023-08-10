/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2023 SoftAtHome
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

#include <stdlib.h>
#include "dm_common.h"
#include "netdevname.h"
#include "dhcpoption.h"
#include "dm_fwzone.h"
#include <amxd/amxd_transaction.h>
#include <amxc/amxc_llist.h>
#include <debug/sahtrace_macros.h>

#define ME "fwzone"

static bool fwzone_enable(amxd_object_t* obj);
static void fwzone_disable(amxd_object_t* obj);
static bool fwzone_dns_enable_changed (bool is_enabled);
static void push_dnsserver_to_fwzone_pool(const char* tr181_interface, const char* type, const char* dnsserver);

static dns_handlers_t forwarding_handlers = {
    .enable = fwzone_enable,
    .disable = fwzone_disable,
    .enable_changed = fwzone_dns_enable_changed,
    .take_dnsserver_from_pool = take_dnsserver_from_fwzone_pool,
    .push_dnsserver_to_pool = push_dnsserver_to_fwzone_pool,
};

static amxd_object_t* fwzone_template(void) {
    return amxd_dm_findf(get_dm(), "DNS.%sForwardZone.", get_prefix());
}

static bool fwzone_dns_enable_changed(UNUSED bool is_enabled) {
    SAH_TRACEZ_WARNING(ME, "Not implemented");
    return true;
}

static void push_dnsserver_to_fwzone_pool(UNUSED const char* tr181_interface, UNUSED const char* type, UNUSED const char* dnsserver) {
    SAH_TRACEZ_WARNING(ME, "Not implemented");
}

static void fwzone_update_forwarding(amxd_object_t* parent_fwzone, const char* forwarding_name, const amxc_var_t* servers) {
    const char* list_servers = NULL;
    amxc_var_t* current_list = NULL;
    amxc_var_t* map_forwardings = NULL;

    when_null(parent_fwzone, exit);
    when_null(forwarding_name, exit);
    when_null(servers, exit);

    map_forwardings = (amxc_var_t*) parent_fwzone->priv;
    list_servers = GET_CHAR(servers, NULL);
    current_list = GET_ARG(map_forwardings, forwarding_name);
    if(current_list == NULL) {
        amxc_var_add_key(cstring_t, map_forwardings, forwarding_name, list_servers);
    } else {
        amxc_var_set(cstring_t, current_list, list_servers);
    }
exit:
    return;
}

static bool fwzone_get_forwarding(amxd_object_t* parent_fwzone, const char* forwarding_name, amxc_var_t* dest) {
    amxc_var_t* current_list = NULL;
    amxc_var_t* map_forwardings = NULL;
    bool rv = false;

    when_null(parent_fwzone, exit);
    when_null(forwarding_name, exit);
    when_null(dest, exit);

    map_forwardings = (amxc_var_t*) parent_fwzone->priv;
    current_list = GET_ARG(map_forwardings, forwarding_name);
    when_null(current_list, exit);
    rv = (amxc_var_copy(dest, current_list) == 0);
exit:
    return rv;
}

static int fwzone_add_servers(const amxc_var_t* server_list, const char* zone_name, const char* netdevname) {
    amxc_var_t args;
    amxc_var_t ret;
    int rv = 1;

    amxc_var_init(&ret);
    amxc_var_init(&args);

    when_null(server_list, exit);
    when_str_empty(zone_name, exit);

    amxc_var_for_each(server_ip, server_list) {
        amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
        amxc_var_add_key(cstring_t, &args, "server", GET_CHAR(server_ip, NULL));
        amxc_var_add_key(cstring_t, &args, "interface", netdevname);
        amxc_var_add_key(bool, &args, "enable", true);
        amxc_var_add_key(cstring_t, &args, "zone_name", zone_name);
        amxc_var_add_key(cstring_t, &args, "name", GET_CHAR(server_ip, NULL));
        amxc_var_dump(&args, 1);
        rv &= add_server(&args, &ret, false);
        amxc_var_clean(&args);
    }
exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return rv;
}

static bool fwzone_enable(amxd_object_t* obj) {
    amxc_var_t servers;
    const char* netdevname = NULL;
    const char* var_name = NULL;
    amxd_object_t* parent_fwzone = NULL;
    bool rv = false;

    amxc_var_init(&servers);

    when_false(amxd_object_get_bool(obj, "Enable", NULL), exit);

    parent_fwzone = amxd_object_findf(obj, ".^.^");
    when_false(amxd_object_get_bool(parent_fwzone, "Enable", NULL), exit);

    var_name = object_da_string(obj, "Interface");
    if(!string_empty(var_name)) {
        netdevname = get_netdevname(var_name);
        when_str_empty_trace(netdevname, exit, ERROR, "Wait for netdevname");
    }
    var_name = amxd_object_get_name(obj, AMXD_OBJECT_NAMED);
    SAH_TRACEZ_INFO(ME, "Enabling forwading [%s]", var_name);

    amxd_object_get_param(obj, "DNSServer", &servers);
    fwzone_update_forwarding(parent_fwzone, var_name, &servers);
    amxc_var_cast(&servers, AMXC_VAR_ID_LIST);

    if(fwzone_add_servers(&servers, object_da_string(parent_fwzone, "Name"), netdevname) != 0) {
        SAH_TRACEZ_ERROR(ME, "Failed to add any server from '%s'", var_name);
        set_status(obj, "Error");
        goto exit;
    }
    rv = true;

exit:
    amxc_var_clean(&servers);
    return rv;
}

static bool fwzone_set_enable(const char* path, bool value) {
    amxd_trans_t trans;
    bool rv = false;

    amxd_trans_init(&trans);

    when_str_empty(path, exit);
    amxd_trans_select_pathf(&trans, "%s", path);
    amxd_trans_set_value(bool, &trans, "Enable", value);
    when_false_trace(amxd_status_ok == amxd_trans_apply(&trans, get_dm()), exit, ERROR,
                     "Object[%s] failed to change Enable value to [%s]", path, value ? "True" : "False");

    rv = true;
exit:
    amxd_trans_clean(&trans);
    return rv;
}

static void fwzone_disable(amxd_object_t* obj) {
    int rv = 0;
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t servers;
    amxd_object_t* parent_fwzone = NULL;
    const char* zone_name = NULL;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_init(&servers);

    parent_fwzone = amxd_object_findf(obj, ".^.^");
    zone_name = object_da_string(parent_fwzone, "Name");
    when_str_empty_trace(zone_name, exit, ERROR, "Unable to retrieve forward zone name");

    amxd_object_get_param(obj, "DNSServer", &servers);
    if(amxc_var_get_first(&servers) == NULL) {
        fwzone_get_forwarding(parent_fwzone, amxd_object_get_name(obj, AMXD_OBJECT_NAMED), &servers);
    }
    SAH_TRACEZ_INFO(ME, "Disabling forward zone (%s)", zone_name);
    amxc_var_cast(&servers, AMXC_VAR_ID_LIST);
    amxc_var_for_each(server_ip, &servers) {
        amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
        amxc_var_add_key(cstring_t, &args, "name", GET_CHAR(server_ip, NULL));
        amxc_var_add_key(cstring_t, &args, "zone_name", zone_name);
        rv |= remove_server(&args, &ret, false);
        amxc_var_clean(&args);
    }
    if(rv != 0) {
        set_status(obj, "Error");
    }
exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_clean(&servers);
}

static bool start_fwzone(amxd_object_t* obj) {
    amxd_object_t* forwardings = NULL;
    amxd_object_t* forwarding_instance = NULL;
    bool rv = false;

    when_null(obj, exit);
    when_false(amxd_object_get_bool(obj, "Enable", NULL), exit);
    when_str_empty_trace(object_da_string(obj, "Name"), exit, ERROR, "Name unavailable for forward zone");

    forwardings = amxd_object_get_child(obj, "Forwarding");
    amxd_object_for_each(instance, it, forwardings) {
        forwarding_instance = amxc_llist_it_get_data(it, amxd_object_t, it);
        fwzone_enable(forwarding_instance);
    }
    rv = true;
exit:
    return rv;
}

static bool stop_fwzone(amxd_object_t* obj) {
    amxd_object_t* forwardings = NULL;
    amxd_object_t* forwarding_instance = NULL;
    bool rv = false;

    when_null(obj, exit);

    forwardings = amxd_object_get_child(obj, "Forwarding");
    amxd_object_for_each(instance, it, forwardings) {
        forwarding_instance = amxc_llist_it_get_data(it, amxd_object_t, it);
        if(amxd_object_get_bool(forwarding_instance, "Enable", NULL)) {
            fwzone_disable(forwarding_instance);
        }
    }
    rv = true;
exit:
    return rv;
}

static void new_fwzone(amxd_object_t* obj) {
    amxd_object_t* forwardings = NULL;
    amxd_object_t* forwarding_instance = NULL;
    amxc_var_t* map_forwardings = NULL;

    when_null(obj, exit);

    amxc_var_new(&map_forwardings);
    when_null(map_forwardings, exit);

    amxc_var_set_type(map_forwardings, AMXC_VAR_ID_HTABLE);
    obj->priv = map_forwardings;

    forwardings = amxd_object_get_child(obj, "Forwarding");
    amxd_object_for_each(instance, it, forwardings) {
        forwarding_instance = amxc_llist_it_get_data(it, amxd_object_t, it);
        common_new(forwarding_instance, &forwarding_handlers);
    }
exit:
    return;
}

static void fwzone_clear_name(amxd_object_t* fwzone_instance, const char* zone_name) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* map_forwardings = NULL;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    when_null(fwzone_instance, exit);
    when_null(zone_name, exit);

    map_forwardings = (amxc_var_t*) fwzone_instance->priv;
    amxc_var_for_each(server_list, map_forwardings) {
        amxc_var_cast(server_list, AMXC_VAR_ID_LIST);
        amxc_var_for_each(server_ip, server_list) {
            amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
            amxc_var_add_key(cstring_t, &args, "name", GET_CHAR(server_ip, NULL));
            amxc_var_add_key(cstring_t, &args, "zone_name", zone_name);
            remove_server(&args, &ret, false);
            amxc_var_clean(&args);
        }
    }
exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

amxd_status_t _fwzone_cleanup(amxd_object_t* obj,
                              UNUSED amxd_param_t* param,
                              amxd_action_t reason,
                              UNUSED const amxc_var_t* const args,
                              UNUSED amxc_var_t* const retval,
                              UNUSED void* priv) {
    amxd_status_t status = amxd_status_unknown_error;
    amxc_var_t* map_forwardings = NULL;

    when_null(obj, exit);
    when_true_status(reason != action_object_destroy,
                     exit,
                     status = amxd_status_function_not_implemented);

    map_forwardings = (amxc_var_t*) obj->priv;
    when_null_status(map_forwardings, exit, status = amxd_status_ok);

    amxc_var_delete(&map_forwardings);
    obj->priv = NULL;

    status = amxd_status_ok;
exit:
    return status;
}

void _fwzone_enable_changed(UNUSED const char* const sig_name,
                            const amxc_var_t* const data,
                            UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    bool enable = GETP_BOOL(data, "parameters.Enable.to");
    const char* status = enable ? "Enabled" : "Disabled";
    bool rv = false;

    rv = enable ? start_fwzone(obj) : stop_fwzone(obj);

    set_status(obj, rv ? status : "Error");
}

void _fwzone_name_changed(UNUSED const char* const sig_name,
                          const amxc_var_t* const data,
                          UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    char* path = amxd_object_get_path(obj, AMXD_OBJECT_NAMED);
    when_null(path, exit);

    fwzone_clear_name(obj, GETP_CHAR(data, "parameters.Name.from"));
    fwzone_set_enable(path, false);
    if(!string_empty(GETP_CHAR(data, "parameters.Name.to"))) {
        fwzone_set_enable(path, true);
    }
    free(path);
exit:
    return;
}

void _fwzone_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    obj = amxd_object_get_instance(obj, NULL, GET_UINT32(data, "index"));
    amxc_var_t* map_forwardings = NULL;

    when_null(obj, exit);

    amxc_var_new(&map_forwardings);
    when_null(map_forwardings, exit);

    amxc_var_set_type(map_forwardings, AMXC_VAR_ID_HTABLE);
    obj->priv = map_forwardings;
exit:
    return;
}

void _fwzone_forwarding_added(UNUSED const char* const sig_name,
                              const amxc_var_t* const data,
                              UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    obj = amxd_object_get_instance(obj, NULL, GET_UINT32(data, "index"));
    common_new(obj, &forwarding_handlers);
}

void fwzone_start(void) {
    amxd_object_for_each(instance, it, fwzone_template()) {
        amxd_object_t* obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        new_fwzone(obj);
    }
}