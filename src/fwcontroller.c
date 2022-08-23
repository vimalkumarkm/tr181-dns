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

#include <debug/sahtrace_macros.h>

#include "tr181-dns.h"
#include "dm_relay.h"

#include <amxm/amxm.h>
#include <amxd/amxd_path.h>

#define ME "dns"

typedef struct {
    amxc_htable_it_t it;
    char* id;
} service_t;

static amxc_htable_t* services = NULL;

static const char* skip_prefix(const char* path) {
    const char* prefix = "Device.";

    if(strstr(path, prefix) == &path[0]) {
        path = &path[strlen(prefix)];
    }

    return path;
}

static char* get_alias_of_interface(const char* interface) {
    amxd_path_t path;
    amxc_string_t alias_str;
    char* first = NULL;
    char* last = NULL;
    char* alias = NULL;
    char* dot = NULL;

    interface = skip_prefix(interface);

    amxd_path_init(&path, interface);
    amxc_string_init(&alias_str, 0);

    first = amxd_path_get_first(&path, false);
    when_null_trace(first, exit, ERROR, "Failed to get first part of path[%s]", interface);

    last = amxd_path_get_last(&path, false);
    when_null_trace(last, exit, ERROR, "Failed to get last part of path[%s]", interface);

    if((dot = strstr(first, ".")) != NULL) {
        *dot = '\0';
    }

    if((dot = strstr(last, ".")) != NULL) {
        *dot = '\0';
    }

    // E.g. Device.Logical.Interface.2. -> alias = dns-Logical-2
    amxc_string_setf(&alias_str, "dns-%s-%s", first, last);
    alias = amxc_string_take_buffer(&alias_str);

exit:
    free(first);
    first = NULL;
    free(last);
    last = NULL;
    amxc_string_clean(&alias_str);
    amxd_path_clean(&path);
    return alias;
}

bool open_firewall(const char* interface) {
    amxc_var_t ret;
    amxc_var_t args;
    amxc_var_t* var = NULL;
    amxc_htable_it_t* it = NULL;
    service_t* service = NULL;
    char* alias = NULL;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    it = amxc_htable_get(services, interface);
    if(it != NULL) {
        service = amxc_container_of(it, service_t, it);
        SAH_TRACEZ_WARNING(ME, "Firewall[%s] service[%s] already exists", interface, service->id);
        rv = 0;
        goto exit;
    }

    service = calloc(1, sizeof(*service));
    when_null(service, exit);

    alias = get_alias_of_interface(interface);
    when_null_trace(alias, exit, ERROR, "Firewall[%s] failed to create id", interface);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    var = amxc_var_add_new_key(&args, "id");
    amxc_var_push(cstring_t, var, alias);
    alias = NULL;
    amxc_var_add_key(cstring_t, &args, "interface", interface);
    amxc_var_add_key(uint32_t, &args, "destination_port", 53);
    amxc_var_add_key(cstring_t, &args, "protocol", "UDP,TCP");
    amxc_var_add_key(uint32_t, &args, "ipversion", 0);
    amxc_var_add_key(bool, &args, "enable", true);

    SAH_TRACEZ_INFO(ME, "Execute fw's set_service");
    rv = amxm_execute_function("fw", "fw", "set_service", &args, &ret);
    if(rv != 0) {
        SAH_TRACEZ_WARNING(ME, "Firewall[%s] failed to add service", interface);
        goto exit;
    }

    service->id = amxc_var_take(cstring_t, GET_ARG(&ret, "id"));

    SAH_TRACEZ_NOTICE(ME, "Firewall[%s] service[%s] added", interface, service->id);

    amxc_htable_it_init(&service->it);
    amxc_htable_insert(services, interface, &service->it);

exit:
    if(rv != 0) {
        free(service);
        service = NULL;
    }
    free(alias);
    alias = NULL;
    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    return rv == 0;
}

static bool _close_firewall(service_t** service) {
    amxc_var_t ret;
    amxc_var_t args;
    amxc_var_t* var = NULL;
    int rv = -1;

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    var = amxc_var_add_new_key(&args, "id");
    amxc_var_push(cstring_t, var, (*service)->id);
    (*service)->id = NULL;

    SAH_TRACEZ_INFO(ME, "Execute fw's delete_service");
    rv = amxm_execute_function("fw", "fw", "delete_service", &args, &ret);
    if(rv != 0) {
        SAH_TRACEZ_WARNING(ME, "Firewall[%s] service[%s] could not be removed", amxc_htable_it_get_key(&(*service)->it), GET_CHAR(&args, "id"));
        goto exit;
    }

    SAH_TRACEZ_NOTICE(ME, "Firewall[%s] service[%s] removed", amxc_htable_it_get_key(&(*service)->it), GET_CHAR(&args, "id"));

exit:
    amxc_htable_it_clean(&(*service)->it, NULL);
    free((*service)->id);
    (*service)->id = NULL;
    free(*service);
    *service = NULL;

    amxc_var_clean(&args);
    amxc_var_clean(&ret);

    return rv == 0;
}

bool close_firewall(const char* interface) {
    amxc_htable_it_t* it = NULL;
    service_t* service = NULL;
    int rv = -1;

    when_null(services, exit);

    it = amxc_htable_get(services, interface);
    when_null(it, exit);

    service = amxc_container_of(it, service_t, it);

    rv = _close_firewall(&service);

exit:
    return rv == 0;
}

bool fwcontroller_init(void) {
    return 0 == amxc_htable_new(&services, 5);
}

static void service_delete(UNUSED const char* key, amxc_htable_it_t* it) {
    service_t* service = amxc_container_of(it, service_t, it);
    _close_firewall(&service);
}

void fwcontroller_clean(void) {
    amxc_htable_delete(&services, service_delete);
}
