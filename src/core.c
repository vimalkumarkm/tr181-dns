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

#include <amxd/amxd_transaction.h>
#include <amxd/amxd_object_expression.h>
#include <amxm/amxm.h>
#include <debug/sahtrace_macros.h>

#define ME "relay"

static amxc_var_t active_fd;

// can be called by dns controller
int update_forwarding_status(UNUSED const char* function_name,
                             amxc_var_t* args,
                             UNUSED amxc_var_t* ret) {
    amxd_trans_t trans;
    amxd_status_t rv = amxd_status_unknown_error;
    amxd_object_t* templ = forwarding_template();
    amxd_object_t* root = amxd_dm_get_root(get_dm());
    amxc_string_t alias_str;

    amxc_string_init(&alias_str, 0);
    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxd_trans_select_pathf(&trans, "%s", "DNS.Relay.");
    amxd_trans_set_value(cstring_t, &trans, "Status", GET_CHAR(args, "server"));

    amxc_var_for_each(var, GET_ARG(args, "servers")) {
        const char* alias = amxc_var_key(var);
        const char* status = GET_CHAR(var, NULL);
        const char* path = "";
        amxd_object_t* obj = NULL;

        amxc_string_setf(&alias_str, "DNS.Relay.Forwarding.%s.", alias);
        path = amxc_string_get(&alias_str, 0);

        obj = amxd_object_findf(root, "%s", path);

        rv = amxd_trans_select_pathf(&trans, "%s", path);
        if(amxd_status_ok != rv) {
            SAH_TRACEZ_WARNING(ME, "Failed to update %sStatus to %s", path, status);
            continue;
        }

        amxd_trans_set_value(cstring_t, &trans, "Status", status);

        common_status_update(obj, status);
    }

    amxd_object_for_all(templ, "[Enable == false].", set_match_status_to_disabled, &trans);

    rv = amxd_trans_apply(&trans, get_dm());
    when_false_trace(amxd_status_ok == rv, exit, WARNING, "Failed to update status");

exit:
    amxd_trans_clean(&trans);
    amxc_string_clean(&alias_str);

    return 0;
}

static void read_handler(UNUSED int fd, void* data) {
    amxc_var_t* var = (amxc_var_t*) data;
    amxc_var_t ret;
    const char* function = GET_CHAR(var, "handler");

    when_str_empty_trace(function, exit, ERROR, "Module function missing");

    amxc_var_init(&ret);

    SAH_TRACEZ_INFO(ME, "Execute dns' %s", function);
    amxm_execute_function("dns", "dns", function, var, &ret);

    amxc_var_clean(&ret);

exit:
    return;
}

// can be called by dns controller
int event_loop_add_fd(UNUSED const char* function_name,
                      amxc_var_t* args,
                      UNUSED amxc_var_t* ret) {
    amxc_var_t* var = NULL;
    const char* key = GET_CHAR(args, "handler");
    int fd = amxc_var_constcast(fd_t, GET_ARG(args, "fd"));

    if(string_empty(key)) {
        SAH_TRACEZ_WARNING(ME, "Cannot add fd to event loop without 'handler'");
        return -1;
    }

    var = amxc_var_get_key(&active_fd, key, AMXC_VAR_FLAG_DEFAULT);
    if(NULL != var) {
        int fd_old = amxc_var_constcast(fd_t, GET_ARG(var, "fd"));
        SAH_TRACEZ_NOTICE(ME, "Remove fd[%s] from event loop", GET_CHAR(var, "handler"));
        amxo_connection_remove(get_parser(), fd_old);
    }

    if(fd > 0) {
        amxo_con_type_t type = AMXO_CUSTOM;
        amxc_var_t* type_arg = NULL;

        type_arg = GET_ARG(args, "type");
        if(NULL != type_arg) {
            type = amxc_var_constcast(uint32_t, type_arg);
        }

        if(NULL == var) {
            var = amxc_var_add_new_key(&active_fd, key);
        }
        amxc_var_move(var, args);

        SAH_TRACEZ_NOTICE(ME, "Add fd[%s] to event loop", key);

        amxo_connection_add(get_parser(), fd, read_handler, NULL, type, var);
    }

    return 0;
}

// can be called by dns controller
int server_failure(UNUSED const char* function_name,
                   amxc_var_t* args,
                   amxc_var_t* ret) {
    when_false(supports_failover(), exit);

    SAH_TRACEZ_INFO(ME, "Execute failover's server-failure");
    amxm_execute_function("failover", "failover", "server-failure", args, ret);

exit:
    return 0;
}

// can be called by failover controller
int reconfigure(UNUSED const char* function_name,
                amxc_var_t* args,
                UNUSED amxc_var_t* ret) {
    bool rv = false;

    rv = configuration_changed(args);

    return rv ? 0 : -1;
}

// can be called by failover controller
int update_forwarding_state(UNUSED const char* function_name,
                            amxc_var_t* args,
                            UNUSED amxc_var_t* ret) {
    amxd_trans_t trans;
    amxd_status_t rv = amxd_status_unknown_error;
    amxc_string_t alias_str;

    amxc_string_init(&alias_str, 0);
    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxc_var_for_each(var, args) {
        const char* alias = amxc_var_key(var);
        const char* state = GET_CHAR(var, NULL);
        const char* path = "";

        amxc_string_setf(&alias_str, "DNS.Relay.Forwarding.%s.", alias);
        path = amxc_string_get(&alias_str, 0);

        rv = amxd_trans_select_pathf(&trans, "%s", path);
        if(amxd_status_ok != rv) {
            SAH_TRACEZ_WARNING(ME, "Failed to update %sState to %s", path, state);
            continue;
        }

        amxd_trans_set_value(cstring_t, &trans, "State", state);
    }

    rv = amxd_trans_apply(&trans, get_dm());
    when_false_trace(amxd_status_ok == rv, exit, WARNING, "Failed to update state");

exit:
    amxd_trans_clean(&trans);
    amxc_string_clean(&alias_str);

    return 0;
}

bool core_init(void) {
    amxc_var_init(&active_fd);
    amxc_var_set_type(&active_fd, AMXC_VAR_ID_HTABLE);

    return true;
}

void core_cleanup(void) {
    amxc_var_clean(&active_fd);
}
