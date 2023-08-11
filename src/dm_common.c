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
#include "dm_relay.h"
#include "dhcpoption.h"
#include "netdevname.h"

#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>

#define ME "dns"

typedef enum {
    DNS_INIT = 0,
    DNS_DISABLED,
    DNS_ENABLED,
    DNS_ENABLED_ERROR,
    DNS_ERROR,
} dns_states_t;

typedef struct {
    char* name;
    char* old_tr181_interface;
    dns_states_t state;
    dns_type_t type;
    dns_handlers_t* cb;
    amxd_object_t* obj;
} common_t;

static void disable(common_t* c, bool update_status) {
    c->cb->disable(c->obj);
    if(update_status) {
        set_status(c->obj, ERROR);
    }
}

static bool enable(common_t* c) {
    bool rv = false;

    rv = c->cb->enable(c->obj);
    set_status(c->obj, rv ? ENABLED : ERROR);
    return rv;
}

static void common_disable(common_t* c, bool update_status) {
    bool was_enabled = c->state == DNS_ENABLED || c->state == DNS_ENABLED_ERROR;

    when_true(c->state == DNS_DISABLED, skip_status);

    SAH_TRACEZ_INFO(ME, "Object[%s] is about to be disabled", c->name);

    if(c->type != DNS_STATIC) {
        const char* dnsserver = object_da_string(c->obj, "DNSServer");
        const char* type = object_da_string(c->obj, "Type");

        if(!string_empty(dnsserver)) {
            c->cb->push_dnsserver_to_pool(c->old_tr181_interface, type, dnsserver);
            set_dnsserver(c->name, "");
        }
        close_query_dnsservers(c->old_tr181_interface, type);
    }

    close_query_netdevname(c->old_tr181_interface);

    c->state = DNS_DISABLED;

    if(was_enabled) {
        disable(c, false);
    }

    if(update_status) {
        set_status(c->obj, DISABLED);
    }
skip_status:
    FREE(c->old_tr181_interface);
}

static void common_enable(common_t* c) {
    bool is_enabled = amxd_object_get_value(bool, c->obj, "Enable", NULL);
    const char* type = object_da_string(c->obj, "Type");
    bool rv = false;

    FREE(c->old_tr181_interface);
    c->old_tr181_interface = amxd_object_get_value(cstring_t, c->obj, "Interface", NULL); // must be a copy, can't use memory of data model, otherwise we close the wrong queries in common_disable

    when_false(is_enabled, skip_status);

    SAH_TRACEZ_INFO(ME, "Object[%s] is about to be enabled", c->name);

    when_true_trace(string_empty(c->old_tr181_interface), exit, INFO,
                    "Object[%s] is waiting for Interface to be enabled", c->name);

    if(c->type == DNS_STATIC) {
        const char* server = object_da_string(c->obj, "DNSServer");
        when_str_empty_trace(server, exit, INFO, "Object[%s] is waiting for DNSServer to be enabled", c->name);
    }

    query_netdevname(c->old_tr181_interface, NULL);

    if(c->type != DNS_STATIC) {
        char* dnsserver = NULL;
        query_dnsservers(c->old_tr181_interface, type);
        dnsserver = c->cb->take_dnsserver_from_pool(c->old_tr181_interface, type);
        set_dnsserver(c->name, dnsserver == NULL ? "" : dnsserver);
        free(dnsserver);
    }

    enable(c);
    c->state = DNS_ENABLED;
    rv = true;

exit:
    if(!rv) {
        set_status(c->obj, ERROR);
    }
skip_status:
    return;
}

static void common_restart(common_t* c) {
    common_disable(c, false);
    common_enable(c);
}

static int common_dnsservers_cb(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    common_t* c = (common_t*) mobject->priv;
    const amxc_var_t* const data = (const amxc_var_t* const) priv;
    const char* tr181_interface = GET_CHAR(data, "tr181_interface");
    const char* type = GET_CHAR(data, "type");
    const char* from = object_da_string(mobject, "DNSServer");
    const char* to = NULL;
    char* dnsserver = NULL;
    bool is_empty = false;

    when_null(c, exit);
    when_false(c->state >= DNS_ENABLED, exit); // still in common_enable()

    dnsserver = c->cb->take_dnsserver_from_pool(tr181_interface, type);
    to = (dnsserver == NULL) ? "" : dnsserver;
    is_empty = string_empty(to);

    if(!string_empty(from)) {
        disable(c, is_empty);
    }

    set_dnsserver(c->name, to);

    if(!is_empty) {
        enable(c);
    }

exit:
    free(dnsserver);
    return 0;
}

void _common_dnsservers_changed(UNUSED const char* const sig_name,
                                const amxc_var_t* const data,
                                UNUSED void* const priv) {
    amxc_string_t expr;
    const char* tr181_interface = GET_CHAR(data, "tr181_interface");
    const char* type = GET_CHAR(data, "type");

    amxc_string_init(&expr, 0);
    amxc_string_setf(&expr, "[Enable==true && Interface=='%s' && Type=='%s'].", tr181_interface, type);
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding."), amxc_string_get(&expr, 0), common_dnsservers_cb, (void*) data);
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.Client.Server."), amxc_string_get(&expr, 0), common_dnsservers_cb, (void*) data);
    amxc_string_prependf(&expr, "*.Forwarding.");
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.%sForwardZone.", get_prefix()), amxc_string_get(&expr, 0), common_dnsservers_cb, (void*) data);
    amxc_string_clean(&expr);
}

static int common_netdevname_cb(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    common_t* c = (common_t*) mobject->priv;
    const amxc_var_t* const data = (const amxc_var_t* const) priv;
    bool is_empty = false;

    when_null(c, exit);
    when_false(c->state >= DNS_ENABLED, exit); // still in common_enable()

    is_empty = string_empty(GET_CHAR(data, "to"));

    if(!string_empty(GET_CHAR(data, "from"))) {
        disable(c, is_empty);
    }
    if(!is_empty) {
        enable(c);
    }

exit:
    return 0;
}

void _common_netdevname_changed(UNUSED const char* const sig_name,
                                const amxc_var_t* const data,
                                UNUSED void* const priv) {
    amxc_string_t expr;
    const char* tr181_interface = GET_CHAR(data, "tr181_interface");

    amxc_string_init(&expr, 0);
    amxc_string_setf(&expr, "[Enable==true && Interface=='%s'].", tr181_interface);
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding."), amxc_string_get(&expr, 0), common_netdevname_cb, (void*) data);
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.Client.Server."), amxc_string_get(&expr, 0), common_netdevname_cb, (void*) data);
    amxc_string_prependf(&expr, "*.Forwarding.");
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.%sForwardZone.", get_prefix()), amxc_string_get(&expr, 0), common_netdevname_cb, (void*) data);
    amxc_string_clean(&expr);
}

bool common_new(amxd_object_t* obj, dns_handlers_t* handlers) {
    common_t* c = NULL;
    const char* type = object_da_string(obj, "Type");

    c = calloc(1, sizeof(*c));
    when_null(c, exit);

    c->obj = obj;
    c->cb = handlers;
    c->name = amxd_object_get_path(obj, AMXD_OBJECT_NAMED);
    obj->priv = c;

    c->type = to_type(type);
    when_false_trace(c->type != DNS_TYPE_ERROR, exit, ERROR, "Object[%s] failed to set type[%s]", c->name, type);

    common_enable(c);

exit:
    return c != NULL;
}

static void common_destroy(common_t** c) {
    when_null(c, exit);
    when_null(*c, exit);

    common_disable(*c, false);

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
    status_t status = enable ? ENABLED : DISABLED;
    bool rv = false;

    when_null_trace(cb, exit, ERROR, "Object[%s] should have private data", amxd_object_get_name(obj, AMXD_OBJECT_NAMED));

    rv = cb->enable_changed(enable);

exit:
    set_status(obj, rv ? status : ERROR);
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
        common_disable(c, true);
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
