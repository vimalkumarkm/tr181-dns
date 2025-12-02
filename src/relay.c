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
#include "netdevname.h"

#include <amxm/amxm.h>
#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>
#include <ipat/ipat.h>

#define ME "relay"

static amxd_object_t* cache_object = NULL;

static amxd_object_t* relay_get_config_object(void) {
    return cache_object;
}

static bool type_is_ipv4(dns_type_t type) {
    return ((type == DNS_DHCPv4) ||
            (type == DNS_IPCP));
}

static bool dns_mode_is_blocked(const char* dnsmode, const char* expected_value) {
    return ((dnsmode == NULL) ||
            (strcmp(dnsmode, "None") == 0) ||
            ((strcmp(dnsmode, "Any") != 0) && (strcmp(dnsmode, expected_value) != 0))
            );
}

static bool param_is_blocked(amxd_object_t* config_obj, const char* param, const char* expected_value) {
    const char* dnsmode = object_da_string(config_obj, param);
    return dns_mode_is_blocked(dnsmode, expected_value);
}

bool relay_is_blocked(common_t* core) {
    amxd_object_t* config_obj = NULL;
    const char* param = NULL;
    const char* expected_value = NULL;
    const char* dnsmode = NULL;
    bool is_blocked = true;

    if(core->type != CORE_IS_RELAY) {
        SAH_TRACEZ_ERROR(ME, "%s type %d is not blockable by this function", core->name, core->type);
        is_blocked = false;
        goto exit;
    }

    config_obj = relay_get_config_object();
    if(config_obj == NULL) {
        SAH_TRACEZ_INFO(ME, "%s failed to find config object", core->name);
        is_blocked = false; // I allow it because object DNS.Relay.${global_vendor_prefix_}Config has a vendor prefix.
        goto exit;
    }

    when_true(core->origin == DNS_TYPE_ERROR, exit);

    if((core->origin == DNS_STATIC) || (core->origin == DNS_3GPP_NAS)) {
        const char* ipaddr = NULL;
        int ipaddr_family = AF_INET_INVALID;

        expected_value = (core->origin == DNS_STATIC) ? "Static" : "Dynamic";
        ipaddr = object_da_string(core->obj, "DNSServer");
        if(core->origin == DNS_3GPP_NAS) {
            when_str_empty_status(ipaddr, exit,
                                  is_blocked = param_is_blocked(config_obj, "DNSMode", expected_value) &&
                                      param_is_blocked(config_obj, "IPv6DNSMode", expected_value));
        } else {
            when_str_empty_trace(ipaddr, exit, ERROR, "%s misconfigured because DSNServer is empty", core->name);
        }

        ipaddr_family = ipat_text_family(ipaddr);
        when_false_trace(ipaddr_family, exit, ERROR, "%s is misconfigured because bad value of DNSServer", core->name);

        param = (ipaddr_family == AF_INET) ? "DNSMode" : "IPv6DNSMode";
    } else {
        expected_value = "Dynamic";
        param = type_is_ipv4(core->origin) ? "DNSMode" : "IPv6DNSMode";
    }

    dnsmode = object_da_string(config_obj, param);

    is_blocked = dns_mode_is_blocked(dnsmode, expected_value);
    when_true_trace(is_blocked, exit, INFO, "%s is blocked because %s (%s != %s)", core->name, param, dnsmode, expected_value);

exit:
    return is_blocked;
}

/**
 * This function will identify if the server is ready to be registered and provides the info to do so.
 * @param name the identifier for the server
 * @param server_info variant that will be used to store the server's private info.
 * @return true to indicate the server may be registered and its info is added to the variant, else false and the server should not be registered
 */
bool add_private_server_info_if_valid(const char* name, amxc_var_t* server_info) {
    amxd_object_t* forwarding = NULL;
    amxd_status_t status = amxd_status_unknown_error;
    amxc_var_t params;
    common_t* core = NULL;
    amxc_string_t ipaddr;
    const char* tag = NULL;
    const char* netdevname = "";
    const char* tr181_interface = NULL;
    bool rv = false;

    uint32_t common = IPAT_TYPE_NONE;
    uint32_t family = IPAT_TYPE_NONE;
    ipat_t ip = IPAT_INITIALIZE;

    amxc_var_init(&params);
    amxc_string_init(&ipaddr, 0);

    when_str_empty(name, exit);

    forwarding = amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding.%s.", name);
    when_null_trace(forwarding, exit, ERROR, "object '%s' not found", name);

    when_null_trace(forwarding->priv, exit, ERROR, "object %s has no private data", name);
    core = (common_t*) forwarding->priv;
    when_true_trace(core->is_blocked, exit, INFO, "object %s is blocked", name);

    status = amxd_object_get_params(forwarding, &params, amxd_dm_access_protected);
    when_false_trace(status == amxd_status_ok, exit, ERROR, "Failed to access parameters: %d", status);

    when_false_trace(GET_BOOL(&params, "Enable"), exit, INFO, "object %s is disabled", name); // note: using the DM because core->is_enabled might be in transition to false (if mod_dns-retry calls this function in response of a call to mod_dns-retry's remove-server api by us)

    tr181_interface = GET_CHAR(&params, "Interface");
    if(!STRING_EMPTY(tr181_interface)) {
        netdevname = core->netdevname;
        when_str_empty_trace(netdevname, exit, INFO, "Wait for netdevname");
    }

    when_str_empty_trace(GET_CHAR(&params, "DNSServer"), exit, INFO, "Wait for DNSServer");
    amxc_string_setf(&ipaddr, "%s", GET_CHAR(&params, "DNSServer"));

    // Check if ip address is link local. If so append the interfacename to it.
    ipat_pton(&ip, AF_INET6, amxc_string_get(&ipaddr, 0));
    common = ipat_type(&ip, &family);
    if(common & IPAT_TYPE_LINKLOCAL && family & IPAT_TYPE_IPV6_LLA) {
        amxc_string_appendf(&ipaddr, "%%%s", netdevname);
    }

    amxc_var_add_key(cstring_t, server_info, "server", amxc_string_get(&ipaddr, 0));
    amxc_var_add_key(cstring_t, server_info, "interface", netdevname); // needed for mod-dns-uci (dnsmasq)
    tag = GET_CHAR(&params, "Tag");                                    // for backwards compatibility reason. should be removed
    amxc_var_add_key(cstring_t, server_info, "tag", STRING_EMPTY(tag) ? "" : tag);
    amxc_var_add_key(bool, server_info, "enable", true);               // because of the parameter-condition-check Enable==true earlier, it can only be true here
    amxc_var_add_key(cstring_t, server_info, "name", name);
    rv = true;
exit:
    amxc_string_clean(&ipaddr);
    amxc_var_clean(&params);
    return rv;
}

static bool add_object_path_to_args(amxd_object_t* obj, amxc_var_t* args) {
    amxc_var_t* var = NULL;
    char* path = NULL;
    bool rv = false;

    path = amxd_object_get_path(obj, AMXD_OBJECT_INDEXED | AMXD_OBJECT_TERMINATE);
    when_str_empty(path, exit);

    var = amxc_var_add_new_key(args, "path");
    when_null_trace(var, exit, ERROR, "failed to add key");
    when_failed_trace(amxc_var_push(cstring_t, var, path), exit, ERROR, "failed to push string");
    path = NULL; // should not be freed at end of scope of this function (var is the new owner)

    rv = true;

exit:
    free(path);
    return rv;
}

bool relay_enable(common_t* core) {
    amxc_var_t* args = NULL;
    amxc_var_t ret;
    int amxm_rv = -1;
    bool rv = false;

    amxc_var_new(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(args, AMXC_VAR_ID_HTABLE);

    when_false(add_private_server_info_if_valid(core->name, args), exit); // for backward compatibility, info is still added here (it is also added if core's set-server is called)
    when_false(add_object_path_to_args(core->obj, args), exit);           // add object path for failover module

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
        common_t* core = (common_t*) forwarding->priv;
        amxc_var_t* server = NULL;
        const char* name = NULL;

        name = amxd_object_get_name(forwarding, AMXD_OBJECT_NAMED);
        server = amxc_var_add_key(amxc_htable_t, list, name, NULL);
        if(!add_private_server_info_if_valid(name, server)) {
            SAH_TRACEZ_INFO(ME, "remove '%s' from set-server args", name);
            amxc_var_delete(&server);
            if(core != NULL) {
                if(!core->is_blocked) {
                    core->is_enabled = false;
                    set_status(core->obj, ERROR);
                } // else is blocked and status will be set already
            }
        } else {
            if(core != NULL) {
                core->is_enabled = true;
                set_status(core->obj, ENABLED);
            }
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

void relay_disable(common_t* core, UNUSED const char* dnsserver) {
    amxc_var_t args;
    amxc_var_t ret;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    amxc_var_add_key(cstring_t, &args, "name", core->name);
    when_false(add_object_path_to_args(core->obj, &args), exit); // add object path for failover module

    rv = remove_server(&args, &ret, true);
    when_false_trace(rv == 0, exit, INFO, "Failed to disable '%s'", core->name);
exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

static void update_cache_object(amxd_object_t* object) {
    if(cache_object == object) {
        cache_object = NULL;
        amxd_object_for_each(instance, it, amxd_object_get_parent(object)) {
            amxd_object_t* next_object = amxc_llist_it_get_data(it, amxd_object_t, it);
            if(next_object != object) {
                cache_object = next_object;
                break;
            }
        }
    }
}

static void update_domain_name(relay_config_t* config) {
    amxd_object_t* conf_obj = NULL;
    when_null_trace(config, exit, ERROR, "Config is NULL");
    conf_obj = config->obj;
    when_null_trace(conf_obj, exit, ERROR, "No object belongs to config");

    if(!STRING_EMPTY(config->netdevname)) {
        const char* domain_name = object_da_string(conf_obj, "DomainName");
        set_domain_name(config->netdevname, domain_name);
    }
exit:
    return;
}

static void config_netdevname_changed(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    relay_config_t* config = (relay_config_t*) priv;
    const char* netdevname = GET_CHAR(result, NULL);
    char* old_netdevname = NULL;

    when_true(strcmp_safe(config->netdevname, netdevname) == 0, exit);

    SAH_TRACEZ_INFO(ME, "%s netdevname query result changed %s -> %s", amxd_object_get_name(config->obj, AMXD_OBJECT_NAMED), config->netdevname, netdevname);

    old_netdevname = config->netdevname;
    config->netdevname = netdevname != NULL ? strdup(netdevname) : NULL;

    if(config->query_netdevname != NULL) {
        remove_lan_interface(old_netdevname);
        add_lan_interface(config->netdevname, config->cache_size, config->ttl_max, config->ttl_min);
        update_domain_name(config);
    }  // else called from openQuery
    free(old_netdevname);
exit:
    return;
}

static void config_iface_changed(relay_config_t* config) {
    const char* iface = NULL;

    if(config->query_netdevname != NULL) {
        remove_lan_interface(config->netdevname);
        CLOSE_QUERY(config->query_netdevname);
        FREE(config->netdevname);
    }

    iface = object_da_string(config->obj, "Interface");
    if(!STRING_EMPTY(iface)) {
        config->query_netdevname = query_netdevname(iface, config_netdevname_changed, config);
        when_null_trace(config->query_netdevname, exit, ERROR, "Failed to open query");
        if(!STRING_EMPTY(config->netdevname)) {
            add_lan_interface(config->netdevname, config->cache_size, config->ttl_max, config->ttl_min);
            update_domain_name(config);
        } // else waiting for query result
    }
exit:
    return;
}

/**
 * @brief Format the correct interface to be used by some functions like set_cache and flush_cache
 *
 *
 * @param[out] object      Object.
 * @param[in]  config      Relay config structure
 *
 * @return @p interface
 */
static const char* get_cache_interface(amxd_object_t* object, relay_config_t* config) {
    const char* interface = NULL;

    when_null(config, exit);

    if(STRING_EMPTY(config->netdevname)) {
        when_null(object, exit);
        interface = GET_CHAR(amxd_object_get_param_value(object, "Alias"), NULL); //Some interfaces like 'lo' don't have a netdevname queried but the Alias is the same as the netdevname
    } else {
        interface = config->netdevname;
    }

exit:
    return interface;
}

static void config_init(amxd_object_t* object) {
    relay_config_t* config = NULL;
    const char* tr181_interface = object_da_string(object, "Interface");
    const char* cache_interface = NULL;

    when_null(object, exit);
    when_false(object->priv == NULL, exit);
    config = (relay_config_t*) calloc(1, sizeof(relay_config_t));
    object->priv = config;
    when_null(object->priv, exit);
    config->obj = object;

    if(cache_object == NULL) {
        cache_object = object;
    }

    config->ttl_max = amxd_object_get_value(uint32_t, object, "CacheMaxTTL", NULL);
    config->ttl_min = amxd_object_get_value(uint32_t, object, "CacheMinTTL", NULL);
    config->cache_size = amxd_object_get_value(uint32_t, object, "CacheSize", NULL);

    when_str_empty_trace(tr181_interface, exit, INFO, "Interface is empty");

    open_firewall(tr181_interface, &config->firewall);

    config_iface_changed(config);

    cache_interface = get_cache_interface(object, config);
    set_cache(cache_interface, config->cache_size, config->ttl_max, config->ttl_min);

exit:
    return;
}

static void forwarding_init(amxd_object_t* forwarding_obj) {
    common_t* core = NULL;

    if(forwarding_obj->priv == NULL) {
        SAH_TRACEZ_INFO(ME, "%s has no private data", amxd_object_get_name(forwarding_obj, AMXD_OBJECT_NAMED));
        return;
    }

    core = (common_t*) forwarding_obj->priv;
    if(relay_is_blocked(core)) {
        core_block(core);
    }
}

void _config_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* object = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));
    when_null(object, exit);
    config_init(object);
exit:
    return;
}

void _config_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxd_object_t* object = amxd_dm_signal_get_object(get_dm(), data);
    amxc_var_t* params = GET_ARG(data, "parameters");
    amxc_var_t* var = NULL;
    relay_config_t* config = NULL;
    const char* cache_interface = NULL;

    when_null(object, exit);
    when_null_trace(object->priv, exit, ERROR, "priv data is NULL");
    config = (relay_config_t*) object->priv;

    if(cache_object == object) {
        amxc_var_t* var2 = NULL;
        amxc_var_t* var3 = NULL;

        var = GET_ARG(params, "CacheSize");
        var2 = GET_ARG(params, "CacheMinTTL");
        var3 = GET_ARG(params, "CacheMaxTTL");
        if((var != NULL) ||
           (var2 != NULL) ||
           (var3 != NULL)) {
            config->cache_size = amxd_object_get_value(uint32_t, object, "CacheSize", NULL);
            config->ttl_min = amxd_object_get_value(uint32_t, object, "CacheMinTTL", NULL);
            config->ttl_max = amxd_object_get_value(uint32_t, object, "CacheMaxTTL", NULL);
            cache_interface = get_cache_interface(object, config);
            set_cache(cache_interface, config->cache_size, config->ttl_max, config->ttl_min);
        }
    }

    var = GET_ARG(params, "Interface");
    if(var != NULL) {
        open_firewall(GET_CHAR(var, "to"), &config->firewall);
        config_iface_changed(config);
    }

    var = GET_ARG(params, "DomainName");
    if((var != NULL)) {
        update_domain_name(config);
    }

exit:
    return;
}

void _dnsmode_changed(UNUSED const char* const sig_name,
                      const amxc_var_t* const data,
                      UNUSED void* const priv) {
    amxd_object_t* config_obj = amxd_dm_signal_get_object(get_dm(), data);

    when_null_trace(config_obj, exit, INFO, "object is NULL");
    when_false_trace(config_obj == relay_get_config_object(), exit, WARNING, "Limitation: only the [IPv6]DNSMode of %s is used", amxd_object_get_name(relay_get_config_object(), AMXD_OBJECT_NAMED))

    amxd_object_for_each(instance, it, amxd_object_findf(config_obj, ".^.^.Forwarding.")) {
        amxd_object_t* forwarding_obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        common_t* core = NULL;
        if(forwarding_obj->priv == NULL) {
            SAH_TRACEZ_INFO(ME, "%s has no private data", amxd_object_get_name(forwarding_obj, AMXD_OBJECT_NAMED));
            continue;
        }
        core = (common_t*) forwarding_obj->priv;
        core_unblock(core, true);
    }
    amxd_object_for_each(instance, it, amxd_object_findf(config_obj, ".^.^.Forwarding.")) {
        amxd_object_t* forwarding_obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        common_t* core = NULL;
        if(forwarding_obj->priv == NULL) {
            SAH_TRACEZ_INFO(ME, "%s has no private data", amxd_object_get_name(forwarding_obj, AMXD_OBJECT_NAMED));
            continue;
        }
        core = (common_t*) forwarding_obj->priv;

        if(relay_is_blocked(core)) {
            core_block(core);
        }
    }

exit:
    return;
}

/**
 * @brief
 * Function to get value of prefixed bool parameter.
 *
 * @param config_obj object name.
 * @param param parameter name.
 * @return enable bool value.
 */
static bool object_da_prefix_bool(amxd_object_t* config_obj, const char* param) {
    bool enable = false;
    amxc_string_t* dns_redirect_prefixed = NULL;
    const char* prefix = get_prefix();

    when_str_empty(param, exit);

    amxc_string_new(&dns_redirect_prefixed, 0);
    amxc_string_setf(dns_redirect_prefixed, "%s%s", prefix == NULL ? "" : prefix, param);

    enable = amxd_object_get_value(bool, config_obj, amxc_string_get(dns_redirect_prefixed, 0), NULL);
exit:
    amxc_string_delete(&dns_redirect_prefixed);
    return enable;
}

/**
 * @brief
 * Event handler function when there is a modification to the enable field of the dns relay captive portal data model.
 *
 * @param event_name Name of the event send to the object, not used.
 * @param event_data data from the called event.
 * @param priv Additional arguments, not used.
 */
void _redirect_changed(UNUSED const char* const sig_name, const amxc_var_t* const data, UNUSED void* const priv) {
    amxc_var_t args;
    amxc_var_t ret;

    bool enable = false;
    const char* ip_addr = NULL;
    int rv = AMXB_ERROR_UNKNOWN;
    amxd_object_t* config_obj = NULL;

    amxb_bus_ctx_t* ctx = NULL;
    amxc_var_t value;
    amxc_var_init(&value);
    amxc_var_init(&args);
    amxc_var_init(&ret);

    config_obj = amxd_dm_signal_get_object(get_dm(), data);
    when_null_trace(config_obj, exit, INFO, "object is NULL");

    enable = object_da_prefix_bool(config_obj, "CaptivePortal");

    ctx = amxb_be_who_has("IP.Interface.");
    when_null_trace(ctx, exit, ERROR, "Failed to get bus ctx of IP.");

    rv = amxb_get(ctx, "IP.Interface.[Alias=='lan'].IPv4Address.[Alias=='lan'].IPAddress", 0, &value, 1);
    when_failed_trace(rv, exit, ERROR, "Failed to lookup \"IP.Interface.lan.IPv4Address.lan.IPAddress\" (%d)", rv);

    ip_addr = GETP_CHAR(&value, "0.0.IPAddress");
    when_null_trace(ctx, exit, ERROR, "ip_addr is null");

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(bool, &args, "Enabled", enable);
    amxc_var_add_key(cstring_t, &args, "IpAddr", ip_addr);
    when_failed_trace(redirect_changed(&args, &ret), exit, ERROR, "Failed to redirect dns");
exit:
    amxc_var_clean(&value);
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return;
}

amxd_status_t _config_on_destroy(amxd_object_t* obj,
                                 UNUSED amxd_param_t* param,
                                 amxd_action_t reason,
                                 UNUSED const amxc_var_t* const args,
                                 UNUSED amxc_var_t* const retval,
                                 UNUSED void* priv) {
    amxd_status_t status = amxd_status_unknown_error;
    relay_config_t* config = NULL;

    when_true_status(reason != action_object_destroy,
                     exit,
                     status = amxd_status_function_not_implemented);

    when_null_status(obj->priv, exit, status = amxd_status_ok);
    config = (relay_config_t*) obj->priv;

    if(config->firewall != NULL) {
        close_firewall(config->firewall);
        free(config->firewall);
    }

    if(config->netdevname != NULL) {
        remove_lan_interface(config->netdevname);
        FREE(config->netdevname);
    }

    update_cache_object(obj);

    status = amxd_status_ok;
exit:
    FREE(obj->priv);
    return status;
}

amxd_status_t _FlushCache(amxd_object_t* object,
                          UNUSED amxd_function_t* func,
                          UNUSED amxc_var_t* args,
                          UNUSED amxc_var_t* ret) {
    relay_config_t* config = NULL;
    const char* cache_interface = NULL;
    bool rv = false;

    when_null(object, exit);
    when_null_trace(object->priv, exit, ERROR, "priv data is NULL");
    config = (relay_config_t*) object->priv;

    cache_interface = get_cache_interface(object, config);
    rv = flush_cache(cache_interface);

exit:
    return rv ? amxd_status_ok : amxd_status_unknown_error;
}

void relay_start(void) {
    amxc_var_t* options = NULL;
    amxd_object_t* forwarding_obj;

    amxd_object_for_each(instance, it, amxd_dm_findf(get_dm(), "DNS.Relay.Config.")) {
        amxd_object_t* object = amxc_llist_it_get_data(it, amxd_object_t, it);
        config_init(object);
    }

    options = GETP_ARG(get_config(), "modules.failover-options"); // leaving this in for backward compatibility
    if(options != NULL) {
        SAH_TRACEZ_WARNING(ME, "deprecated use of modules.failover-options, it will be removed");
        set_options(failover_shared_object_name(), "failover", options);
    }

    options = GETP_ARG(get_config(), "modules.dns-options");
    if(options != NULL) {
        SAH_TRACEZ_INFO(ME, "load modules.dns-options");
        set_options("dns", "dns", options);
    }

    forwarding_obj = amxd_dm_findf(get_dm(), "DNS.Relay.Forwarding.");
    parent_enable_changed(amxd_object_get_parent(forwarding_obj));
    amxd_object_for_each(instance, it, forwarding_obj) {
        amxd_object_t* object = amxc_llist_it_get_data(it, amxd_object_t, it);
        forwarding_init(object);
    }

}
