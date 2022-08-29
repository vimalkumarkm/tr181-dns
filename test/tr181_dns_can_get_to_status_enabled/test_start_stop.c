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

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxd/amxd_object.h>
#include <amxd/amxd_transaction.h>
#include <amxo/amxo.h>
#include <amxm/amxm.h>

#include "dm_relay.h"
#include "dm_common.h"
#include "tr181-dns.h"
#include "test_start_stop.h"
#include "mock.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

#define TEST_TIMEOUT 3

int test_setup(UNUSED void** state) {
    amxd_object_t* root = NULL;
    int retval = 0;
    const char* odl =
        "%config {"
        "    include-dirs = ["
        "        \"../../odl/\""
        "    ];"
        "    modules = {"
        "        dns-directory = \"" MOD_DIR "\","
        "        fw-directory = \"../common/modules/\""
        "    };"
        "}"
        "include \"tr181-dns_definition.odl\";"
        "%define {"
        "}";

    assert_int_equal(amxd_dm_new(&dm), amxd_status_ok);
    assert_int_equal(amxo_parser_new(&parser), 0);

    root = amxd_dm_get_root(dm);
    assert_non_null(root);

    //events
    amxo_resolver_ftab_add(parser, "app_start", AMXO_FUNC(_app_start));
    amxo_resolver_ftab_add(parser, "common_cleanup", AMXO_FUNC(_common_cleanup));
    amxo_resolver_ftab_add(parser, "forwarding_added", AMXO_FUNC(_forwarding_added));
    amxo_resolver_ftab_add(parser, "sub_enable_changed", AMXO_FUNC(_sub_enable_changed));
    amxo_resolver_ftab_add(parser, "interface_changed", AMXO_FUNC(_interface_changed));
    amxo_resolver_ftab_add(parser, "dnsserver_changed", AMXO_FUNC(_dnsserver_changed));
    amxo_resolver_ftab_add(parser, "type_changed", AMXO_FUNC(_type_changed));
    amxo_resolver_ftab_add(parser, "lan_interfaces_changed", AMXO_FUNC(_lan_interfaces_changed));
    amxo_resolver_ftab_add(parser, "enable_changed", AMXO_FUNC(_enable_changed));

    test_init_dummy_dm(dm, parser);

    retval = amxo_parser_parse_string(parser, odl, root);
    printf("PARSER MESSAGE = %s\n", amxc_string_get(&parser->msg, 0));
    assert_int_equal(retval, 0);

    handle_events();

    return 0;
}

int test_teardown(UNUSED void** state) {
    amxp_sigmngr_emit_signal(&dm->sigmngr, "app:stop", NULL);
    handle_events();

    test_clean_dummy_dm(dm, parser);

    amxo_parser_delete(&parser);
    amxd_dm_delete(&dm);

    return 0;
}

void test_can_start_plugin(UNUSED void** state) {
    assert_int_equal(_tr181_dns_main(0, dm, parser), 0);

    amxp_sigmngr_emit_signal(&dm->sigmngr, "app:start", NULL);
    handle_events();
}

void test_static_relay_with_status_enabled(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* dns1 = NULL;

    print_message("step: add 1 instance of 'DNS.Relay.Forwarding.' (Type==Static)\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dns-1");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "8.8.8.8");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation: the status of 'DNS.Relay.Forwarding.dns-1.' should be 'Enabled'\n");
    dns1 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.dns-1.");
    assert_non_null(dns1);
    wait_until_status_equals(dns1, "Enabled", TEST_TIMEOUT);

    print_message("step: set 'DNS.Relay.Forwarding.dns-1.Enable' to false\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, dns1);
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation: the status of 'DNS.Relay.Forwarding.dns-1.' should be 'Disabled'\n");
    wait_until_status_equals(dns1, "Disabled", TEST_TIMEOUT);

    print_message("step: set 'DNS.Relay.Forwarding.dns-1.Enable' to true\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, dns1);
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation: the status of 'DNS.Relay.Forwarding.dns-1.' should be 'Enabled'\n");
    wait_until_status_equals(dns1, "Enabled", TEST_TIMEOUT);

    print_message("step: change 'DNS.Relay.Forwarding.dns-1.Server'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, dns1);
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "8.8.4.4");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation: the status of 'DNS.Relay.Forwarding.dns-1.' should be 'Enabled'\n");
    wait_until_status_equals(dns1, "Enabled", TEST_TIMEOUT);

    print_message("step: remove instance 'DNS.Relay.Forwarding.dns-1.'\n");
    dns1 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dns-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
}

void test_dhcpv4_relay_with_status_enabled(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* dns1 = NULL;
    amxd_object_t* dns2 = NULL;
    amxd_object_t* dns3 = NULL;
    const char* dnsserver = NULL;

    print_message("step: add 1 instance of 'DNS.Relay.Forwarding.' (Type==DHCPv4)\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dns-1");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.dns-1.' should be 'Enabled'\n");
    dns1 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.dns-1.");
    assert_non_null(dns1);
    wait_until_status_equals(dns1, "Enabled", TEST_TIMEOUT);
    print_message("expectation part 2: 'DNS.Relay.Forwarding.dns-1.DNSServer' should have the first DHCPv4 option 6\n");
    handle_events();
    dnsserver = object_da_string(dns1, "DNSServer");
    assert_string_equal(dnsserver, "8.8.8.8");

    print_message("step: add a second instance of 'DNS.Relay.Forwarding.' with the same type and interface\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dns-2");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.dns-2.' should be 'Enabled'\n");
    dns2 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.dns-2.");
    assert_non_null(dns2);
    wait_until_status_equals(dns2, "Enabled", TEST_TIMEOUT);
    print_message("expectation part 2: 'DNS.Relay.Forwarding.dns-2.DNSServer' should have the second DHCPv4 option 6\n");
    handle_events();
    dnsserver = object_da_string(dns2, "DNSServer");
    assert_string_equal(dnsserver, "8.8.4.4");

    print_message("step: add a third instance of 'DNS.Relay.Forwarding.' with the same type and interface\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dns-3");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.dns-3.' should be 'Disabled' because there are only 2 addresses in DHCPv4 option 6\n");
    dns3 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.dns-3.");
    assert_non_null(dns3);
    wait_until_status_equals_but_expect_timeout(dns3, "Enabled", TEST_TIMEOUT);
    status_equals_r(dns3, "Disabled");
    print_message("expectation part 2: 'DNS.Relay.Forwarding.dns-3.DNSServer' should be empty\n");
    handle_events();
    dnsserver = object_da_string(dns3, "DNSServer");
    assert_string_equal(dnsserver, "");

    print_message("step: remove instance 'DNS.Relay.Forwarding.dns-3.'\n");
    dns3 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dns-3");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation : nothing should change for dns-1 and dns-2\n");
    dnsserver = object_da_string(dns1, "DNSServer");
    assert_string_equal(dnsserver, "8.8.8.8");
    dnsserver = object_da_string(dns2, "DNSServer");
    assert_string_equal(dnsserver, "8.8.4.4");

    print_message("step: remove instance 'DNS.Relay.Forwarding.dns-1.'\n");
    dns1 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dns-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation : nothing should change for dns-2\n");
    dnsserver = object_da_string(dns2, "DNSServer");
    assert_string_equal(dnsserver, "8.8.4.4");

    print_message("step: remove instance 'DNS.Relay.Forwarding.dns-2.'\n");
    dns2 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dns-2");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
}

void test_ppp_relay_with_status_enabled(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* dns1 = NULL;
    amxd_object_t* dns2 = NULL;
    amxd_object_t* dns3 = NULL;
    const char* dnsserver = NULL;

    print_message("step: add 1 instance of 'DNS.Relay.Forwarding.' (Type==IPCP)\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "ppp-1");
    amxd_trans_set_value(cstring_t, &trans, "Type", "IPCP");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.ppp-1.' should be 'Enabled'\n");
    dns1 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.ppp-1.");
    assert_non_null(dns1);
    wait_until_status_equals(dns1, "Enabled", TEST_TIMEOUT);
    print_message("expectation part 2: 'DNS.Relay.Forwarding.dns-1.DNSServer' should have the first DHCPv4 option 6\n");
    handle_events();
    dnsserver = object_da_string(dns1, "DNSServer");
    assert_string_equal(dnsserver, "1.2.3.4");

    print_message("step: add a second instance of 'DNS.Relay.Forwarding.' with the same type and interface\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "ppp-2");
    amxd_trans_set_value(cstring_t, &trans, "Type", "IPCP");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.ppp-2.' should be 'Enabled'\n");
    dns2 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.ppp-2.");
    assert_non_null(dns2);
    wait_until_status_equals(dns2, "Enabled", TEST_TIMEOUT);
    print_message("expectation part 2: 'DNS.Relay.Forwarding.ppp-2.DNSServer' should have the second dns server\n");
    handle_events();
    dnsserver = object_da_string(dns2, "DNSServer");
    assert_string_equal(dnsserver, "5.6.7.8");

    print_message("step: add a third instance of 'DNS.Relay.Forwarding.' with the same type and interface\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "ppp-3");
    amxd_trans_set_value(cstring_t, &trans, "Type", "IPCP");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.ppp-3.' should be 'Disabled' because there are only 2 dns servers\n");
    dns3 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.ppp-3.");
    assert_non_null(dns3);
    wait_until_status_equals_but_expect_timeout(dns3, "Enabled", TEST_TIMEOUT);
    status_equals_r(dns3, "Disabled");
    print_message("expectation part 2: 'DNS.Relay.Forwarding.ppp-3.DNSServer' should be empty\n");
    handle_events();
    dnsserver = object_da_string(dns3, "DNSServer");
    assert_string_equal(dnsserver, "");

    print_message("step: remove instance 'DNS.Relay.Forwarding.ppp-3.'\n");
    dns3 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "ppp-3");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation : nothing should change for ppp-1 and ppp-2\n");
    dnsserver = object_da_string(dns1, "DNSServer");
    assert_string_equal(dnsserver, "1.2.3.4");
    dnsserver = object_da_string(dns2, "DNSServer");
    assert_string_equal(dnsserver, "5.6.7.8");

    print_message("step: remove instance 'DNS.Relay.Forwarding.ppp-1.'\n");
    dns1 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "ppp-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation : nothing should change for ppp-2\n");
    dnsserver = object_da_string(dns2, "DNSServer");
    assert_string_equal(dnsserver, "5.6.7.8");

    print_message("step: remove instance 'DNS.Relay.Forwarding.ppp-2.'\n");
    dns2 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "ppp-2");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
}

static amxc_var_t* get_service_args(bool set) {
    amxc_var_t args;
    amxc_var_t* ret;
    const char* function = set ? "test_get_set_service_args" : "test_get_delete_service_args";

    amxc_var_init(&args);
    amxc_var_new(&ret);

    amxm_execute_function("fw", "fw", function, &args, ret);

    amxc_var_clean(&args);

    return ret;
}

#define assert_set_service_not_called() do { \
        var = get_service_args(true); \
        assert_int_equal(amxc_var_is_null(var), 1); \
        amxc_var_delete(&var); \
} while(0);

#define assert_delete_service_not_called() do { \
        var = get_service_args(false); \
        assert_int_equal(amxc_var_is_null(var), 1); \
        amxc_var_delete(&var); \
} while(0);

void test_relay_change_lan_interfaces(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* dns1 = NULL;
    amxc_var_t* var = NULL;
    amxc_var_t* subvar = NULL;
    const amxc_llist_t* list = NULL;

    print_message("step: change 'DNS.Relay.LANInterfaces' to 2 interfaces\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.");
    amxd_trans_set_value(cstring_t, &trans, "LANInterfaces", "Device.Logical.Interface.2.,Device.Logical.Interface.3.");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation: because there are no enabled 'DNS.Relay.Forwarding.' no firewall service should have been added\n");
    assert_set_service_not_called();
    assert_delete_service_not_called();

    print_message("step: add 1 instance of 'DNS.Relay.Forwarding.' (Type==Static)\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dns-1");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "8.8.8.8");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation part 1: the status of 'DNS.Relay.Forwarding.dns-1.' should be 'Enabled'\n");
    dns1 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.dns-1.");
    assert_non_null(dns1);
    wait_until_status_equals(dns1, "Enabled", TEST_TIMEOUT);
    print_message("expectation part 2: two firewall service instances are added: dns-lan and dns-guest (1 for each interface in 'DNS.Relay.LANInterfaces')\n");
    var = get_service_args(true);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 2);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "dns-Logical-2");
    subvar = amxc_var_get_index(var, 1, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "dns-Logical-3");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
    assert_delete_service_not_called();

    print_message("step: remove instance 'DNS.Relay.Forwarding.dns-1.'\n");
    dns1 = NULL;
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dns-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("expectation: two firewall service instances are removed: dns-lan and dns-guest (1 for each interface in 'DNS.Relay.LANInterfaces')\n");
    assert_set_service_not_called();
    var = get_service_args(false);
    list = amxc_var_constcast(amxc_llist_t, var);
    assert_int_equal(amxc_llist_size(list), 2);
    subvar = amxc_var_get_index(var, 0, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "dns-Logical-2");
    subvar = amxc_var_get_index(var, 1, AMXC_VAR_FLAG_DEFAULT);
    assert_non_null(subvar);
    assert_string_equal(GET_CHAR(subvar, "id"), "dns-Logical-3");
    amxc_var_delete(&var);
    subvar = NULL;
    list = NULL;
}

void test_can_stop_plugin(UNUSED void** state) {
    assert_int_equal(_tr181_dns_main(1, dm, parser), 0);
}
