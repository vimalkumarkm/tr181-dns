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
#include "dm_client.h"

#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>

#define ME "client"
#define RESOLV_CONF "/etc/resolv.conf"
#define TMP_RESOLV_CONF "/tmp/resolv.conf"

static bool client_config_changed(amxc_var_t* args);
static bool dummy_enable_changed(bool is_enabled);
static amxd_object_t* server_template(void);
static bool client_open_firewall(amxd_object_t* obj);
static void client_close_firewall(amxd_object_t* obj);
static void dummy_add_extra_info(amxd_object_t* obj, amxc_var_t* data);

static dns_handlers_t client_handlers = {
    .config_changed = client_config_changed,
    .enable_changed = dummy_enable_changed,
    .get_template = server_template,
    .open_firewall = client_open_firewall,
    .close_firewall = client_close_firewall,
    .add_extra_info = dummy_add_extra_info,
};

static amxd_object_t* server_template(void) {
    return amxd_dm_findf(get_dm(), "DNS.Client.Server.");
}

void _server_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    obj = amxd_object_get_instance(obj, NULL, GET_UINT32(data, "index"));

    common_new(obj, &client_handlers);
}

void client_start(void) {
    amxd_object_t* server = server_template();
    amxd_object_t* pp = amxd_object_get_parent(server);

    pp->priv = &client_handlers; // for DNS.Client.Enable on-change event handler

    amxd_object_for_each(instance, it, server) {
        amxd_object_t* obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        common_new(obj, &client_handlers);
    }
}

static void update_client_status(amxc_var_t* args, const char* status) {
    amxd_trans_t trans;
    amxd_status_t rv = amxd_status_unknown_error;
    amxd_object_t* templ = server_template();
    amxd_object_t* root = amxd_dm_get_root(get_dm());
    amxc_string_t alias_str;

    amxc_string_init(&alias_str, 0);
    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxc_var_for_each(var, GET_ARG(args, "servers")) {
        amxd_object_t* obj = NULL;
        const char* alias = GET_CHAR(var, "name");
        const char* path = "";

        amxc_string_setf(&alias_str, "DNS.Client.Server.%s.", alias);
        path = amxc_string_get(&alias_str, 0);

        rv = amxd_trans_select_pathf(&trans, "%s", path);
        if(amxd_status_ok != rv) {
            SAH_TRACEZ_WARNING(ME, "Failed to update %sStatus to %s", path, status);
            continue;
        }

        amxd_trans_set_value(cstring_t, &trans, "Status", status);

        obj = amxd_object_findf(root, "%s", path);
        common_status_update(obj, status);
    }

    amxd_object_for_all(templ, "[Enable == false].", set_match_status_to_disabled, &trans);

    rv = amxd_trans_apply(&trans, get_dm());
    when_false_trace(amxd_status_ok == rv, exit, WARNING, "Failed to update status");

exit:
    amxd_trans_clean(&trans);
    amxc_string_clean(&alias_str);
}

static bool client_config_changed(amxc_var_t* args) {
    FILE* resolv_conf = NULL;
    int count = 0;
    bool rv = false;

    unlink(TMP_RESOLV_CONF);

    resolv_conf = fopen(TMP_RESOLV_CONF, "w+");
    when_null_trace(resolv_conf, exit, ERROR, "Failed to open file[%s]", TMP_RESOLV_CONF);

    amxc_var_for_each(var, GET_ARG(args, "servers")) {
        const char* nameserver = GET_CHAR(var, "server");
        if(string_empty(nameserver)) {
            continue;
        }
        fprintf(resolv_conf, "nameserver %s\n", nameserver);
        count++;
    }

    fflush(resolv_conf);
    fclose(resolv_conf);

    when_false_trace(count > 0, exit, WARNING, "No nameservers written to file[%s]", RESOLV_CONF);

    rename(TMP_RESOLV_CONF, RESOLV_CONF);
    SAH_TRACEZ_INFO(ME, "Updated file[%s] with %d nameserver(s)", RESOLV_CONF, count);

    rv = true;

exit:
    update_client_status(args, rv ? "Enabled" : "Error");
    return rv;
}

static bool dummy_enable_changed(UNUSED bool is_enabled) {
    SAH_TRACEZ_WARNING(ME, "DNS.Client's 'enable_changed' is not implemented!");
    return true;
}

static bool client_open_firewall(UNUSED amxd_object_t* obj) {
    return true;
}

static void client_close_firewall(UNUSED amxd_object_t* obj) {
}

static void dummy_add_extra_info(UNUSED amxd_object_t* obj, UNUSED amxc_var_t* data) {
}
