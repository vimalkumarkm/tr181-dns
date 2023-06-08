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
#include "dm_host.h"
#include "dm_relay.h"
#include "dm_common.h"
#include "netdevname.h"

#include <debug/sahtrace_macros.h>
#include <ipat/ipat.h>

#define ME "host"

#define STRING_EMPTY(X) ((X == NULL) || (*X == '\0'))

static amxd_object_t* host_template(void) {
    return amxd_dm_findf(get_dm(), "DNS.%sHost.", get_prefix());
}

static bool host_remove_host(const char* interface, const char* name) {
    amxc_var_t args;
    amxc_var_t ret;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", name);
    amxc_var_add_key(cstring_t, &args, "interface", interface);

    remove_host(&args, &ret);

    amxc_var_clean(&args);
    amxc_var_clean(&ret);

    return true;
}

static bool host_add_host(const char* interface, const char* name, amxd_object_t* obj) {
    amxd_object_t* templ = amxd_object_get(obj, "IPAddress");
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* ipv4 = NULL;
    amxc_var_t* ipv6 = NULL;
    uint32_t count = 0;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", name);
    amxc_var_add_key(cstring_t, &args, "interface", interface);
    ipv4 = amxc_var_add_key(amxc_llist_t, &args, "ipv4_addresses", NULL);
    ipv6 = amxc_var_add_key(amxc_llist_t, &args, "ipv6_addresses", NULL);

    amxd_object_for_each(instance, it, templ) {
        amxd_object_t* ipaddress_obj = amxc_container_of(it, amxd_object_t, it);
        const char* ip_address = object_da_string(ipaddress_obj, "IPAddress");
        int family = AF_INET_INVALID;

        family = ipat_text_family(ip_address);
        if(family == AF_INET_INVALID) {
            continue;
        }

        amxc_var_add(cstring_t, family == AF_INET ? ipv4 : ipv6, ip_address);
        count++;
    }

    if(count > 0) {
        add_host(&args, &ret);
    }

    amxc_var_clean(&args);
    amxc_var_clean(&ret);

    return true;
}

static bool host_remove_host_address(const char* interface, const char* name, const char* ip_address, int family) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* ipv4 = NULL;
    amxc_var_t* ipv6 = NULL;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", name);
    amxc_var_add_key(cstring_t, &args, "interface", interface);
    ipv4 = amxc_var_add_key(amxc_llist_t, &args, "ipv4_addresses", NULL);
    ipv6 = amxc_var_add_key(amxc_llist_t, &args, "ipv6_addresses", NULL);
    amxc_var_add(cstring_t, family == AF_INET ? ipv4 : ipv6, ip_address);

    remove_host_address(&args, &ret);

    amxc_var_clean(&args);
    amxc_var_clean(&ret);

    return true;
}

static bool host_add_host_address(const char* interface, const char* name, const char* ip_address, int family) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* ipv4 = NULL;
    amxc_var_t* ipv6 = NULL;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", name);
    amxc_var_add_key(cstring_t, &args, "interface", interface);
    ipv4 = amxc_var_add_key(amxc_llist_t, &args, "ipv4_addresses", NULL);
    ipv6 = amxc_var_add_key(amxc_llist_t, &args, "ipv6_addresses", NULL);
    amxc_var_add(cstring_t, family == AF_INET ? ipv4 : ipv6, ip_address);

    add_host(&args, &ret);

    amxc_var_clean(&args);
    amxc_var_clean(&ret);

    return true;
}

static int host_netdevname_cb(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    amxc_var_t* data = (amxc_var_t*) priv;
    const char* to = GET_CHAR(data, "to");
    const char* from = GET_CHAR(data, "from");
    const char* name = object_da_string(mobject, "Name");

    if(!string_empty(from)) {
        host_remove_host(from, name);
    }
    if(!string_empty(to)) {
        host_add_host(to, name, mobject);
    }

    return 0;
}

void _host_netdevname_changed(UNUSED const char* const sig_name,
                              const amxc_var_t* const data,
                              UNUSED void* const priv) {
    amxc_string_t expr;
    const char* tr181_interface = GET_CHAR(data, "tr181_interface");
    amxd_object_t* templ = host_template();

    when_null_trace(templ, exit, ERROR, "Can't find host template. Is 'prefix_' defined in config section of odl?")

    amxc_string_init(&expr, 0);
    amxc_string_setf(&expr, "[Enable==true && Name!='' && Interface=='%s'].", tr181_interface);
    amxd_object_for_all(templ, amxc_string_get(&expr, 0), host_netdevname_cb, (void*) data);
    amxc_string_clean(&expr);
exit:
    return;
}

static void new_host(amxd_object_t* obj, bool backend_add_host) {
    const char* tr181_interface = object_da_string(obj, "Interface");
    const char* interface = NULL;
    const char* name = object_da_string(obj, "Name");
    bool is_enabled = amxd_object_get_value(bool, obj, "Enable", NULL);

    when_str_empty_trace(tr181_interface, exit, ERROR, "Host's Interface is empty");
    query_netdevname(tr181_interface, &interface);
    when_str_empty_trace(interface, exit, ERROR, "Host is waiting for netdevname");
    when_false_trace(is_enabled, exit, ERROR, "Host is disabled");
    when_str_empty_trace(name, exit, ERROR, "Host's Name is empty");

    if(backend_add_host) {
        host_add_host(interface, name, obj);
    }
exit:
    return;
}

void _host_added(UNUSED const char* const sig_name,
                 const amxc_var_t* const data,
                 UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* obj = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));
    const char* origin = GETP_CHAR(data, "parameters.Origin");

    if(!STRING_EMPTY(origin) && (strcmp(origin, "Static") != 0)) {
        amxd_object_set_attr(obj, amxd_oattr_persistent, false);
    }

    new_host(obj, false); // backend will add host when there are IPAddress instance-added events

    return;
}

void _host_removed(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxc_var_t args;
    amxc_var_t ret;
    const char* tr181_interface = GETP_CHAR(data, "parameters.Interface");
    const char* interface = NULL;
    const char* name = GETP_CHAR(data, "parameters.Name");
    bool was_enabled = GETP_BOOL(data, "parameters.Enable");

    amxc_var_init(&args);
    amxc_var_init(&ret);

    when_str_empty_trace(tr181_interface, exit, INFO, "Host's Interface was empty");
    close_query_netdevname(tr181_interface);
    when_false_trace(was_enabled, exit, INFO, "Host was not enabled");
    when_str_empty_trace(name, exit, INFO, "Host's Name was empty");
    interface = get_netdevname(tr181_interface);
    when_str_empty_trace(interface, exit, INFO, "Host was waiting for netdevname");

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", name);
    amxc_var_add_key(cstring_t, &args, "interface", interface);

    remove_host(&args, &ret);
exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

void _host_name_changed(UNUSED const char* const sig_name,
                        const amxc_var_t* const data,
                        UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    amxc_var_t* param = GETP_ARG(data, "parameters.Name");
    const char* to = GET_CHAR(param, "to");
    const char* from = GET_CHAR(param, "from");
    const char* tr181_interface = object_da_string(obj, "Interface");
    const char* interface = NULL;
    bool is_enabled = amxd_object_get_value(bool, obj, "Enable", NULL);

    when_false_trace(is_enabled, exit, INFO, "Host is disabled");
    when_str_empty_trace(tr181_interface, exit, INFO, "Host's Interface is empty");
    interface = get_netdevname(tr181_interface);
    when_str_empty_trace(interface, exit, INFO, "Host is waiting for netdevname");

    if(!string_empty(from)) {
        host_remove_host(interface, from);
    }
    if(!string_empty(to)) {
        host_add_host(interface, to, obj);
    }

exit:
    return;
}

void _host_interface_changed(UNUSED const char* const sig_name,
                             UNUSED const amxc_var_t* const data,
                             UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    amxc_var_t* param = GETP_ARG(data, "parameters.Interface");
    const char* to = GET_CHAR(param, "to");
    const char* from = GET_CHAR(param, "from");
    const char* name = object_da_string(obj, "Name");
    bool is_enabled = amxd_object_get_value(bool, obj, "Enable", NULL);

    when_false_trace(is_enabled, exit, INFO, "Host is disabled");
    when_str_empty_trace(name, exit, INFO, "Host's Name is empty");

    if(!string_empty(from)) {
        const char* interface = get_netdevname(from);
        if(!string_empty(interface)) {
            host_remove_host(interface, name);
            close_query_netdevname(from);
        }
    }
    if(!string_empty(to)) {
        const char* interface = NULL;
        query_netdevname(to, &interface);
        if(!string_empty(interface)) {
            host_add_host(interface, name, obj);
        }
    }
exit:
    return;
}

void _host_enable_changed(UNUSED const char* const sig_name,
                          const amxc_var_t* const data,
                          UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    const char* name = object_da_string(obj, "Name");
    const char* tr181_interface = object_da_string(obj, "Interface");
    const char* interface = NULL;
    bool is_enabling = GETP_BOOL(data, "parameters.Enable.to");

    when_str_empty_trace(name, exit, INFO, "Host's Name is empty");
    when_str_empty_trace(tr181_interface, exit, INFO, "Host's Interface is empty");
    interface = get_netdevname(tr181_interface);
    when_str_empty_trace(interface, exit, INFO, "Host is waiting for netdevname");

    if(is_enabling) {
        host_add_host(interface, name, obj);
    } else {
        host_remove_host(interface, name);
    }
exit:
    return;
}

void _host_address_added(UNUSED const char* const sig_name,
                         const amxc_var_t* const data,
                         UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* ipaddress_obj = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));
    amxd_object_t* host_obj = amxd_object_findf(ipaddress_obj, ".^.^");
    const char* tr181_interface = object_da_string(host_obj, "Interface");
    const char* interface = NULL;
    const char* name = object_da_string(host_obj, "Name");
    const char* ip_address = GETP_CHAR(data, "parameters.IPAddress");
    bool is_enabled = amxd_object_get_value(bool, host_obj, "Enable", NULL);
    int family = AF_INET_INVALID;

    when_false_trace(is_enabled, exit, INFO, "Host is disabled");
    when_str_empty_trace(name, exit, ERROR, "Host's Name is empty");
    when_str_empty_trace(tr181_interface, exit, ERROR, "Host's Interface is empty");
    interface = get_netdevname(tr181_interface);
    when_str_empty_trace(interface, exit, INFO, "Host is waiting for netdevname");
    family = ipat_text_family(ip_address);
    when_false_trace(family != AF_INET_INVALID, exit, ERROR, "Invalid IPAddress '%s'", ip_address);

    host_add_host_address(interface, name, ip_address, family);
exit:
    return;
}

void _host_address_removed(UNUSED const char* const sig_name,
                           const amxc_var_t* const data,
                           UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* host_obj = amxd_object_findf(templ, ".^");
    const char* tr181_interface = object_da_string(host_obj, "Interface");
    const char* interface = NULL;
    const char* name = object_da_string(host_obj, "Name");
    const char* ip_address = GETP_CHAR(data, "parameters.IPAddress");
    int family = AF_INET_INVALID;
    bool is_enabled = amxd_object_get_value(bool, host_obj, "Enable", NULL);

    when_null_trace(host_obj, exit, INFO, "Host instance not found, most likely it was removed");
    when_false_trace(is_enabled, exit, INFO, "Host is disabled");
    when_str_empty_trace(name, exit, ERROR, "Host's Name is empty");
    when_str_empty_trace(tr181_interface, exit, ERROR, "Host's Interface is empty");
    interface = get_netdevname(tr181_interface);
    when_str_empty_trace(interface, exit, INFO, "Host is waiting for netdevname");
    family = ipat_text_family(ip_address);
    when_false_trace(family != AF_INET_INVALID, exit, ERROR, "Invalid IPAddress '%s'", ip_address);

    host_remove_host_address(interface, name, ip_address, family);
exit:
    return;
}

void _host_address_changed(UNUSED const char* const sig_name,
                           const amxc_var_t* const data,
                           UNUSED void* const priv) {
    amxd_object_t* ipaddress_obj = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* host_obj = amxd_object_findf(ipaddress_obj, ".^.^");
    amxc_var_t* param = GETP_ARG(data, "parameters.IPAddress");
    const char* to = GET_CHAR(param, "to");
    const char* from = GET_CHAR(param, "from");
    const char* tr181_interface = object_da_string(host_obj, "Interface");
    const char* interface = NULL;
    const char* name = object_da_string(host_obj, "Name");
    bool is_enabled = amxd_object_get_value(bool, host_obj, "Enable", NULL);

    when_false_trace(is_enabled, exit, INFO, "Host is disabled");
    when_str_empty_trace(name, exit, ERROR, "Host's Name is empty");
    when_str_empty_trace(tr181_interface, exit, ERROR, "Host's Interface is empty");
    interface = get_netdevname(tr181_interface);
    when_str_empty_trace(interface, exit, INFO, "Host is waiting for netdevname");

    if(!string_empty(from)) {
        int family = ipat_text_family(from);
        if(family != AF_INET_INVALID) {
            host_remove_host_address(interface, name, from, family);
        }
    }
    if(!string_empty(to)) {
        int family = ipat_text_family(to);
        if(family != AF_INET_INVALID) {
            host_add_host_address(interface, name, to, family);
        }
    }
exit:
    return;
}

void hosts_start(void) {
    amxd_object_for_each(instance, it, host_template()) {
        amxd_object_t* obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        new_host(obj, true);
    }
}