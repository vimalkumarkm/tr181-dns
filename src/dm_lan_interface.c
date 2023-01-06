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

#include <amxm/amxm.h>
#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>

#define ME "relay"

static void new_lan_interface(const char* tr181_interface) {
    const char* interface = NULL;
    when_str_empty_trace(tr181_interface, exit, INFO, "Interface is empty");

    open_firewall(tr181_interface);

    query_netdevname(tr181_interface, &interface);
    when_str_empty_trace(interface, exit, INFO, "Waiting for netdevname");

    add_lan_interface(interface);

exit:
    return;
}

static void remove_interface(const char* tr181_interface) {
    const char* interface = get_netdevname(tr181_interface);
    char* copy = string_empty(interface) ? NULL : strdup(interface);

    close_firewall(tr181_interface);
    close_query_netdevname(tr181_interface);

    when_str_empty_trace(copy, exit, INFO, "LANInterface %s was waiting for netdevname", tr181_interface);

    remove_lan_interface(copy);
exit:
    free(copy);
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
    amxd_object_for_all(amxd_dm_findf(get_dm(), "DNS.Relay.LANInterface."), amxc_string_get(&expr, 0), netdevname_cb, (void*) data);
    amxc_string_clean(&expr);
}

void _lan_interface_added(UNUSED const char* const sig_name,
                          const amxc_var_t* const data,
                          UNUSED void* const priv) {
    const char* tr181_interface = GETP_CHAR(data, "parameters.Interface");

    new_lan_interface(tr181_interface);
}

void _lan_interface_removed(UNUSED const char* const sig_name,
                            const amxc_var_t* const data,
                            UNUSED void* const priv) {
    const char* tr181_interface = GETP_CHAR(data, "parameters.Interface");

    when_str_empty(tr181_interface, exit);

    remove_interface(tr181_interface);
exit:
    return;
}

void _lan_interface_changed(UNUSED const char* const sig_name,
                            const amxc_var_t* const data,
                            UNUSED void* const priv) {
    amxc_var_t* param = GETP_ARG(data, "parameters.Interface");
    const char* to = GET_CHAR(param, "to");
    const char* from = GET_CHAR(param, "from");

    if(!string_empty(from)) {
        remove_interface(from);
    }
    if(!string_empty(to)) {
        new_lan_interface(to);
    }
}

void lan_interface_start(void) {
    amxd_object_t* templ = amxd_dm_findf(get_dm(), "DNS.Relay.LANInterface.");
    amxd_object_for_each(instance, it, templ) {
        amxd_object_t* obj = amxc_llist_it_get_data(it, amxd_object_t, it);
        const char* tr181_interface = object_da_string(obj, "Interface");
        new_lan_interface(tr181_interface);
    }
}
