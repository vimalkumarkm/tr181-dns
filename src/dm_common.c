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

#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>

#define ME "dns"
#define DNS_RA_RECURSIVE_DNS_SERVER_OPTION 25
#define DNS_DHCP_DOMAIN_SERVER_OPTION 6

typedef enum {
    DNS_INIT = 0,
    DNS_OPTION_QUERY,
    DNS_NETDEVNAME_QUERY,
    DNS_OPEN_FIREWALL,
    DNS_ENABLED,
    DNS_ENABLED_ERROR,
    DNS_DISABLED,
    DNS_ERROR,
} dns_states_t;

typedef enum {
    DNS_TYPE_ERROR = 0,
    DNS_STATIC,
    DNS_DHCPv4,
    DNS_DHCPv6,
    DNS_RA,
} dns_type_t;

typedef struct {
    char* name;
    dns_states_t state;
    dns_type_t type;
    amxc_string_t netdevname;
    dns_handlers_t* cb;
    amxd_object_t* obj;
    netmodel_query_t* netdevname_query;
    netmodel_query_t* option_query;
} common_t;

static void next_state_handler(common_t* c);

static void _common_netmodel_cleanup(common_t* c) {
    if(c->netdevname_query != NULL) {
        netmodel_closeQuery(c->netdevname_query);
        c->netdevname_query = NULL;
    }
    if(c->option_query != NULL) {
        netmodel_closeQuery(c->option_query);
        c->option_query = NULL;
    }
}

static const char* to_state(dns_states_t s) {
    const char* state = "Unknown";

    switch(s) {
    case DNS_INIT:
        state = "dns_init";
        break;
    case DNS_NETDEVNAME_QUERY:
        state = "wait_for_netdevname";
        break;
    case DNS_OPTION_QUERY:
        state = "wait_for_dns_server";
        break;
    case DNS_OPEN_FIREWALL:
        state = "open_firewall";
        break;
    case DNS_ENABLED:
        state = "enabled";
        break;
    case DNS_DISABLED:
        state = "disabled";
        break;
    case DNS_ERROR:
        state = "error";
        break;
    case DNS_ENABLED_ERROR:
        state = "error_after_enabled";
        break;
    }
    return state;
}

static dns_type_t to_type(common_t* c) {
    dns_type_t type = DNS_TYPE_ERROR;
    const char* type_str = object_da_string(c->obj, "Type");

    when_null_trace(type_str, exit, ERROR, "Object[%s] has empty type", c->name);

    if(strcmp(type_str, "Static") == 0) {
        type = DNS_STATIC;
    } else if(strcmp(type_str, "DHCPv4") == 0) {
        type = DNS_DHCPv4;
    } else if(strcmp(type_str, "DHCPv6") == 0) {
        type = DNS_DHCPv6;
    } else if(strcmp(type_str, "RouterAdvertisement") == 0) {
        type = DNS_RA;
    } else {
        SAH_TRACEZ_WARNING(ME, "Object[%s] type[%s] is not supported", c->name, type_str);
    }
exit:
    return type;
}

static void next_state(common_t* c) {
    when_true(c->state == DNS_ERROR, exit);

    c->state++;
    next_state_handler(c);

exit:
    return;
}

void common_status_update(amxd_object_t* obj, const char* status) {
    if(strcmp(status, "Error") == 0) { // feedback from dns controller
        common_t* c = (common_t*) obj->priv;
        c->state = DNS_ENABLED_ERROR;
    }
}

static int _common_add_firewall_interfaces(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    amxc_llist_t* interfaces = (amxc_llist_t*) priv;
    common_t* c = (common_t*) mobject;

    when_null(c, exit);

    if((c->state == DNS_ENABLED) || (c->state == DNS_ENABLED_ERROR)) {
        amxc_llist_for_each(lit, interfaces) {
            const char* interface = amxc_string_get(amxc_container_of(lit, amxc_string_t, it), 0);
            open_firewall(interface);
        }
    }
exit:
    return 0;
}

static int _common_remove_firewall_interfaces(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    amxc_llist_t* interfaces = (amxc_llist_t*) priv;
    common_t* c = (common_t*) mobject->priv;

    when_null(c, exit);

    if((c->state == DNS_ENABLED) || (c->state == DNS_ENABLED_ERROR)) {
        amxc_llist_for_each(lit, interfaces) {
            const char* interface = amxc_string_get(amxc_container_of(lit, amxc_string_t, it), 0);
            close_firewall(interface);
        }
    }
exit:
    return 0;
}

void common_add_firewall_interfaces(amxd_object_t* obj, amxc_llist_t* interfaces) {
    when_true(amxc_llist_is_empty(interfaces), exit);

    amxd_object_for_all(obj, "[Alias != ''].", _common_add_firewall_interfaces, interfaces);

exit:
    return;
}

void common_remove_firewall_interfaces(amxd_object_t* obj, amxc_llist_t* interfaces) {
    when_true(amxc_llist_is_empty(interfaces), exit);

    amxd_object_for_all(obj, "[Alias != ''].", _common_remove_firewall_interfaces, interfaces);

exit:
    return;
}

static int add_matches(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    amxc_var_t var;
    amxc_var_t* subvar = NULL;
    amxc_var_t* htable = (amxc_var_t*) priv;
    common_t* c = mobject->priv;
    const char* interface = object_da_string(mobject, "Interface");
    const char* server = object_da_string(mobject, "DNSServer");
    const char* netdevname = "";
    bool interface_is_required = !string_empty(interface);

    amxc_var_init(&var);
    amxc_var_set_type(&var, AMXC_VAR_ID_HTABLE);

    when_null_trace(c, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(mobject, AMXD_OBJECT_NAMED));
    when_true(c->state != DNS_ENABLED, exit);

    if(interface_is_required) {
        netdevname = amxc_string_get(&c->netdevname, 0);

        if(string_empty(netdevname)) {
            SAH_TRACEZ_INFO(ME, "Object[%s] excluded because netdevname is empty", c->name);
            goto exit;
        }
    }

    amxc_var_add_key(cstring_t, &var, "name", amxd_object_get_name(mobject, AMXD_OBJECT_NAMED));
    amxc_var_add_key(cstring_t, &var, "server", server);
    amxc_var_add_key(cstring_t, &var, "interface", netdevname);
    amxc_var_add_key(bool, &var, "enable", amxd_object_get_value(bool, mobject, "Enable", NULL));
    c->cb->add_extra_info(mobject, &var);

    subvar = amxc_var_add_new_key(htable, server);
    amxc_var_move(subvar, &var);

exit:
    amxc_var_clean(&var);
    return 0;
}

static void push_new_config(common_t* c) {
    amxd_object_t* templ = NULL;
    amxd_object_t* parent = NULL;
    amxc_var_t args;
    amxc_var_t* subvar = NULL;
    const char* search_path = "[Enable == true && DNSServer != ''].";
    bool rv = false;

    amxc_var_init(&args);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    templ = c->cb->get_template();
    parent = amxd_object_get_parent(templ);

    amxc_var_add_key(bool, &args, "debug", amxd_object_get_value(bool, parent, "Debug", NULL));

    subvar = amxc_var_add_new_key(&args, "servers");
    amxc_var_set_type(subvar, AMXC_VAR_ID_HTABLE);

    amxd_object_for_all(templ, search_path, add_matches, subvar);

    rv = c->cb->config_changed(&args); // an empty list is also a valid reason to reconfigure
    if(!rv) {
        amxd_trans_t trans;

        SAH_TRACEZ_WARNING(ME, "Object[%s] failed to push the latest configuration changes", c->name);

        amxd_trans_init(&trans);
        amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
        amxd_object_for_all(templ, search_path, set_match_status_to_error, &trans);
        amxd_trans_apply(&trans, get_dm());
        amxd_trans_clean(&trans);
    }

    amxc_var_clean(&args);
    return;
}

static void common_disable(common_t* c) {
    bool was_enabled = c->state == DNS_ENABLED || c->state == DNS_ENABLED_ERROR;

    when_true(c->state == DNS_DISABLED, exit);

    SAH_TRACEZ_INFO(ME, "Object[%s] is about to be disabled", c->name);

    if(c->type != DNS_STATIC) {
        set_dnsserver(c->name, "");
    }
    amxc_string_set(&c->netdevname, "");

    _common_netmodel_cleanup(c);

    c->state = DNS_DISABLED;

    if(was_enabled) {
        c->cb->close_firewall(c->obj);
        push_new_config(c);
    }

    set_status(c->obj, "Disabled");
exit:
    return;
}

static void common_enable(common_t* c) {
    bool is_enabled = amxd_object_get_value(bool, c->obj, "Enable", NULL);

    when_false(is_enabled, exit);

    SAH_TRACEZ_INFO(ME, "Object[%s] is about to be enabled", c->name);

    c->type = to_type(c);
    if(c->type != DNS_STATIC) {
        set_dnsserver(c->name, ""); // otherwise the query callbacks can ignore a value because DNSServer is persistent
    }

    c->state = DNS_INIT;
    next_state(c);

exit:
    return;
}

static void common_restart(common_t* c) {
    common_disable(c);
    common_enable(c);
}

static void netdevname_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    common_t* c = (common_t*) priv;
    const char* netdevname_to = GET_CHAR(result, NULL);
    const char* netdevname_from = amxc_string_get(&c->netdevname, 0);

    SAH_TRACEZ_INFO(ME, "Object[%s] NetDevName update: '%s' -> '%s'", c->name, netdevname_from, netdevname_to);

    if((!string_empty(netdevname_from) && !string_empty(netdevname_to) && (strcmp(netdevname_from, netdevname_to) == 0)) ||
       (string_empty(netdevname_from) && string_empty(netdevname_to))) {
        return; // nothing changed
    }

    amxc_string_set(&c->netdevname, netdevname_to);

    if(c->state > DNS_NETDEVNAME_QUERY) {
        push_new_config(c);
    } else {
        next_state(c);
    }
}

static bool open_netdev_query(common_t* c) {
    bool rv = false;
    const char* interface = object_da_string(c->obj, "Interface");

    c->netdevname_query = netmodel_openQuery_getFirstParameter(interface, "DNS", "NetDevName", "netdev-up", netmodel_traverse_down, netdevname_cb, c);
    when_null_trace(c->netdevname_query, exit, WARNING, "Object[%s] failed to open NetDevName query", c->name);

    rv = true;
exit:
    return rv;
}

static void dhcp_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    common_t* c = (common_t*) priv;
    const char* ipaddress = "";
    const char* dnsserver = object_da_string(c->obj, "DNSServer");

    amxc_var_for_each(var, result) {
        ipaddress = amxc_var_constcast(cstring_t, var);
        break; // only use the first until it is clear how to handle multiple tag6 servers in tr181
    }

    SAH_TRACEZ_INFO(ME, "Object[%s] req option update: '%s' -> '%s'", c->name, dnsserver, ipaddress);

    if((!string_empty(dnsserver) && !string_empty(ipaddress) && (strcmp(dnsserver, ipaddress) == 0)) ||
       (string_empty(dnsserver) && string_empty(ipaddress))) {
        goto exit; // nothing changed
    }

    when_false(set_dnsserver(c->name, ipaddress), exit);

    if(c->state > DNS_OPTION_QUERY) {
        push_new_config(c);
    } else {
        next_state(c);
    }

exit:
    return;
}

static void ra_cb(UNUSED const char* sig_name, UNUSED const amxc_var_t* result, UNUSED void* priv) {
    SAH_TRACEZ_WARNING(ME, "RDNSS option updates are not supported!");
}

static bool open_option_query(common_t* c) {
    bool rv = false;
    const char* interface = object_da_string(c->obj, "Interface");
    const char* type_str = object_da_string(c->obj, "Type");

    switch(c->type) {
    case DNS_STATIC:
        next_state(c);
        rv = true;
        break;
    case DNS_DHCPv4:
        c->option_query = netmodel_openQuery_getDHCPOption(interface, "DNS", "req", DNS_DHCP_DOMAIN_SERVER_OPTION, netmodel_traverse_down, dhcp_cb, c);
        rv = NULL != c->option_query;
        break;
    case DNS_DHCPv6:
        c->option_query = netmodel_openQuery_getDHCPOption(interface, "DNS", "req6", DNS_DHCP_DOMAIN_SERVER_OPTION, netmodel_traverse_down, dhcp_cb, c);
        rv = NULL != c->option_query;
        break;
    case DNS_RA:
        c->option_query = netmodel_openQuery_getDHCPOption(interface, "DNS", "ra", DNS_RA_RECURSIVE_DNS_SERVER_OPTION, netmodel_traverse_down, ra_cb, c);
        rv = NULL != c->option_query;
        break;
    default:
        SAH_TRACEZ_WARNING(ME, "Object[%s] type[%s(%d)] is not supported!", c->name, type_str, c->type);
    }

    return rv;
}

bool common_new(amxd_object_t* obj, dns_handlers_t* handlers) {
    common_t* c = NULL;

    c = calloc(1, sizeof(*c));
    when_null(c, exit);

    c->obj = obj;
    c->cb = handlers;
    c->name = amxd_object_get_path(obj, AMXD_OBJECT_NAMED);
    amxc_string_init(&c->netdevname, 0);

    obj->priv = c;

    common_enable(c);

exit:
    return c != NULL;
}

int common_netmodel_cleanup(UNUSED amxd_object_t* object, amxd_object_t* mobject, UNUSED void* priv) {
    common_t* c = (common_t*) mobject->priv;

    when_false(amxd_object_get_type(mobject) == amxd_object_instance, exit); // templates don't have common_t as private data
    when_null(c, exit);

    _common_netmodel_cleanup(c);

exit:
    return 0;
}

static void common_destroy(common_t** c) {
    when_null(c, exit);
    when_null(*c, exit);

    common_disable(*c);

    _common_netmodel_cleanup(*c);

    amxc_string_clean(&(*c)->netdevname);

    free((*c)->name);
    free(*c);
    *c = NULL;

exit:
    return;
}

amxd_status_t _common_cleanup(amxd_object_t* obj,
                              UNUSED amxd_param_t* param,
                              amxd_action_t reason,
                              UNUSED const amxc_var_t* const args,
                              UNUSED amxc_var_t* const retval,
                              UNUSED void* priv) {
    amxd_status_t status = amxd_status_unknown_error;
    common_t* c = NULL;

    when_null(obj, exit);
    when_true_status(reason != action_object_destroy,
                     exit,
                     status = amxd_status_function_not_implemented);

    c = (common_t*) obj->priv;
    when_null_status(c, exit, status = amxd_status_ok);

    SAH_TRACEZ_INFO(ME, "Object[%s] is about to be destroyed", c->name);

    common_destroy(&c);
    obj->priv = NULL;

    status = amxd_status_ok;
exit:
    return status;
}

void _interface_changed(UNUSED const char* const sig_name,
                        const amxc_var_t* const data,
                        UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    common_t* c = (common_t*) obj->priv;

    when_null_trace(c, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));

    common_restart(c);

exit:
    return;
}

void _enable_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    dns_handlers_t* cb = (dns_handlers_t*) obj->priv;
    bool enable = GETP_BOOL(data, "parameters.Enable.to");
    const char* status = enable ? "Enabled" : "Disabled";
    bool rv = false;

    when_null_trace(cb, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));

    rv = cb->enable_changed(enable);

    set_status(obj, rv ? status : "Error");

exit:
    return;
}

void _sub_enable_changed(UNUSED const char* const sig_name,
                         const amxc_var_t* const data,
                         UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    common_t* c = (common_t*) obj->priv;
    bool is_enabling = GETP_BOOL(data, "parameters.Enable.to");

    when_null_trace(c, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));

    if(is_enabling) {
        common_enable(c);
    } else {
        common_disable(c);
    }

exit:
    return;
}

void _dnsserver_changed(UNUSED const char* const sig_name,
                        const amxc_var_t* const data,
                        UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    common_t* c = (common_t*) obj->priv;

    when_null_trace(c, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));

    if(c->type == DNS_STATIC) {
        common_restart(c);
    }

exit:
    return;
}

void _type_changed(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    common_t* c = (common_t*) obj->priv;

    when_null_trace(c, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));

    common_restart(c);

exit:
    return;
}

static void next_state_handler(common_t* c) {
    bool ret = false;

    SAH_TRACEZ_NOTICE(ME, "Object[%s] is in state[%s(%d)]", c->name, to_state(c->state), c->state);

    switch(c->state) {
    case DNS_NETDEVNAME_QUERY:
        ret = open_netdev_query(c);
        break;
    case DNS_OPTION_QUERY:
        ret = open_option_query(c);
        break;
    case DNS_OPEN_FIREWALL:
        ret = c->cb->open_firewall(c->obj);
        if(ret) {
            next_state(c);
        }
        break;
    case DNS_ENABLED:
        push_new_config(c);
        ret = true;
        break;
    default:
        SAH_TRACEZ_ERROR(ME, "Unknown state %d to execute", c->state);
        break;
    }

    if(!ret) {
        c->state = DNS_ERROR;
        set_status(c->obj, "Error");
    }
}

// Debugging - print events - activate in odl
void _print_event(const char* const sig_name,
                  const amxc_var_t* const data,
                  UNUSED void* const priv) {
    printf("event received - %s\n", sig_name);
    if(data != NULL) {
        printf("Event data = \n");
        fflush(stdout);
        amxc_var_dump(data, STDOUT_FILENO);
    }
}