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

#include <amxd/amxd_transaction.h>
#include <debug/sahtrace_macros.h>

#define ME "dns"

inline const char* object_da_string(amxd_object_t* object, const char* name) {
    return GET_CHAR(amxd_object_get_param_value(object, name), NULL);
}

void set_status(amxd_object_t* obj, const char* status) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);

    amxd_trans_select_object(&trans, obj);
    amxd_trans_set_value(cstring_t, &trans, "Status", status);

    if(amxd_status_ok != amxd_trans_apply(&trans, get_dm())) {
        const char* name = amxd_object_get_name(obj, AMXD_OBJECT_NAMED);
        (void) name; // use variable when tracing is disabled
        SAH_TRACEZ_WARNING(ME, "Object[%s] failed to update status to '%s'", name, status);
    }

    amxd_trans_clean(&trans);
}

int set_match_status_to_disabled(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    amxd_trans_t* trans = (amxd_trans_t*) priv;

    amxd_trans_select_object(trans, mobject);
    amxd_trans_set_value(cstring_t, trans, "Status", "Disabled");

    return 0;
}

int set_match_status_to_error(UNUSED amxd_object_t* object, amxd_object_t* mobject, void* priv) {
    amxd_trans_t* trans = (amxd_trans_t*) priv;

    amxd_trans_select_object(trans, mobject);
    amxd_trans_set_value(cstring_t, trans, "Status", "Error");

    return 0;
}

bool set_dnsserver(const char* path, const char* server) {
    amxd_trans_t trans;
    bool rv = false;

    amxd_trans_init(&trans);

    amxd_trans_select_pathf(&trans, "%s", path);
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", server);
    when_false_trace(amxd_status_ok == amxd_trans_apply(&trans, get_dm()), exit, ERROR, "Object[%s] failed to set DNSServer[%s]", path, server);

    rv = true;
exit:
    amxd_trans_clean(&trans);
    return rv;
}

dns_type_t to_type(const char* type) {
    dns_type_t t = DNS_TYPE_ERROR;

    when_str_empty_trace(type, exit, ERROR, "Type is empty");

    if(strcmp(type, "Static") == 0) {
        t = DNS_STATIC;
    } else if(strcmp(type, "DHCPv4") == 0) {
        t = DNS_DHCPv4;
    } else if(strcmp(type, "DHCPv6") == 0) {
        t = DNS_DHCPv6;
    } else if(strcmp(type, "RouterAdvertisement") == 0) {
        t = DNS_RA;
    } else if(strcmp(type, "IPCP") == 0) {
        t = DNS_IPCP;
    } else {
        SAH_TRACEZ_WARNING(ME, "Type[%s] is not supported", type);
    }
exit:
    return t;
}
