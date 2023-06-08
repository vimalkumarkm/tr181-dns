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
#include "test_dns_relay.h"
#include "common_test_dns_relay.h"
#include "mock.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

int test_setup(UNUSED void** state) {
    dns_unit_test_setup(&dm, &parser, NULL);

    assert_int_equal(_tr181_dns_main(0, dm, parser), 0);

    amxp_sigmngr_emit_signal(&dm->sigmngr, "app:start", NULL);
    handle_events();

    return 0;
}

int test_teardown(UNUSED void** state) {
    assert_int_equal(_tr181_dns_main(1, dm, parser), 0);

    dns_unit_test_teardown();

    return 0;
}

void test_relay_type_router_advertisement_add(UNUSED void** state) {
    amxd_trans_t trans;
    nas_t server[] = {
        {.enable = true, .interface = "eth0", .name = "dns-1", .server = "2a02:1802:94:4200::10"},
    };
    amxc_var_t* s1 = new_add_server(&server[0]);
    amxc_var_t* s1_b = new_remove_server("dns-1");

    print_message("step: add 1 instance of 'DNS.Relay.Forwarding.' (Type==RouterAdvertisement)\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dns-1");
    amxd_trans_set_value(cstring_t, &trans, "Type", "RouterAdvertisement");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.IP.Interface.2.");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, unit_tests_dm()), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'DNS.Relay.Forwarding.dns-1.DNSServer' should have the first RDNSS option\n");
    expect_check(unit_tests_add_server, args, server_equal_check, s1);
    handle_events();

    print_message("step: remove instance 'DNS.Relay.Forwarding.dns-1.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dns-1");
    expect_check(unit_tests_remove_server, args, server_equal_check, s1_b); // before amxd_trans_apply because server is removed by destroy-action handler
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s1_b);
}

void test_config_add(UNUSED void** state) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config.");
    amxd_trans_add_inst(&trans, 0, "config-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
}

void test_config_change_cache(UNUSED void** state) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config.config-1.");
    amxd_trans_set_value(uint32_t, &trans, "CacheSize", 1000);
    amxd_trans_set_value(uint32_t, &trans, "CacheMinTTL", 10000);
    amxd_trans_set_value(uint32_t, &trans, "CacheMaxTTL", 20000);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
}

static amxc_var_t* i1 = NULL;

void test_config_change_interface(UNUSED void** state) {
    amxd_trans_t trans;
    nss_t service[] = {
        {.id = "dns-1", .interface = "Device.Logical.Interface.3.", .protocol = "17,6", .enable = true, .ipversion = 0, .destination_port = 53},
    };
    amxc_var_t* s1 = new_set_service(&service[0]);
    i1 = new_set_interface("br-guest");

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config.config-1.");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.3.");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    expect_check(unit_tests_set_service, args, service_equal_check, s1);
    expect_check(unit_tests_set_interface, args, interface_equal_check, i1);
    handle_events();

    amxc_var_delete(&s1);
}

void test_config_flush_cache(UNUSED void** state) {
    amxc_var_t args;
    amxc_var_t ret;
    int rv = -1;
    amxd_object_t* object = amxd_dm_findf(dm, "DNS.Relay.Config.config-1.");

    assert_non_null(object);

    amxc_var_init(&args);
    amxc_var_init(&ret);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);

    rv = amxd_object_invoke_function(object, "FlushCache", &args, &ret);
    assert_int_equal(rv, amxd_status_deferred);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
}

void test_config_remove(UNUSED void** state) {
    amxd_trans_t trans;
    amxc_var_t* s1 = new_delete_service("dns-1");

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config.");
    amxd_trans_del_inst(&trans, 0, "config-1");
    expect_check(unit_tests_remove_interface, args, interface_equal_check, i1);
    expect_check(unit_tests_delete_service, args, service_equal_check, s1);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&i1);
}