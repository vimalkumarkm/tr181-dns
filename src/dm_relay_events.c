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

static amxd_object_t* cache_object = NULL;

static bool relay_enable(amxd_object_t* obj);
static void relay_disable(amxd_object_t* obj);

static dns_handlers_t relay_handlers = {
    .enable = relay_enable,
    .disable = relay_disable,
    .enable_changed = enable_changed,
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

bool private_server_info(amxc_var_t* server) {
    amxd_object_t* forwarding = NULL;
    amxd_status_t status = amxd_status_unknown_error;
    amxc_var_t params;
    const char* ipaddr = NULL;
    const char* tag = NULL;
    const char* netdevname = "";
    const char* tr181_interface = NULL;
    bool rv = false;

    amxc_var_init(&params);

    forwarding = amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding.%s.", GET_CHAR(server, "name"));
    when_null_trace(forwarding, exit, ERROR, "object '%s' not found", GET_CHAR(server, "name"));

    status = amxd_object_get_params(forwarding, &params, amxd_dm_access_protected);
    when_false_trace(status == amxd_status_ok, exit, ERROR, "Failed to access parameters: %d", status);

    tr181_interface = GET_CHAR(&params, "Interface");
    if(!string_empty(tr181_interface)) {
        netdevname = get_netdevname(tr181_interface);
        when_str_empty_trace(netdevname, exit, INFO, "Wait for netdevname");
    }

    ipaddr = GET_CHAR(&params, "DNSServer");
    when_str_empty_trace(ipaddr, exit, INFO, "Wait for DNSServer");

    amxc_var_add_key(cstring_t, server, "server", ipaddr);
    amxc_var_add_key(cstring_t, server, "interface", netdevname); // needed for mod-dns-uci (dnsmasq)
    tag = GET_CHAR(&params, "Tag");                               // for backwards compatibility reason. should be removed
    amxc_var_add_key(cstring_t, server, "tag", string_empty(tag) ? "" : tag);
    amxc_var_add_key(bool, server, "enable", GET_BOOL(&params, "Enable"));
    rv = true;
exit:
    amxc_var_clean(&params);
    return rv;
}

static bool relay_enable(amxd_object_t* obj) {
    amxc_var_t* args = NULL;
    amxc_var_t ret;
    int amxm_rv = -1;
    bool rv = false;
    const char* name = amxd_object_get_name(obj, AMXD_OBJECT_NAMED);

    amxc_var_new(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(args, AMXC_VAR_ID_HTABLE);

    amxc_var_add_key(cstring_t, args, "name", name);
    when_false(private_server_info(args), exit); // for backward compatibility, info is still added here (it is also added if core's set-server is called)

    amxm_rv = add_server(args, &ret, true);
    when_false_trace(amxm_rv == 0, exit, INFO, "Failed to add server '%s'", GET_CHAR(args, "name"));

    rv = true;

exit:
    amxc_var_delete(&args);
    amxc_var_clean(&ret);
    return rv;
}

void relay_enable_all(void) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* list = NULL;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    list = amxc_var_add_key(amxc_htable_t, &args, "servers", NULL);

    amxd_object_for_each(instance, it, amxd_dm_findf(get_dm(), "%s", "DNS.Relay.Forwarding.")) {
        amxd_object_t* forwarding = amxc_container_of(it, amxd_object_t, it);
        amxc_var_t* server = NULL;
        const char* name = NULL;

        name = amxd_object_get_name(forwarding, AMXD_OBJECT_NAMED);
        server = amxc_var_add_key(amxc_htable_t, list, name, NULL);
        amxc_var_add_key(cstring_t, server, "name", name);
        if(!private_server_info(server)) {
            SAH_TRACEZ_INFO(ME, "remove '%s' from set-server args", name);
            amxc_var_delete(&server);
        }
    }

    amxc_var_add_key(uint32_t, &args, "timeout", 0);
    amxc_var_add_key(uint32_t, &args, "repeat", 0);

    if(sahTraceZoneLevel(sahTraceGetZone(ME)) >= TRACE_LEVEL_INFO) {
        SAH_TRACEZ_INFO(ME, "set-server args:");
        amxc_var_log(&args);
    }

    // potentially a reconfiguration of backend for each object so use set-server instead of add-server
    set_server(&args, &ret, false);

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

static void relay_disable(amxd_object_t* obj) {
    amxc_var_t args;
    amxc_var_t ret;
    int rv = -1;
    const char* name = amxd_object_get_name(obj, AMXD_OBJECT_NAMED);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    amxc_var_add_key(cstring_t, &args, "name", name);

    rv = remove_server(&args, &ret, true);
    when_false_trace(rv == 0, exit, INFO, "Failed to disable '%s'", name);
exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

void update_cache_object(amxd_object_t* object) {
    if(cache_object == object) {
        uint32_t ttl_max = 86400;
        uint32_t ttl_min = 0;
        uint32_t cache_size = 0;
        uint32_t old_ttl_max = amxd_object_get_value(uint32_t, object, "CacheMaxTTL", NULL);
        uint32_t old_ttl_min = amxd_object_get_value(uint32_t, object, "CacheMinTTL", NULL);
        uint32_t old_cache_size = amxd_object_get_value(uint32_t, object, "CacheSize", NULL);

        cache_object = NULL;
        amxd_object_for_each(instance, it, amxd_object_get_parent(object)) {
            amxd_object_t* next_object = amxc_llist_it_get_data(it, amxd_object_t, it);
            if(next_object != object) {
                cache_object = next_object;
                break;
            }
        }

        if(cache_object != NULL) {
            ttl_max = amxd_object_get_value(uint32_t, cache_object, "CacheMaxTTL", NULL);
            ttl_min = amxd_object_get_value(uint32_t, cache_object, "CacheMinTTL", NULL);
            cache_size = amxd_object_get_value(uint32_t, cache_object, "CacheSize", NULL);
        }

        if((ttl_max != old_ttl_max) ||
           (ttl_min != old_ttl_min) ||
           (cache_size != old_cache_size)) {
            if(cache_object != NULL) {
                SAH_TRACEZ_INFO(ME, "Limitation: cache is configured with instance[%s]", amxd_object_get_name(cache_object, AMXD_OBJECT_NAMED));
            } else {
                SAH_TRACEZ_INFO(ME, "Limitation: cache is disabled");
            }
            set_cache(cache_size, ttl_max, ttl_min);
        }
    }
}

static void config_init(amxd_object_t* object) {
    relay_config_t* config = NULL;
    const char* tr181_interface = object_da_string(object, "Interface");
    const char* interface = NULL;

    when_false(object->priv == NULL, exit);
    object->priv = config = (relay_config_t*) calloc(1, sizeof(relay_config_t));
    when_null(object->priv, exit);

    /* For now don't configure cache per lan interface.
       Warn if more then one cache configuration.
     */
    if(cache_object == NULL) {
        uint32_t ttl_max = amxd_object_get_value(uint32_t, object, "CacheMaxTTL", NULL);
        uint32_t ttl_min = amxd_object_get_value(uint32_t, object, "CacheMinTTL", NULL);
        uint32_t cache_size = amxd_object_get_value(uint32_t, object, "CacheSize", NULL);
        cache_object = object;
        SAH_TRACEZ_INFO(ME, "Limitation: cache is configured with instance[%s]", amxd_object_get_name(cache_object, AMXD_OBJECT_NAMED));
        set_cache(cache_size, ttl_max, ttl_min);
    } else {
        SAH_TRACEZ_WARNING(ME, "Limitation: ignoring cache configuration of instance[%s]", amxd_object_get_name(object, AMXD_OBJECT_NAMED));
    }

    when_str_empty_trace(tr181_interface, exit, INFO, "Interface is empty");

    open_firewall(tr181_interface, &config->firewall);

    query_netdevname(tr181_interface, &interface);
    when_str_empty_trace(interface, exit, INFO, "Waiting for netdevname");

    add_lan_interface(interface);

exit:
    return;
}

static int netdevname_cb(UNUSED amxd_object_t* object, UNUSED amxd_object_t* mobject, void* priv) {
    const amxc_var_t* const data = (const amxc_var_t* const) priv;
    const char* netdevname = NULL;

    netdevname = GET_CHAR(data, "from");
    if(!string_empty(netdevname)) {
        remove_lan_interface(netdevname);
    }
    netdevname = GET_CHAR(data, "to");
    if(!string_empty(netdevname)) {
        add_lan_interface(netdevname);
    }

    return 0;
}

void _lan_interface_netdevname_changed(UNUSED const char* const sig_name,
                                       const amxc_var_t* const data,
                                       UNUSED void* const priv) {
    amxc_string_t expr;
    const char* tr181_interface = GET_CHAR(data, "tr181_interface");

    amxc_string_init(&expr, 0);
    amxc_string_setf(&expr, "[Interface=='%s'].", tr181_interface);
    amxd_object_for_all(relay_config_template(), amxc_string_get(&expr, 0), netdevname_cb, (void*) data);
    amxc_string_clean(&expr);
}

void _config_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* object = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));

    config_init(object);
}

void _config_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxd_object_t* object = amxd_dm_signal_get_object(get_dm(), data);
    amxc_var_t* params = GET_ARG(data, "parameters");
    amxc_var_t* var = NULL;
    relay_config_t* config = (relay_config_t*) object->priv;

    when_null_trace(config, exit, ERROR, "priv data is NULL");

    if(cache_object == object) {
        amxc_var_t* var2 = NULL;
        amxc_var_t* var3 = NULL;

        var = GET_ARG(params, "CacheSize");
        var2 = GET_ARG(params, "CacheMinTTL");
        var3 = GET_ARG(params, "CacheMaxTTL");
        if((var != NULL) ||
           (var2 != NULL) ||
           (var3 != NULL)) {
            uint32_t cache_size = amxd_object_get_value(uint32_t, object, "CacheSize", NULL);
            uint32_t ttl_min = amxd_object_get_value(uint32_t, object, "CacheMinTTL", NULL);
            uint32_t ttl_max = amxd_object_get_value(uint32_t, object, "CacheMaxTTL", NULL);
            set_cache(cache_size, ttl_max, ttl_min);
        }
    }

    var = GET_ARG(params, "Interface");
    if(var != NULL) {
        const char* from = GET_CHAR(var, "from");
        const char* to = GET_CHAR(var, "to");

        open_firewall(to, &config->firewall);

        if(!string_empty(from)) {
            const char* interface = get_netdevname(from);
            if(!string_empty(interface)) {
                remove_lan_interface(interface);
            }
            close_query_netdevname(from);
        }

        if(!string_empty(to)) {
            const char* interface = NULL;
            query_netdevname(to, &interface);
            if(!string_empty(interface)) {
                add_lan_interface(interface);
            }
        }
    }
exit:
    return;
}

amxd_status_t _FlushCache(UNUSED amxd_object_t* object,
                          UNUSED amxd_function_t* func,
                          UNUSED amxc_var_t* args,
                          UNUSED amxc_var_t* ret) {
    return flush_cache() ? amxd_status_ok : amxd_status_unknown_error;
}

void relay_start(void) {
    amxd_object_t* forwarding = forwarding_template();
    amxd_object_t* pp = amxd_object_get_parent(forwarding);
    amxc_var_t* options = NULL;
    bool enable = false;

    amxd_object_for_each(instance, it, relay_config_template()) {
        amxd_object_t* object = amxc_llist_it_get_data(it, amxd_object_t, it);
        config_init(object);
    }

    options = GETP_ARG(get_config(), "modules.failover-options"); // leaving this in for backward compatibility
    if(options != NULL) {
        SAH_TRACEZ_INFO(ME, "load modules.failover-options");
        set_options(failover_shared_object_name(), "failover", options);
    }

    options = GETP_ARG(get_config(), "modules.dns-options");
    if(options != NULL) {
        SAH_TRACEZ_INFO(ME, "load modules.dns-options");
        set_options("dns", "dns", options);
    }

    pp->priv = &relay_handlers; // for DNS.Relay.Enable on-change event handler

    amxd_object_for_each(instance, it2, forwarding) {
        amxd_object_t* obj = amxc_llist_it_get_data(it2, amxd_object_t, it);
        common_new(obj, &relay_handlers);
    }

    enable = amxd_object_get_value(bool, pp, "Enable", NULL);
    set_status(pp, enable ? ENABLED : DISABLED);
}
