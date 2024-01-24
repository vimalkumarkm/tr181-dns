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
#include "test_dns_host.h"
#include "mock.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

int test_setup(UNUSED void** state) {
    dns_unit_test_setup(&dm, &parser, NULL);
    return 0;
}

int test_teardown(UNUSED void** state) {
    dns_unit_test_teardown();
    return 0;
}

void test_firewall_open(UNUSED void** state) {
    amxd_trans_t trans;
    nss_t service[] = {
        {.id = "dns-1", .interface = "Device.Logical.Interface.2.", .protocol = "17,6", .enable = true, .ipversion = 0, .destination_port = 53},
        {.id = "dns-2", .interface = "Device.Logical.Interface.3.", .protocol = "17,6", .enable = true, .ipversion = 0, .destination_port = 53},
    };
    amxc_var_t* s1 = new_set_service(&service[0]);
    amxc_var_t* s2 = new_set_service(&service[1]);
    amxc_var_t* i1 = new_set_interface("br-lan");
    amxc_var_t* i2 = new_set_interface("br-guest");

    print_message("step: change 'DNS.Relay.Config' to 2 instances\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config.");
    amxd_trans_add_inst(&trans, 0, "lan-1");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.2.");
    amxd_trans_select_pathf(&trans, ".^");
    amxd_trans_add_inst(&trans, 0, "lan-2");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.3.");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: two firewall service instances are added: dns-lan and dns-guest (1 for each interface in 'DNS.Relay.Config')\n");
    expect_check(unit_tests_set_interface, args, interface_equal_check, i1);
    expect_check(unit_tests_set_interface, args, interface_equal_check, i2);
    expect_check(unit_tests_set_service, args, service_equal_check, s1);
    expect_check(unit_tests_set_service, args, service_equal_check, s2);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s2);
    amxc_var_delete(&i1);
    amxc_var_delete(&i2);
}

void test_host_add(UNUSED void** state) {
    amxd_trans_t trans;

    print_message("step: add 1 instance of 'DNS.Host.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.");
    amxd_trans_add_inst(&trans, 0, "host-1");
    amxd_trans_set_value(cstring_t, &trans, "Name", "example.com");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.2.");
    print_message("expectation: 'add_host' of the dns controller is not called because there are no instances of IPAddress\n");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
}

void test_host_address_add(UNUSED void** state) {
    amxd_trans_t trans;
    nah_t host[] = {
        {.name = "example.com", .interface = "br-lan", .ipv4_addresses = "192.168.1.100", .ipv6_addresses = ""},
    };
    amxc_var_t* h1 = new_add_host(&host[0]);

    print_message("step: add 1 instance of 'DNS.Host.host-1.IPAddress'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.IPAddress");
    amxd_trans_add_inst(&trans, 0, "address-1");
    amxd_trans_set_value(cstring_t, &trans, "IPAddress", "192.168.1.100");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'add_host' of the dns controller is called because there are instances of IPAddress\n");
    expect_check(unit_tests_add_host, args, host_equal_check, h1);
    handle_events();

    amxc_var_delete(&h1);
}

void test_host_change_enable(UNUSED void** state) {
    amxd_trans_t trans;
    nrh_t host_to_remove[] = {
        {.name = "example.com", .interface = "br-lan"},
    };
    amxc_var_t* h1 = new_remove_host(&host_to_remove[0]);
    nah_t host_to_add[] = {
        {.name = "example.com", .interface = "br-lan", .ipv4_addresses = "192.168.1.100", .ipv6_addresses = ""},
    };
    amxc_var_t* h2 = new_add_host(&host_to_add[0]);

    print_message("step: change parameter 'DNS.Host.host-1.Enable' to false\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.");
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_remove_host, args, host_equal_check, h1);
    amxd_trans_clean(&trans);
    print_message("expectation: 'remove_host' of the dns controller is called\n");
    handle_events();

    print_message("step: change parameter 'DNS.Host.host-1.Enable' to enable\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'add_host' of the dns controller is called\n");
    expect_check(unit_tests_add_host, args, host_equal_check, h2);
    handle_events();

    amxc_var_delete(&h1);
    amxc_var_delete(&h2);
}

void test_host_change_name(UNUSED void** state) {
    amxd_trans_t trans;
    nrh_t host_to_remove[] = {
        {.name = "example.com", .interface = "br-lan"},
    };
    amxc_var_t* h1 = new_remove_host(&host_to_remove[0]);
    nah_t host_to_add[] = {
        {.name = "another.com", .interface = "br-lan", .ipv4_addresses = "192.168.1.100", .ipv6_addresses = ""},
    };
    amxc_var_t* h2 = new_add_host(&host_to_add[0]);

    print_message("step: change parameter 'DNS.Host.host-1.Name'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.");
    amxd_trans_set_value(cstring_t, &trans, "Name", host_to_add[0].name);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    expect_check(unit_tests_remove_host, args, host_equal_check, h1);
    amxd_trans_clean(&trans);
    print_message("expectation: 'remove_host' and then 'add_host' of the dns controller are called\n");
    expect_check(unit_tests_add_host, args, host_equal_check, h2);
    handle_events();

    amxc_var_delete(&h1);
    amxc_var_delete(&h2);
}

void test_host_change_interface(UNUSED void** state) {
    amxd_trans_t trans;
    nrh_t host_to_remove[] = {
        {.name = "another.com", .interface = "br-lan"},
    };
    amxc_var_t* h1 = new_remove_host(&host_to_remove[0]);
    nah_t host_to_add[] = {
        {.name = "another.com", .interface = "br-guest", .ipv4_addresses = "192.168.1.100", .ipv6_addresses = ""},
    };
    amxc_var_t* h2 = new_add_host(&host_to_add[0]);

    print_message("step: change parameter 'DNS.Host.host-1.Interface'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.3.");
    expect_check(unit_tests_remove_host, args, host_equal_check, h1);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'remove_host' and then 'add_host' of the dns controller are called\n");
    expect_check(unit_tests_add_host, args, host_equal_check, h2);
    handle_events();

    amxc_var_delete(&h1);
    amxc_var_delete(&h2);
}

void test_host_address_add_second(UNUSED void** state) {
    amxd_trans_t trans;
    nah_t host[] = {
        {.name = "another.com", .interface = "br-guest", .ipv4_addresses = "192.168.1.200", .ipv6_addresses = ""},
    };
    amxc_var_t* h1 = new_add_host(&host[0]);

    print_message("step: add another instance of 'DNS.Host.host-1.IPAddress'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.IPAddress");
    amxd_trans_add_inst(&trans, 0, "address-2");
    amxd_trans_set_value(cstring_t, &trans, "IPAddress", "192.168.1.200");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'add_host' of the dns controller is called\n");
    expect_check(unit_tests_add_host, args, host_equal_check, h1);
    handle_events();

    amxc_var_delete(&h1);
}

void test_host_address_change_second(UNUSED void** state) {
    amxd_trans_t trans;
    nah_t host[] = {
        {.name = "another.com", .interface = "br-guest", .ipv4_addresses = "192.168.1.200", .ipv6_addresses = ""},
        {.name = "another.com", .interface = "br-guest", .ipv4_addresses = "192.168.1.102", .ipv6_addresses = ""},
    };
    amxc_var_t* h1 = new_add_host(&host[0]); // reuse 'new_add_host' for 'remove_host_address' because the args are the same
    amxc_var_t* h2 = new_add_host(&host[1]);

    print_message("step: change parameter 'DNS.Host.host-1.IPAddress.address-2.IPAddress'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.IPAddress.address-2.");
    amxd_trans_set_value(cstring_t, &trans, "IPAddress", "192.168.1.102");
    expect_check(unit_tests_remove_host_address, args, host_equal_check, h1);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'remove_host_address' and then 'add_host' of the dns controller is called\n");
    expect_check(unit_tests_add_host, args, host_equal_check, h2);
    handle_events();

    amxc_var_delete(&h1);
    amxc_var_delete(&h2);
}

void test_host_address_remove_second(UNUSED void** state) {
    amxd_trans_t trans;
    nah_t host[] = {
        {.name = "another.com", .interface = "br-guest", .ipv4_addresses = "192.168.1.102", .ipv6_addresses = ""},
    };
    amxc_var_t* h1 = new_add_host(&host[0]); // reuse 'new_add_host' for 'remove_host_address' because the args are the same

    print_message("step: remove 'DNS.Host.host-1.IPAddress.address-2.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-1.IPAddress.");
    amxd_trans_del_inst(&trans, 0, "address-2");
    expect_check(unit_tests_remove_host_address, args, host_equal_check, h1);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'remove_host_address' of the dns controller is called\n");
    handle_events();

    amxc_var_delete(&h1);
}

void test_host_remove(UNUSED void** state) {
    amxd_trans_t trans;
    nrh_t host[] = {
        {.name = "another.com", .interface = "br-guest"},
    };
    amxc_var_t* h1 = new_remove_host(&host[0]);
    nah_t add_host[] = {
        {.name = "another.com", .interface = "br-guest", .ipv4_addresses = "192.168.1.100", .ipv6_addresses = ""},
    };
    amxc_var_t* h2 = new_add_host(&add_host[0]); // reuse 'new_add_host' for 'remove_host_address' because the args are the same

    print_message("step: remove 'DNS.Host.host-1.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.");
    amxd_trans_del_inst(&trans, 0, "host-1");
    expect_check(unit_tests_remove_host_address, args, host_equal_check, h2);
    expect_check(unit_tests_remove_host, args, host_equal_check, h1);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    print_message("expectation: 'remove_host' of the dns controller is called\n");
    handle_events();

    amxc_var_delete(&h1);
    amxc_var_delete(&h2);
}

void test_2_hosts_with_same_interface(UNUSED void** state) {
    amxd_trans_t trans;
    nah_t host_to_add[] = {
        {.name = "host1.com", .interface = "br-lan", .ipv4_addresses = "", .ipv6_addresses = "::21"},
        {.name = "host2.com", .interface = "br-lan", .ipv4_addresses = "", .ipv6_addresses = "::22"},
        {.name = "host2.com", .interface = "br-guest", .ipv4_addresses = "", .ipv6_addresses = "::22"},
        {.name = "host2.com", .interface = "br-guest2", .ipv4_addresses = "", .ipv6_addresses = "::22"},
    };
    nrh_t host_to_remove[] = {
        {.name = "host1.com", .interface = "br-lan"},
        {.name = "host2.com", .interface = "br-lan"},
        {.name = "host2.com", .interface = "br-guest"},
        {.name = "host2.com", .interface = "br-guest2"},
    };
    amxc_var_t* h1 = new_add_host(&host_to_add[0]);
    amxc_var_t* h1_b = new_remove_host(&host_to_remove[0]);
    amxc_var_t* h2 = new_add_host(&host_to_add[1]);
    amxc_var_t* h2_b = new_remove_host(&host_to_remove[1]);
    amxc_var_t* h3 = new_add_host(&host_to_add[2]);
    amxc_var_t* h3_b = new_remove_host(&host_to_remove[2]);
    amxc_var_t* h4 = new_add_host(&host_to_add[3]);
    amxc_var_t* h4_b = new_remove_host(&host_to_remove[3]);
    amxc_var_t* i1 = new_set_interface("br-guest");
    amxc_var_t* i2 = new_set_interface("br-guest2");

    print_message("step: add 2 instances of 'DNS.Host.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.");
    amxd_trans_add_inst(&trans, 0, "host-1");
    amxd_trans_set_value(cstring_t, &trans, "Name", "host1.com");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.2.");
    amxd_trans_select_pathf(&trans, ".IPAddress.");
    amxd_trans_add_inst(&trans, 0, "address-1");
    amxd_trans_set_value(cstring_t, &trans, "IPAddress", "::21");
    amxd_trans_select_pathf(&trans, ".^.^.^");
    amxd_trans_add_inst(&trans, 0, "host-2");
    amxd_trans_set_value(cstring_t, &trans, "Name", "host2.com");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.2.");
    amxd_trans_select_pathf(&trans, ".IPAddress.");
    amxd_trans_add_inst(&trans, 0, "address-1");
    amxd_trans_set_value(cstring_t, &trans, "IPAddress", "::22");
    print_message("expectation: 'add_host' of the dns controller is called for each host\n");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    expect_check(unit_tests_add_host, args, host_equal_check, h1);
    expect_check(unit_tests_add_host, args, host_equal_check, h2);
    handle_events();

    print_message("step: change parameter 'DNS.Host.host-2.Interface'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.host-2.");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "Device.Logical.Interface.3.");
    print_message("expectation: 'remove_host_address' and then 'add_host' of the dns controller is called\n");
    expect_check(unit_tests_remove_host, args, host_equal_check, h2_b);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    expect_check(unit_tests_add_host, args, host_equal_check, h3);
    handle_events();

    print_message("step: update query result for 'NetDevName' to 'br-guest2'\n");
    change_netdevname("guest", "br-guest2");
    print_message("expectation: 'remove_interface', 'set_interface', 'remove_host_address' and then 'add_host' of the dns controller is called\n");
    expect_check(unit_tests_remove_interface, args, interface_equal_check, i1);
    expect_check(unit_tests_set_interface, args, interface_equal_check, i2);
    expect_check(unit_tests_remove_host, args, host_equal_check, h3_b);
    expect_check(unit_tests_add_host, args, host_equal_check, h4);
    handle_events();

    print_message("step: remove 2 instances of 'DNS.Host.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Host.");
    amxd_trans_del_inst(&trans, 0, "host-1");
    amxd_trans_del_inst(&trans, 0, "host-2");
    print_message("expectation: 'remove_host' of the dns controller is called for each host\n");
    expect_check(unit_tests_remove_host_address, args, host_equal_check, h4);
    expect_check(unit_tests_remove_host, args, host_equal_check, h4_b);
    expect_check(unit_tests_remove_host_address, args, host_equal_check, h1);
    expect_check(unit_tests_remove_host, args, host_equal_check, h1_b);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();

    amxc_var_delete(&h1);
    amxc_var_delete(&h1_b);
    amxc_var_delete(&h2);
    amxc_var_delete(&h2_b);
    amxc_var_delete(&h3);
    amxc_var_delete(&h3_b);
    amxc_var_delete(&h4);
    amxc_var_delete(&h4_b);
    amxc_var_delete(&i1);
    amxc_var_delete(&i2);
}

void test_firewall_close(UNUSED void** state) {
    amxc_var_t* s1 = new_delete_service("dns-1");
    amxc_var_t* s2 = new_delete_service("dns-2");
    amxc_var_t* i1 = new_set_interface("br-lan");
    amxc_var_t* i2 = new_set_interface("br-guest2");
    amxd_trans_t trans;

    print_message("step: remove all instances of 'DNS.Relay.Config.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Config.");
    amxd_trans_del_inst(&trans, 0, "lan-1");
    amxd_trans_del_inst(&trans, 0, "lan-2");
    print_message("expectation: two firewall service instances are removed: dns-lan and dns-guest (1 for each interface in 'DNS.Relay.Config')\n");
    expect_check(unit_tests_remove_interface, args, interface_equal_check, i2);
    expect_check(unit_tests_remove_interface, args, interface_equal_check, i1);
    expect_check(unit_tests_delete_service, args, service_equal_check, s2);
    expect_check(unit_tests_delete_service, args, service_equal_check, s1);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();

    amxc_var_delete(&s1);
    amxc_var_delete(&s2);
    amxc_var_delete(&i1);
    amxc_var_delete(&i2);
}
