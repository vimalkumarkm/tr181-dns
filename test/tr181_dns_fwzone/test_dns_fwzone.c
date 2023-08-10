/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2023 SoftAtHome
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
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <cmocka.h>

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxd/amxd_object.h>
#include <amxd/amxd_transaction.h>
#include <amxo/amxo.h>
#include <amxm/amxm.h>

#include "tr181-dns.h"
#include "test_dns_fwzone.h"
#include "mock.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

int test_fwzone_setup(UNUSED void** state) {
    dns_unit_test_setup(&dm, &parser, NULL);

    assert_int_equal(_tr181_dns_main(0, dm, parser), 0);

    amxp_sigmngr_emit_signal(&dm->sigmngr, "app:start", NULL);
    handle_events();

    return 0;
}

int test_fwzone_teardown(UNUSED void** state) {
    assert_int_equal(_tr181_dns_main(1, dm, parser), 0);

    dns_unit_test_teardown();

    return 0;
}
static amxc_var_t* new_add_fwzone_forwarding(naf_t* ctx) {
    amxc_var_t* var = NULL;
    amxc_var_new(&var);
    amxc_var_set_type(var, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, var, "name", ctx->name);
    amxc_var_add_key(cstring_t, var, "interface", ctx->interface);
    amxc_var_add_key(cstring_t, var, "server", ctx->server);
    amxc_var_add_key(bool, var, "enable", ctx->enable);
    amxc_var_add_key(cstring_t, var, "zone_name", ctx->zone_name);
    return var;
}

static amxc_var_t* new_remove_fwzone_forwarding(const char* name, const char* zone_name) {
    amxc_var_t* var = NULL;
    amxc_var_new(&var);
    amxc_var_set_type(var, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, var, "name", name);
    amxc_var_add_key(cstring_t, var, "zone_name", zone_name);
    return var;
}

void test_fwzone_forwarding_add(UNUSED void** state) {
    amxd_trans_t trans;
    naf_t server[] = {
        {.enable = true, .interface = "eth0", .zone_name = "google.com", .name = "8.8.8.8", .server = "8.8.8.8"},
        {.enable = true, .interface = "eth0", .zone_name = "google.com", .name = "8.8.4.4", .server = "8.8.4.4"}
    };
    amxc_var_t* s1 = new_add_fwzone_forwarding(&server[0]);
    amxc_var_t* s2 = new_add_fwzone_forwarding(&server[1]);

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.ForwardZone.");
    amxd_trans_add_inst(&trans, 0, "fwzone-1");
    amxd_trans_set_value(cstring_t, &trans, "Name", "google.com");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_select_pathf(&trans, ".Forwarding.");
    amxd_trans_add_inst(&trans, 0, "fwzone-forwarding-1");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.IP.Interface.2.");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, unit_tests_dm()), 0);
    amxd_trans_clean(&trans);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    expect_check(unit_tests_add_server, args, server_equal_check, s2);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s2);
}

void test_fwzone_enable_change(UNUSED void** state) {
    amxd_trans_t trans;
    naf_t server[] = {
        {.enable = true, .interface = "eth0", .zone_name = "google.com", .name = "8.8.8.8", .server = "8.8.8.8"},
        {.enable = true, .interface = "eth0", .zone_name = "google.com", .name = "8.8.4.4", .server = "8.8.4.4"}
    };
    amxc_var_t* s1 = new_add_fwzone_forwarding(&server[0]);
    amxc_var_t* s2 = new_add_fwzone_forwarding(&server[1]);
    amxc_var_t* s1_b = new_remove_fwzone_forwarding("8.8.8.8", "google.com");
    amxc_var_t* s2_b = new_remove_fwzone_forwarding("8.8.4.4", "google.com");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.ForwardZone.fwzone-1.");
    amxd_trans_set_value(bool, &trans, "Enable", false);

    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    expect_check(unit_tests_remove_server, args, server_equal_check, s2_b);
    amxd_trans_clean(&trans);
    handle_events();

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.ForwardZone.fwzone-1.");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    expect_check(unit_tests_add_server, args, server_equal_check, s2);
    amxd_trans_clean(&trans);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s2);
    amxc_var_delete(&s1_b);
    amxc_var_delete(&s2_b);
}

void test_fwzone_name_change(UNUSED void** state) {
    amxd_trans_t trans;
    naf_t server[] = {
        {.enable = true, .interface = "eth0", .zone_name = "reddit.com", .name = "8.8.8.8", .server = "8.8.8.8"},
        {.enable = true, .interface = "eth0", .zone_name = "reddit.com", .name = "8.8.4.4", .server = "8.8.4.4"}
    };
    amxc_var_t* s1 = new_add_fwzone_forwarding(&server[0]);
    amxc_var_t* s2 = new_add_fwzone_forwarding(&server[1]);
    amxc_var_t* s1_b = new_remove_fwzone_forwarding("8.8.8.8", "google.com");
    amxc_var_t* s2_b = new_remove_fwzone_forwarding("8.8.4.4", "google.com");
    amxc_var_t* s3_b = new_remove_fwzone_forwarding("8.8.8.8", "reddit.com");
    amxc_var_t* s4_b = new_remove_fwzone_forwarding("8.8.4.4", "reddit.com");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.ForwardZone.fwzone-1.");
    amxd_trans_set_value(cstring_t, &trans, "Name", "reddit.com");

    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    expect_check(unit_tests_remove_server, args, server_equal_check, s2_b);
    expect_check(unit_tests_remove_server, args, server_equal_check, s3_b);
    expect_check(unit_tests_remove_server, args, server_equal_check, s4_b);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    expect_check(unit_tests_add_server, args, server_equal_check, s2);

    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s2);
    amxc_var_delete(&s1_b);
    amxc_var_delete(&s2_b);
    amxc_var_delete(&s3_b);
    amxc_var_delete(&s4_b);
}

void test_fwzone_forwarding_server_change(UNUSED void** state) {
    naf_t server[] = {
        {.enable = true, .interface = "eth0", .zone_name = "reddit.com", .name = "2a02:1802:94:4200::10", .server = "2a02:1802:94:4200::10"},
    };
    amxc_var_t* s1 = new_add_fwzone_forwarding(&server[0]);
    amxc_var_t* s1_b = new_remove_fwzone_forwarding("8.8.8.8", "reddit.com");
    amxc_var_t* s2_b = new_remove_fwzone_forwarding("8.8.4.4", "reddit.com");
    change_dhcp_option("ip-wan", "2a02:1802:94:4200::10");

    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    expect_check(unit_tests_remove_server, args, server_equal_check, s2_b);
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s1_b);
    amxc_var_delete(&s2_b);
}

void test_fwzone_forwarding_remove(UNUSED void** state) {
    amxd_trans_t trans;
    amxc_var_t* s1_b = new_remove_fwzone_forwarding("2a02:1802:94:4200::10", "reddit.com");

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.ForwardZone.fwzone-1.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "fwzone-forwarding-1");
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();

    amxc_var_delete(&s1_b);

}