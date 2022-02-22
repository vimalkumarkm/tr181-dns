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

#include <amxd/amxd_object_expression.h>
#include <amxd/amxd_transaction.h>
#include <amxm/amxm.h>

#define ME "relay"

#define object_for_each_matching(obj, templ, expr) \
    for(amxd_object_t* obj = amxd_object_find_instance(templ, expr), \
        * obj ## _next = amxd_object_find_next_instance(obj, expr); \
        obj; \
        obj = obj ## _next, \
        obj ## _next = amxd_object_find_next_instance(obj, expr))

static inline const char* object_da_string(amxd_object_t* object, const char* name) {
    return amxc_var_constcast(cstring_t, amxd_object_get_param_value(object, name));
}

static inline amxd_object_t* forwarding_template(void) {
    return amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding.");
}

static void set_status(amxd_object_t* obj, const char* status) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxd_trans_select_object(&trans, obj);
    amxd_trans_set_value(cstring_t, &trans, "Status", status);

    if(amxd_status_ok != amxd_trans_apply(&trans, get_dm())) {
        char* path = amxd_object_get_path(obj, AMXD_OBJECT_NAMED);
        SAH_TRACEZ_WARNING(ME, "Failed to update Status[%s] parameter of %s", status, path);
        free(path);
    }

    amxd_trans_clean(&trans);
}

int update_forwarding_status(UNUSED const char* function_name,
                             amxc_var_t* args,
                             UNUSED amxc_var_t* ret) {
    amxd_trans_t trans;
    amxd_status_t rv = amxd_status_unknown_error;
    amxd_dm_t* dm = get_dm();
    amxp_expr_t expr;
    amxd_object_t* templ = forwarding_template();

    amxp_expr_init(&expr, "Enable == false");
    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxc_var_for_each(var, args) {
        const char* alias = amxc_var_key(var);
        const char* status = GET_CHAR(var, NULL);

        rv = amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.%s.", alias);
        if(amxd_status_ok != rv) {
            SAH_TRACEZ_WARNING(ME, "Failed to update DNS.Relay.Forwarding.%s.Status to %s", alias, status);
            continue;
        }

        amxd_trans_set_value(cstring_t, &trans, "Status", status);
    }

    object_for_each_matching(obj, templ, &expr) {
        amxd_trans_select_object(&trans, obj);
        amxd_trans_set_value(cstring_t, &trans, "Status", "Disabled");
    }

    rv = amxd_trans_apply(&trans, dm);
    if(amxd_status_ok != rv) {
        SAH_TRACEZ_WARNING(ME, "Failed to update DNS.Relay.Forwarding.{i}.Status");
        goto exit;
    }

exit:
    amxd_trans_clean(&trans);
    amxp_expr_clean(&expr);

    return 0;
}

static bool get_all_interesting_forwardings(amxc_var_t* forwardings) {
    amxp_expr_t expr;
    amxd_object_t* templ = forwarding_template();

    amxc_var_set_type(forwardings, AMXC_VAR_ID_LIST);
    amxp_expr_init(&expr, "Enable == true && DNSServer != ''");

    object_for_each_matching(obj, templ, &expr) {
        amxc_var_t var;
        amxc_var_t* forwarding = NULL;

        amxc_var_init(&var);
        amxc_var_set_type(&var, AMXC_VAR_ID_HTABLE);

        amxc_var_add_key(cstring_t, &var, "name", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));
        amxc_var_add_key(cstring_t, &var, "server", object_da_string(obj, "DNSServer"));
        amxc_var_add_key(cstring_t, &var, "interface", object_da_string(obj, "Interface"));
        amxc_var_add_key(bool, &var, "enable", amxd_object_get_value(bool, obj, "Enable", NULL));

        forwarding = amxc_var_add_new(forwardings);
        amxc_var_move(forwarding, &var);

        amxc_var_clean(&var);
    }

    amxp_expr_clean(&expr);
    return true; // an empty list is a valid reason to reconfigure
}

static void mod_reconfigure(void) {
    amxc_var_t ret;
    amxc_var_t args;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    when_false(get_all_interesting_forwardings(&args), exit);

    rv = amxm_execute_function("dns", "module", "reconfigure", &args, &ret);
    if(rv != 0) {
        amxd_trans_t trans;
        amxd_object_t* templ = forwarding_template();
        amxp_expr_t expr;

        SAH_TRACEZ_WARNING(ME, "Failed to execute 'reconfigure'");

        amxd_trans_init(&trans);
        amxp_expr_init(&expr, "Enable == true");
        object_for_each_matching(obj, templ, &expr) {
            amxd_trans_select_object(&trans, obj);
            amxd_trans_set_value(cstring_t, &trans, "Status", "Error");
        }
        amxd_trans_apply(&trans, get_dm());
        amxd_trans_clean(&trans);
        amxp_expr_clean(&expr);
    }

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

void _forwarding_added_or_removed(UNUSED const char* const sig_name,
                                  const amxc_var_t* const data,
                                  UNUSED void* const priv) {
    bool is_enabled = GETP_BOOL(data, "parameters.Enable");

    if(is_enabled) {
        mod_reconfigure();
    }
}

void _forwarding_changed(UNUSED const char* const sig_name,
                         const amxc_var_t* const data,
                         UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    amxc_var_t* params = GET_ARG(data, "parameters");
    amxc_var_t* status_var = GET_ARG(params, "Status");
    bool enable_changed = (GET_ARG(params, "Enable") != NULL);
    bool is_enabling = GETP_BOOL(params, "Enable.to");
    bool is_enabled = enable_changed ? GETP_BOOL(params, "Enable.from") : amxd_object_get_value(bool, obj, "Enable", NULL);

    amxc_var_take_it(status_var); // ignore status updates
    when_null(amxc_var_get_first(params), exit);

    if(is_enabling || is_enabled) {
        mod_reconfigure();
    }

exit:
    amxc_var_set_key(params, "Status", status_var, AMXC_VAR_FLAG_DEFAULT);
}

void _enable_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxc_var_t ret;
    amxc_var_t* args = GETP_ARG(data, "parameters.Enable.to");
    amxd_object_t* obj = amxd_dm_findf(get_dm(), "DNS.Relay.");
    const char* status = GET_BOOL(args, NULL) ? "Enabled" : "Disabled";
    int rv = -1;

    amxc_var_init(&ret);

    rv = amxm_execute_function("dns", "module", "enable-changed", args, &ret);
    if(rv != 0) {
        SAH_TRACEZ_WARNING(ME, "Failed to execute 'enable-changed'");
        status = "Error";
    }

    set_status(obj, status);

    amxc_var_clean(&ret);
}
