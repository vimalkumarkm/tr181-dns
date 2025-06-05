/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2025 SoftAtHome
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
#include <debug/sahtrace_macros.h>
#include <ipat/ipat.h>
#include "tr181-dns.h"
#include "zones.h"
#include "dm_host.h"

#define ME "dns"

static amxc_llist_t zones;

typedef struct {
    char* domain;
    char* iface;
    amxc_llist_t ipv4addr;
    amxc_llist_t ipv6addr;
    amxc_llist_it_t it;
} zone_t;

typedef struct {
    int refcount;
    char* ipaddr;
    amxc_llist_it_t it;
} zoneaddr_t;

/**
 * Informs the backend of new IP addresses for domain name.
 * The backend should be using exclusivly the list of addresses handed to it for this domain/interface.
 */
static bool backend_set_addresses(zone_t* zone) {
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* ipv4 = NULL;
    amxc_var_t* ipv6 = NULL;
    uint32_t count = 0;
    bool rv = false;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", zone->domain);
    amxc_var_add_key(cstring_t, &args, "interface", zone->iface);
    ipv4 = amxc_var_add_key(amxc_llist_t, &args, "ipv4_addresses", NULL);
    ipv6 = amxc_var_add_key(amxc_llist_t, &args, "ipv6_addresses", NULL);

    amxc_llist_for_each(it, &zone->ipv4addr) {
        zoneaddr_t* zoneaddr = (zoneaddr_t*) amxc_llist_it_get_data(it, zoneaddr_t, it);
        amxc_var_add(cstring_t, ipv4, zoneaddr->ipaddr);
        count++;
    }

    amxc_llist_for_each(it, &zone->ipv6addr) {
        zoneaddr_t* zoneaddr = (zoneaddr_t*) amxc_llist_it_get_data(it, zoneaddr_t, it);
        amxc_var_add(cstring_t, ipv6, zoneaddr->ipaddr);
        count++;
    }

    if(count == 0) {
        SAH_TRACEZ_INFO(ME, "Domain %s (iface %s) has no IP addresses", zone->domain, zone->iface);
        rv = true;
        goto exit;
    }

    when_failed_trace(set_host(&args, &ret), exit, ERROR, "Failed to add domain %s", zone->domain);

    rv = true;

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return rv;
}

static bool backend_remove_domain(zone_t* zone) {
    amxc_var_t args;
    amxc_var_t ret;
    bool rv = false;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "name", zone->domain);
    amxc_var_add_key(cstring_t, &args, "interface", zone->iface);

    when_failed_trace(remove_host(&args, &ret), exit, ERROR, "Failed to remove %s", zone->domain);

    rv = true;

exit:
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return rv;
}


static zone_t* find_zone(const char* domain, const char* iface) {
    zone_t* zone = NULL;

    amxc_llist_for_each(it, &zones) {
        zone = (zone_t*) amxc_llist_it_get_data(it, zone_t, it);
        if((strcmp(domain, zone->domain) == 0) &&
           (strcmp(iface, zone->iface) == 0)) {
            break;
        }
        zone = NULL;
    }

    return zone;
}

static zone_t* new_zone(zone_t* args) {
    zone_t* zone = NULL;

    zone = (zone_t*) calloc(1, sizeof(zone_t));
    if(zone != NULL) {
        zone->domain = strdup(args->domain);
        zone->iface = strdup(args->iface);
        if((zone->domain == NULL) ||
           (zone->iface == NULL)) {
            free(zone->domain);
            free(zone->iface);
            FREE(zone);
            goto exit;
        }

        amxc_llist_init(&zone->ipv4addr);
        amxc_llist_init(&zone->ipv6addr);

        amxc_llist_it_init(&zone->it);
        amxc_llist_append(&zones, &zone->it);
    }

exit:
    return zone;
}

/**
 * @brief allocates new zone IP address, refcount will be 0
 */
static zoneaddr_t* new_zoneaddr(zone_t* zone, zoneaddr_t* args, ipversion_t ipversion) {
    zoneaddr_t* zoneaddr = NULL;
    amxc_llist_t* list = NULL;

    switch(ipversion) {
    case IPv4:
        list = &zone->ipv4addr;
        break;
    case IPv6:
        list = &zone->ipv6addr;
        break;
    case IP_ERROR:
        break;
        // no default so the compiler warns for missing cases in this switch when a new enum is added
    }
    when_null_trace(list, exit, ERROR, "Bad IP version %d", ipversion);

    zoneaddr = (zoneaddr_t*) calloc(1, sizeof(zoneaddr_t));
    if(zoneaddr != NULL) {
        amxc_llist_it_init(&zoneaddr->it);
        zoneaddr->ipaddr = strdup(args->ipaddr);
        if(zoneaddr->ipaddr == NULL) {
            FREE(zoneaddr);
            goto exit;
        }
        amxc_llist_append(list, &zoneaddr->it);
    }

exit:
    return zoneaddr;
}

static zoneaddr_t* find_zoneaddr(zone_t* zone, const char* ipaddr, ipversion_t ipversion) {
    zoneaddr_t* zoneaddr = NULL;

    amxc_llist_for_each(it, ipversion == IPv4 ? &zone->ipv4addr : &zone->ipv6addr) {
        zoneaddr = (zoneaddr_t*) amxc_llist_it_get_data(it, zoneaddr_t, it);
        if(strcmp(ipaddr, zoneaddr->ipaddr) == 0) {
            break;
        }
        zoneaddr = NULL;
    }

    return zoneaddr;
}

/**
 * @param added Set to true only when new IP address is added, else the value is not modified
 */
static void add_zoneaddr(zone_t* zone, const char* ipaddr, bool* added) {
    zoneaddr_t* zoneaddr = NULL;
    int family = AF_INET_INVALID;

    family = ipat_text_family(ipaddr);
    when_false_trace((family == AF_INET) || (family == AF_INET6), exit, ERROR, "Malformed IP address %s", ipaddr);

    zoneaddr = find_zoneaddr(zone, ipaddr, family == AF_INET ? IPv4 : IPv6);
    if(zoneaddr == NULL) {
        zoneaddr_t args = {0};
        args.ipaddr = (char*) ipaddr;
        zoneaddr = new_zoneaddr(zone, &args, family == AF_INET ? IPv4 : IPv6);
        when_null_trace(zoneaddr, exit, ERROR, "Failed to add IP address %s", ipaddr);
        *added = true;
    }

    zoneaddr->refcount++;

exit:
    return;
}

/**
 * @param removed Set to true only when new IP address is removed, else the value is not modified
 */
static void free_zoneaddr(zone_t* zone, const char* ipaddr, bool* removed) {
    zoneaddr_t* zoneaddr = NULL;
    int family = AF_INET_INVALID;

    family = ipat_text_family(ipaddr);
    when_false_trace((family == AF_INET) || (family == AF_INET6), exit, ERROR, "Malformed IP address %s", ipaddr);

    zoneaddr = find_zoneaddr(zone, ipaddr, family == AF_INET ? IPv4 : IPv6);
    when_null_trace(zoneaddr, exit, INFO, "Zone %s has no IP address %s to remove", zone->domain, ipaddr);

    zoneaddr->refcount--;

    when_true(zoneaddr->refcount > 0, exit);

    free(zoneaddr->ipaddr);
    amxc_llist_it_clean(&zoneaddr->it, NULL);
    FREE(zoneaddr);
    *removed = true;

exit:
    return;
}

bool zone_add_host(amxd_object_t* host_obj) {
    zone_t* zone = NULL;
    amxd_object_t* templ = NULL;
    const char* domain = NULL;
    const char* iface = NULL;
    bool rv = false;
    bool call_backend = false;
    host_t* host = NULL;

    when_null(host_obj, exit);
    when_null(host_obj->priv, exit);
    host = (host_t*) host_obj->priv;

    domain = object_da_string(host_obj, "Name");

    iface = host->netdevname; // ok for now ok to use host_t until zones do their own netmodel querying
    templ = amxd_object_findf(host_obj, ".%s.", "IPAddress");

    when_null_trace(templ, exit, ERROR, "Host %s is missing IPAddress sub-object", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED));
    when_str_empty_trace(domain, exit, INFO, "Host %s is missing Name", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED));
    when_str_empty_trace(iface, exit, INFO, "Host %s is missing Interface", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED));

    zone = find_zone(domain, iface);
    if(zone == NULL) {
        zone_t args = {0};
        args.domain = (char*) domain;
        args.iface = (char*) iface;
        zone = new_zone(&args);
        when_null_trace(zone, exit, ERROR, "Failed to add zone for domain %s", domain);
    }

    amxd_object_for_each(instance, it, templ) {
        amxd_object_t* ipaddr_obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        const char* ipaddr = NULL;

        ipaddr = object_da_string(ipaddr_obj, "IPAddress");
        if(STRING_EMPTY(ipaddr)) {
            SAH_TRACEZ_INFO(ME, "Host %s skip %s", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED), amxd_object_get_name(ipaddr_obj, AMXD_OBJECT_NAMED));
            continue;
        }

        add_zoneaddr(zone, ipaddr, &call_backend);
    }

    if(!call_backend) { // maybe only the refcount was increased
        rv = true;
        goto exit;
    }

    rv = backend_set_addresses(zone);

exit:
    return rv;
}

bool zone_remove_host(amxd_object_t* host_obj) {
    zone_t* zone = NULL;
    amxd_object_t* templ = NULL;
    const char* domain = NULL;
    const char* iface = NULL;
    bool rv = false;
    bool call_backend = false;
    host_t* host = NULL;

    when_null(host_obj, exit);
    when_null(host_obj->priv, exit);
    host = (host_t*) host_obj->priv;

    domain = host->old_hostname; // maybe hostname changed
    if(STRING_EMPTY(domain)) {
        domain = object_da_string(host->obj, "Name");
    }

    iface = host->netdevname; // ok for now ok to use host_t until zones do their own netmodel querying
    templ = amxd_object_findf(host_obj, ".%s.", "IPAddress");

    when_null_trace(templ, exit, INFO, "Host %s is missing IPAddress sub-object", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED)); // could happen if DNS.X_PRPL-COM.Host is in destroy action
    when_str_empty_trace(domain, exit, INFO, "Host %s is missing Name", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED));
    when_str_empty_trace(iface, exit, INFO, "Host %s is missing Interface", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED));

    zone = find_zone(domain, iface);
    when_null_trace(zone, exit, INFO, "No zone for domain %s", domain);

    amxd_object_for_each(instance, it, templ) {
        amxd_object_t* ipaddr_obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        const char* ipaddr = NULL;

        ipaddr = object_da_string(ipaddr_obj, "IPAddress");
        if(STRING_EMPTY(ipaddr)) {
            SAH_TRACEZ_INFO(ME, "Host %s skip %s", amxd_object_get_name(host_obj, AMXD_OBJECT_NAMED), amxd_object_get_name(ipaddr_obj, AMXD_OBJECT_NAMED));
            continue;
        }

        free_zoneaddr(zone, ipaddr, &call_backend);
    }

    if(!call_backend) { // maybe only the refcount was decreased
        rv = true;
        goto exit;
    }

    if(!amxc_llist_is_empty(&zone->ipv4addr) ||
       !amxc_llist_is_empty(&zone->ipv6addr)) {
        rv = backend_set_addresses(zone);
    } else {
        rv = backend_remove_domain(zone);

        free(zone->domain);
        free(zone->iface);
        amxc_llist_clean(&zone->ipv4addr, NULL);
        amxc_llist_clean(&zone->ipv6addr, NULL);
        amxc_llist_it_clean(&zone->it, NULL);
        FREE(zone);
    }

exit:
    return rv;
}

bool zone_add_ipaddr(const char* iface, const char* domain, const char* ipaddr) {
    bool rv = false;
    zone_t* zone = NULL;
    bool call_backend = false;

    when_str_empty(ipaddr, exit);
    when_str_empty(domain, exit);
    when_str_empty(iface, exit);

    zone = find_zone(domain, iface);
    if(zone == NULL) {
        zone_t args = {0};
        args.domain = (char*) domain;
        args.iface = (char*) iface;
        zone = new_zone(&args);
        when_null_trace(zone, exit, ERROR, "Failed to add zone for domain %s", domain);
    }

    add_zoneaddr(zone, ipaddr, &call_backend);

    if(!call_backend) { // maybe only the refcount was increased
        rv = true;
        goto exit;
    }

    rv = backend_set_addresses(zone);

exit:
    return rv;
}

// todo test may need change because remove-host-addr is not called (instead either add-host or delete-host)
bool zone_remove_ipaddr(const char* iface, const char* domain, const char* ipaddr) {
    bool rv = false;
    zone_t* zone = NULL;
    bool call_backend = false;

    when_str_empty(ipaddr, exit);
    when_str_empty(domain, exit);
    when_str_empty(iface, exit);

    zone = find_zone(domain, iface);
    when_null_trace(zone, exit, INFO, "No zone for domain %s", domain);

    free_zoneaddr(zone, ipaddr, &call_backend);

    if(!call_backend) { // maybe only the refcount was decreased
        rv = true;
        goto exit;
    }

    if(!amxc_llist_is_empty(&zone->ipv4addr) ||
       !amxc_llist_is_empty(&zone->ipv6addr)) {
        rv = backend_set_addresses(zone);
    } else {
        rv = backend_remove_domain(zone);

        free(zone->domain);
        free(zone->iface);
        amxc_llist_clean(&zone->ipv4addr, NULL);
        amxc_llist_clean(&zone->ipv6addr, NULL);
        amxc_llist_it_clean(&zone->it, NULL);
        FREE(zone);
    }

exit:
    return rv;
}

__attribute((constructor))
static void zones_init(void) {
    amxc_llist_init(&zones);
}

// I did not provide a deconstructor because when the data model is teared down the object's destroy action should cause proper cleanup.
// It would just cause extra messy code.