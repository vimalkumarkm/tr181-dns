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
#include <stdlib.h>
#include <stdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <cmocka.h>
#include <string.h>

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxo/amxo.h>

#include "mock.h"

#define COMPARE(DBG, VAL_A, VAL_B) do { \
        amxc_var_t* a = (amxc_var_t*) VAL_A; \
        amxc_var_t* b = (amxc_var_t*) VAL_B; \
        int result = -1; \
        print_message("<" DBG " from plugin>\n"); \
        amxc_var_dump(a, 1); \
        print_message("<" DBG " from unit test>\n"); \
        amxc_var_dump(b, 1); \
        if((amxc_var_compare(a, b, &result) != 0) || \
           (result != 0)) { \
            return 0; \
        } \
} while(0);

int uci_set_equal_check(const LargestIntegralType value, const LargestIntegralType check_value_data) {
    COMPARE("uci set", value, check_value_data);
    return 1;
}

int uci_delete_equal_check(const LargestIntegralType value, const LargestIntegralType check_value_data) {
    COMPARE("uci delete", value, check_value_data);
    return 1;
}

int uci_commit_equal_check(const LargestIntegralType value, const LargestIntegralType check_value_data) {
    COMPARE("uci commit", value, check_value_data);
    return 1;
}

amxc_var_t* new_uci_set(const char* csv_servers) {
    amxc_var_t* var = NULL;
    amxc_var_t* values = NULL;
    amxc_var_t* servers = NULL;
    amxc_var_new(&var);
    amxc_var_set_type(var, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, var, "config", "dhcp");
    amxc_var_add_key(cstring_t, var, "type", "dnsmasq");
    values = amxc_var_add_key(amxc_htable_t, var, "values", NULL);
    amxc_var_add_key(bool, values, "localise_queries", true);
    amxc_var_add_key(bool, values, "noresolv", true);
    amxc_var_add_key(uint32_t, values, "port", 53);
    servers = amxc_var_add_key(cstring_t, values, "server", csv_servers);
    amxc_var_cast(servers, AMXC_VAR_ID_LIST);
    return var;
}

amxc_var_t* new_uci_commit(void) {
    amxc_var_t* var = NULL;
    amxc_var_new(&var);
    amxc_var_set_type(var, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, var, "config", "dhcp");
    return var;
}

amxc_var_t* new_uci_delete(void) {
    amxc_var_t* var = NULL;
    amxc_var_new(&var);
    amxc_var_set_type(var, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, var, "config", "dhcp");
    amxc_var_add_key(cstring_t, var, "option", "server");
    amxc_var_add_key(cstring_t, var, "type", "dnsmasq");
    return var;
}