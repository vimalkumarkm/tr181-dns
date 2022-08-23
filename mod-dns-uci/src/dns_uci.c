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

#include <debug/sahtrace.h>

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxm/amxm.h>
#include <amxb/amxb.h>
#include <debug/sahtrace_macros.h>

#include "dns_uci.h"

#define ME "dns"
#define string_empty(X) ((X == NULL) || (*X == '\0'))

static amxb_bus_ctx_t* _bus = NULL;
static amxc_var_t* current_config = NULL;
static amxm_module_t* mod = NULL;
static amxp_timer_t* delay_timer = NULL;
static bool relay_is_enabled = true;

static amxb_bus_ctx_t* get_bus(void) {
    if(_bus == NULL) {
        _bus = amxb_be_who_has("uci.");
    }
    return _bus;
}

static void update_status(const char* status) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* subvar = NULL;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    amxc_var_add_key(cstring_t, &args, "server", "Enabled");

    subvar = amxc_var_add_new_key(&args, "servers");
    amxc_var_set_type(subvar, AMXC_VAR_ID_HTABLE);
    amxc_var_for_each(var, GET_ARG(current_config, "servers")) {
        amxc_var_add_key(cstring_t, subvar, GET_CHAR(var, "name"), status);
    }

    SAH_TRACEZ_INFO(ME, "mod-uci executes core's reconfigure-result");
    amxm_execute_function(NULL, "core", "reconfigure-result", &args, &ret);

    amxc_var_clean(&ret);
    amxc_var_clean(&args);
}

static bool uci_commit(void) {
    amxb_bus_ctx_t* bus = get_bus();
    amxc_var_t args;
    amxc_var_t ret;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    when_null_trace(bus, exit, ERROR, "Bus not found that serves 'uci.'");

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "config", "dhcp");

    rv = amxb_call(bus, "uci.", "commit", &args, &ret, 5);
    if(rv != AMXB_STATUS_OK) {
        SAH_TRACEZ_ERROR(ME, "Could not call 'uci commit', reason %d", rv);
        goto exit;
    }

    SAH_TRACEZ_INFO(ME, "UCI commit");

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return rv == AMXB_STATUS_OK;
}

static bool ubus_call_uci(const char* method, amxc_var_t* args) {
    amxb_bus_ctx_t* bus = get_bus();
    amxc_var_t ret;
    int rv = AMXB_ERROR_UNKNOWN;

    amxc_var_init(&ret);

    when_null_trace(bus, exit, ERROR, "Bus not found that serves 'uci.'");

    rv = amxb_call(bus, "uci.", method, args, &ret, 5);
    if(rv != AMXB_STATUS_OK) {
        SAH_TRACEZ_ERROR(ME, "Failed to call uci[%s], dnsmasq might not be reconfigured, reason %d", method, rv);
        goto exit;
    }

exit:
    amxc_var_clean(&ret);
    return rv == AMXB_STATUS_OK;
}

static bool dnsmasq_args_init(amxc_var_t* args) {
    amxc_var_init(args);

    amxc_var_set_type(args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, args, "config", "dhcp");
    amxc_var_add_key(cstring_t, args, "type", "dnsmasq");

    return true;
}

static bool set_option_server(amxc_var_t* servers) {
    amxc_var_t args;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    bool rv = false;

    dnsmasq_args_init(&args);
    var = amxc_var_add_key(amxc_htable_t, &args, "values", NULL);
    subvar = amxc_var_add_new_key(var, "server");
    amxc_var_move(subvar, servers);
    amxc_var_add_key(bool, var, "noresolv", true);
    amxc_var_add_key(uint32_t, var, "port", 53);

    when_false(ubus_call_uci("set", &args), exit);

    rv = true;

exit:
    amxc_var_clean(&args);
    return rv;
}

static bool delete_option_server(void) {
    amxc_var_t args;
    bool rv = false;

    dnsmasq_args_init(&args);
    amxc_var_add_key(cstring_t, &args, "option", "server");

    rv = ubus_call_uci("delete", &args);

    amxc_var_clean(&args);
    return rv;
}

static bool in_list(amxc_llist_t* list, amxc_string_t* a_str) {
    const char* a = amxc_string_get(a_str, 0);
    bool rv = false;

    when_null(a, exit);

    amxc_llist_for_each(it, list) {
        amxc_var_t* var = amxc_container_of(it, amxc_var_t, lit);
        const char* b = GET_CHAR(var, NULL);

        if((b != NULL) && (strcmp(a, b) == 0)) {
            rv = true;
            goto exit;
        }
    }

exit:
    return rv;
}

static bool uci_set_dnsmasq_options(amxc_var_t* forwardings) {
    amxc_var_t* servers;
    amxc_llist_t* list = NULL;

    amxc_var_new(&servers);
    amxc_var_set_type(servers, AMXC_VAR_ID_LIST);
    list = (amxc_llist_t*) amxc_var_constcast(amxc_llist_t, servers);

    amxc_var_for_each(forwarding, forwardings) {
        amxc_string_t server_str;
        const char* server = GET_CHAR(forwarding, "server");
        const char* interface = GET_CHAR(forwarding, "interface");

        if(string_empty(server)) {
            continue;
        }

        amxc_string_init(&server_str, 0);

        if(string_empty(interface)) {
            amxc_string_set(&server_str, server);
        } else {
            amxc_string_setf(&server_str, "%s@%s", server, interface);
        }

        if(!in_list(list, &server_str)) {
            amxc_var_t* var = NULL;

            SAH_TRACEZ_INFO(ME, "From %s use '%s'", GET_CHAR(forwarding, "name"), amxc_string_get(&server_str, 0));

            amxc_var_new(&var);
            amxc_var_push(cstring_t, var, amxc_string_take_buffer(&server_str));
            amxc_llist_append(list, &var->lit);
        }

        amxc_string_clean(&server_str);
    }

    if(!amxc_llist_is_empty(list)) {
        set_option_server(servers);
    } else {
        delete_option_server(); // ubus uci doesn't like to set an empty list for option server
    }

    amxc_var_delete(&servers);
    return true;
}

static inline bool uci_clear_dnsmasq_options(void) {
    return delete_option_server();
}

static void configure_dnsmasq(UNUSED amxp_timer_t* const timer, UNUSED void* data) {
    const char* status = "Error";

    if(relay_is_enabled) {
        SAH_TRACEZ_INFO(ME, "Set dnsmasq options");
        when_false(uci_set_dnsmasq_options(GET_ARG(current_config, "servers")), exit);
    } else {
        SAH_TRACEZ_INFO(ME, "Delete dnsmasq options");
        when_false(uci_clear_dnsmasq_options(), exit);
    }
    when_false(uci_commit(), exit); // procd will be triggered to restart dnsmasq (see /etc/init.d/dnsmasq)

    status = relay_is_enabled ? "Enabled" : "Disabled";
exit:
    update_status(status);
}

static inline void configure_dnsmasq_delayed(void) {
    amxp_timer_start(delay_timer, 500);
}

static int reconfigure(UNUSED const char* function_name,
                       amxc_var_t* args,
                       UNUSED amxc_var_t* ret) {
    amxc_var_move(current_config, args);

    SAH_TRACEZ_INFO(ME, "Configuration changed");

    if(relay_is_enabled) {
        configure_dnsmasq_delayed(); // use timer to keep the number of dnsmasq restarts to minimum
    }

    return 0;
}

static int enable_changed(UNUSED const char* function_name,
                          UNUSED amxc_var_t* args,
                          UNUSED amxc_var_t* ret) {
    bool has_enabled_forwardings = amxc_var_get_first(current_config) != NULL;

    relay_is_enabled = GET_BOOL(args, NULL);

    SAH_TRACEZ_INFO(ME, "Enable changed to %s", relay_is_enabled ? "true" : "false");

    when_false(has_enabled_forwardings, exit);

    configure_dnsmasq_delayed(); // use timer to keep the number of dnsmasq restarts to minimum

exit:
    return 0;
}

static AMXM_CONSTRUCTOR module_init(void) {
    amxm_shared_object_t* so = NULL;
    size_t i = 0;
    struct interface {
        const char* name;
        amxm_callback_t cb;
    } functions[] = {
        {"reconfigure", reconfigure},
        {"enable-changed", enable_changed},
    };
    int rv = -1;

    so = amxm_so_get_current();
    when_null_status(so, exit, rv = -1);

    rv = amxc_var_new(&current_config);
    when_false(0 == rv, exit);
    amxc_var_set_type(current_config, AMXC_VAR_ID_LIST);

    rv = amxp_timer_new(&delay_timer, configure_dnsmasq, NULL);
    when_false(0 == rv, exit);

    rv = amxm_module_register(&mod, so, "dns");
    when_false(0 == rv, exit);

    for(i = 0; i < sizeof(functions) / sizeof(functions[0]); i++) {
        if(0 != amxm_module_add_function(mod, functions[i].name, functions[i].cb)) {
            SAH_TRACEZ_WARNING(ME, "Failed to register function %s", functions[i].name);
        }
    }

exit:
    if(rv != 0) {
        amxc_var_delete(&current_config);
        amxp_timer_delete(&delay_timer);
        rv = -1;
    }
    return rv;
}

static AMXM_DESTRUCTOR module_exit(void) {
    amxm_module_deregister(&mod);
    amxp_timer_delete(&delay_timer);
    amxc_var_delete(&current_config);
    return 0;
}
