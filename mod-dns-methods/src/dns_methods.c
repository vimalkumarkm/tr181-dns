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
#include <debug/sahtrace_macros.h>

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxd/amxd_object.h>
#include <amxd/amxd_transaction.h>
#include <amxb/amxb.h>
#include <amxo/amxo.h>

#include "dns_methods.h"

#define ME "dns"
#define string_empty(X) ((X == NULL) || (*X == '\0'))

static struct {
    amxd_dm_t* dm;
    amxo_parser_t* parser;
} dns;

static amxd_object_t* find_by_alias(amxd_object_t* templ, const char* alias) {
    amxd_object_t* obj = NULL;

    when_str_empty(alias, exit);
    obj = amxd_object_findf(templ, "[Alias=='%s'].", alias);
exit:
    return obj;
}

static inline amxd_object_t* forwarding_template(void) {
    return amxd_dm_findf(dns.dm, "DNS.Relay.Forwarding.");
}

static inline amxd_object_t* server_template(void) {
    return amxd_dm_findf(dns.dm, "DNS.Client.Server.");
}

static amxd_status_t common_set_instance(amxd_object_t* templ, amxc_var_t* args, UNUSED amxc_var_t* ret) {
    amxd_trans_t trans;
    amxd_status_t status = amxd_status_unknown_error;
    amxd_object_t* instance = NULL;
    amxc_var_t* interface_arg = GET_ARG(args, "interface");
    amxc_var_t* dnsserver_arg = GET_ARG(args, "DNSServer");
    amxc_var_t* type_arg = GET_ARG(args, "type");
    amxc_var_t* enable = GET_ARG(args, "enable");
    const char* alias = GET_CHAR(args, "alias");
    const char* type = GET_CHAR(type_arg, NULL);
    const char* interface = GET_CHAR(interface_arg, NULL);
    const char* dnsserver = GET_CHAR(dnsserver_arg, NULL);
    bool add_instance = GET_BOOL(args, "addInstance");

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true); // Type is read-only

    instance = find_by_alias(templ, alias);

    if(!add_instance && (instance == NULL)) {
        status = amxd_status_object_not_found;
        goto exit;
    }

    if(instance == NULL) {
        amxd_trans_select_object(&trans, templ);
        amxd_trans_add_inst(&trans, 0, string_empty(alias) ? NULL : alias);

        if(!string_empty(alias)) {
            amxd_trans_set_value(cstring_t, &trans, "Alias", alias);
        }
    } else {
        amxd_trans_select_object(&trans, instance);
    }

    if(interface_arg != NULL) {
        amxd_trans_set_value(cstring_t, &trans, "Interface", interface);
    }
    if(dnsserver_arg != NULL) {
        amxd_trans_set_value(cstring_t, &trans, "DNSServer", dnsserver);
    }
    if(type_arg != NULL) {
        amxd_trans_set_value(cstring_t, &trans, "Type", type);
    }
    if(enable != NULL) {
        amxd_trans_set_value(bool, &trans, "Enable", GET_BOOL(enable, NULL));
    }

    if(amxd_status_ok != amxd_trans_apply(&trans, dns.dm)) {
        SAH_TRACEZ_ERROR(ME, "Failed to set object[%s] (type=%s, dnsserver=%s, intf=%s)", alias, type, dnsserver, interface);
        status = amxd_status_invalid_function_argument;
        goto exit;
    }

    if(string_empty(alias)) {
        amxc_var_for_each(var, (&trans.retvals)) {
            alias = GETP_CHAR(var, "name");
            if(!string_empty(alias)) {
                break;
            }
        }
    }

    amxc_var_set(cstring_t, ret, alias);

    status = amxd_status_ok;

exit:
    amxd_trans_clean(&trans);
    return status;
}

static amxd_status_t common_delete_instance(amxd_object_t* templ, amxc_var_t* args) {
    amxd_status_t status = amxd_status_object_not_found;
    amxd_trans_t trans;
    const char* alias = GETP_CHAR(args, "alias");

    when_str_empty(alias, exit);
    when_null(find_by_alias(templ, alias), exit);

    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, templ);
    amxd_trans_del_inst(&trans, 0, alias);
    when_false_trace(amxd_status_ok == amxd_trans_apply(&trans, dns.dm), clean_exit, ERROR, "Object[%s] could not be removed", alias);

    status = amxd_status_ok;

clean_exit:
    amxd_trans_clean(&trans);
exit:
    return status;
}

amxd_status_t _setForwarding(UNUSED amxd_object_t* object,
                             UNUSED amxd_function_t* func,
                             amxc_var_t* args,
                             amxc_var_t* ret) {
    return common_set_instance(forwarding_template(), args, ret);
}

amxd_status_t _deleteForwarding(UNUSED amxd_object_t* object,
                                UNUSED amxd_function_t* func,
                                amxc_var_t* args,
                                UNUSED amxc_var_t* ret) {
    return common_delete_instance(forwarding_template(), args);
}

amxd_status_t _setServer(UNUSED amxd_object_t* object,
                         UNUSED amxd_function_t* func,
                         amxc_var_t* args,
                         amxc_var_t* ret) {
    return common_set_instance(server_template(), args, ret);
}

amxd_status_t _deleteServer(UNUSED amxd_object_t* object,
                            UNUSED amxd_function_t* func,
                            amxc_var_t* args,
                            UNUSED amxc_var_t* ret) {
    return common_delete_instance(server_template(), args);
}

int _dns_methods_main(int reason,
                      amxd_dm_t* dm,
                      amxo_parser_t* parser) {
    int rv = -1;

    switch(reason) {
    case AMXO_START:
        dns.dm = dm;
        dns.parser = parser;
        rv = 0;
        break;
    case AMXO_STOP:
        dns.dm = NULL;
        dns.parser = NULL;
        rv = 0;
        break;
    }

    return rv;
}
