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
#include "test_dns_client.h"
#include "mock.h"

int test_setup(void** state) {
    dns_unit_test_setup(state, true);
    return 0;
}

int test_teardown(void** state) {
    dns_unit_test_teardown(state);
    return 0;
}

void test_client_not_blocked_by_config(UNUSED void** state) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config");
    amxd_trans_add_inst(&trans, 0, "lan-1"); // any instance will do
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.2.");
    amxd_trans_set_value(cstring_t, &trans, "DNSMode", "Dynamic");
    amxd_trans_select_pathf(&trans, "DNS.Client.Server");
    amxd_trans_add_inst(&trans, 0, "client-99");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.IP.Interface.1."); // lo
    amxd_trans_set_value(cstring_t, &trans, "Type", "Static");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "127.0.0.1");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    expect_check_set_service("dns-1", "Device.Logical.Interface.2", "17,6", true, 0, 53); // opens firewall for DNS.Relay.Config
    expect_check_set_interface("br-lan", 4000, 86400, 0);
    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Client.Server.client-99", "Status", "Enabled");

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Client.Server.client-99");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Client.Server.client-99", "Status", "Disabled");

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Client.Server.client-99");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Client.Server.client-99", "Status", "Enabled");
}

void test_wan_learned_dns_not_mirrored_to_client_table(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* relay_entry = NULL;
    amxd_object_t* mirrored_client_entry = NULL;

    expect_check_add_server(true, "eth0", "dhcpv4-1", "8.8.8.8");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dhcpv4-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.IP.Interface.2.");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);

    amxut_bus_handle_events();

    relay_entry = amxd_dm_findf(amxut_bus_dm(), "DNS.Relay.Forwarding.dhcpv4-1.");
    assert_non_null(relay_entry);
    amxut_dm_param_equals(cstring_t, "DNS.Relay.Forwarding.dhcpv4-1", "DNSServer", "8.8.8.8");

    mirrored_client_entry = amxd_dm_findf(amxut_bus_dm(), "DNS.Client.Server.[Type == 'DHCPv4' && DNSServer == '8.8.8.8'].");
    assert_null(mirrored_client_entry);

    expect_check_remove_server("dhcpv4-1");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dhcpv4-1");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    amxut_bus_handle_events();
}

void test_client_dhcpv4_instance_autofills_and_matches_relay(UNUSED void** state) {
    amxd_trans_t trans;
    const char* client_server = NULL;
    const char* relay_server = NULL;

    expect_check_add_server(true, "eth0", "dhcpv4-1", "8.8.8.8");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Client.Server.");
    amxd_trans_add_inst(&trans, 0, "dhcpv4-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.IP.Interface.2.");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Client.Server.dhcpv4-1", "DNSServer", "8.8.8.8");
    amxut_dm_param_equals(cstring_t, "DNS.Client.Server.dhcpv4-1", "Status", "Enabled");

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "dhcpv4-1");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.IP.Interface.2.");
    amxd_trans_set_value(cstring_t, &trans, "Type", "DHCPv4");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Relay.Forwarding.dhcpv4-1", "DNSServer", "8.8.8.8");
    amxut_dm_param_equals(cstring_t, "DNS.Relay.Forwarding.dhcpv4-1", "Status", "Enabled");

    client_server = GET_CHAR(amxd_object_get_param_value(amxd_dm_findf(amxut_bus_dm(), "DNS.Client.Server.dhcpv4-1."), "DNSServer"), NULL);
    relay_server = GET_CHAR(amxd_object_get_param_value(amxd_dm_findf(amxut_bus_dm(), "DNS.Relay.Forwarding.dhcpv4-1."), "DNSServer"), NULL);
    assert_non_null(client_server);
    assert_non_null(relay_server);
    assert_string_equal(client_server, relay_server);

    expect_check_remove_server("dhcpv4-1");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Client.Server.");
    amxd_trans_del_inst(&trans, 0, "dhcpv4-1");
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "dhcpv4-1");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
    amxut_bus_handle_events();
}
