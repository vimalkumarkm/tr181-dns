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
#include <amxb/amxb.h>

#include "mock.h"
#include "mock_dns.h"

#include "test_module.h"

static amxd_dm_t* dm = NULL;
static amxo_parser_t* parser = NULL;

int test_setup(UNUSED void** state) {
    dns_unit_test_setup(&dm, &parser);

    return 0;
}

int test_teardown(UNUSED void** state) {
    dns_unit_test_teardown();

    return 0;
}

void test_set_forwarding(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    na_t forwarding[] = {
        { .alias = "forwarding-1", .dnsserver = "", .interface = "", .type = "", .enable = false},
    };
    amxc_var_t* f1 = new_add_forwarding(&forwarding[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", forwarding[0].alias);
    amxc_var_add_key(bool, &args, "AddInstance", true);

    print_message("Call SetForwarding with Alias should pass if AddInstance==true\n");
    rv = amxb_call(bus, "DNS.", "SetForwarding", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_forwarding_added, data, data_equal_check, f1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&f1);
}

void test_set_forwarding_to_change_instance(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    nc_t forwarding[] = {
        { .alias = "forwarding-1", .dnsserver = "8.8.8.8", .interface = "Device.IP.Interface.2.", .enable = true },
    };
    amxc_var_t* f1 = new_change_forwarding(&forwarding[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", forwarding[0].alias);
    amxc_var_add_key(cstring_t, &args, "DNSServer", forwarding[0].dnsserver);
    amxc_var_add_key(cstring_t, &args, "Interface", forwarding[0].interface);
    amxc_var_add_key(bool, &args, "Enable", forwarding[0].enable);

    print_message("Call SetForwarding with Alias to modify existing instance\n");
    rv = amxb_call(bus, "DNS.", "SetForwarding", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_forwarding_changed, data, data_equal_check, f1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&f1);
}

void test_delete_forwarding(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    na_t forwarding[] = {
        { .alias = "forwarding-1", .dnsserver = "8.8.8.8", .interface = "Device.IP.Interface.2.", .type = "", .enable = true},
    };
    amxc_var_t* f1 = new_add_forwarding(&forwarding[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", forwarding[0].alias);

    print_message("Call DeleteForwarding with Alias\n");
    rv = amxb_call(bus, "DNS.", "DeleteForwarding", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_forwarding_removed, data, data_equal_check, f1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&f1);
}

void test_set_server(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    na_t server[] = {
        { .alias = "server-1", .dnsserver = "", .interface = "", .enable = false, .type = "" },
    };
    amxc_var_t* s1 = new_add_server(&server[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", server[0].alias);
    amxc_var_add_key(bool, &args, "AddInstance", true);

    print_message("Call SetServer with Alias should pass if AddInstance==true\n");
    rv = amxb_call(bus, "DNS.", "SetServer", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_server_added, data, data_equal_check, s1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&s1);
}

void test_set_server_to_change_instance(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    nc_t server[] = {
        { .alias = "server-1", .dnsserver = "8.8.8.8", .interface = "Device.IP.Interface.2.", .enable = true },
    };
    amxc_var_t* s1 = new_change_server(&server[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", server[0].alias);
    amxc_var_add_key(cstring_t, &args, "DNSServer", server[0].dnsserver);
    amxc_var_add_key(cstring_t, &args, "Interface", server[0].interface);
    amxc_var_add_key(bool, &args, "Enable", server[0].enable);

    print_message("Call SetServer with Alias to modify existing instance\n");
    rv = amxb_call(bus, "DNS.", "SetServer", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_server_changed, data, data_equal_check, s1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&s1);
}

void test_delete_server(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    na_t server[] = {
        { .alias = "server-1", .dnsserver = "8.8.8.8", .interface = "Device.IP.Interface.2.", .type = "", .enable = true},
    };
    amxc_var_t* s1 = new_add_server(&server[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", server[0].alias);

    print_message("Call DeleteServer with Alias\n");
    rv = amxb_call(bus, "DNS.", "DeleteServer", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_server_removed, data, data_equal_check, s1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&s1);
}

void test_set_host(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    nah_t host[] = {
        { .alias = "host-1", .interface = "", .origin = "", .name = "", .enable = false },
    };
    amxc_var_t* h1 = new_add_host(&host[0]);
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", host[0].alias);

    print_message("Call SetHost with Alias should pass\n");
    rv = amxb_call(bus, "DNS.", "SetHost", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_host_added, data, data_equal_check, h1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&h1);
}

void test_set_host_to_change_instance(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    nch_t host[] = {
        {.alias = "host-1", .name = "example.com", .interface = "Device.Logical.Interface.3.", .origin = "Static", .enable = true},
    };
    amxc_var_t* h1 = new_change_host(&host[0]);
    amxc_var_t* ip_addresses = new_host_addresses(host[0].alias, "192.168.1.100,192.168.1.101,192.168.1.102");
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", "host-1");
    amxc_var_add_key(cstring_t, &args, "Name", "example.com");
    amxc_var_add_key(cstring_t, &args, "Interface", "Device.Logical.Interface.3.");
    amxc_var_add_key(cstring_t, &args, "Origin", "Static");
    amxc_var_add_key(cstring_t, &args, "IPAddresses", "192.168.1.100,192.168.1.101,192.168.1.102");
    amxc_var_add_key(bool, &args, "Enable", true);

    print_message("Call SetHost with Alias should pass\n");
    rv = amxb_call(bus, "DNS.", "SetHost", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    expect_check(_unit_test_host_changed, data, data_equal_check, h1);
    amxc_var_for_each(ip_address, ip_addresses) {
        expect_check(_unit_test_host_address_added, data, data_equal_check, ip_address);
    }
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&h1);
    amxc_var_delete(&ip_addresses);
}

void test_remove_ip_from_host(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    amxc_var_t* ip_addresses = new_host_addresses("host-1", "192.168.1.101");
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", "host-1");
    amxc_var_add_key(cstring_t, &args, "IPAddresses", "192.168.1.101");

    print_message("Call RemoveIPFromHost with Alias should pass\n");
    rv = amxb_call(bus, "DNS.", "RemoveIPFromHost", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    amxc_var_for_each(ip_address, ip_addresses) {
        expect_check(_unit_test_host_address_removed, data, data_equal_check, ip_address);
    }
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&ip_addresses);
}

void test_set_host_to_change_address_exclusive(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    const char* alias = "host-1";
    amxc_var_t* removed_ip_addresses = new_host_addresses(alias, "192.168.1.100,192.168.1.102");
    amxc_var_t* added_ip_addresses = new_host_addresses(alias, "192.168.1.101,192.168.1.103");
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", alias);
    amxc_var_add_key(cstring_t, &args, "IPAddresses", "192.168.1.101,192.168.1.103");
    amxc_var_add_key(bool, &args, "Exclusive", true);

    print_message("Call SetHost with Alias should pass\n");
    rv = amxb_call(bus, "DNS.", "SetHost", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    amxc_var_for_each(ip_address, removed_ip_addresses) {
        expect_check(_unit_test_host_address_removed, data, data_equal_check, ip_address);
    }
    amxc_var_for_each(ip_address, added_ip_addresses) {
        expect_check(_unit_test_host_address_added, data, data_equal_check, ip_address);
    }
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&removed_ip_addresses);
    amxc_var_delete(&added_ip_addresses);
}

void test_set_host_add_ip_address(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    const char* alias = "host-1";
    amxc_var_t* ip_addresses = new_host_addresses(alias, "192.168.1.102");
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", alias);
    amxc_var_add_key(cstring_t, &args, "IPAddresses", "192.168.1.102");

    print_message("Call SetHost with Alias should pass\n");
    rv = amxb_call(bus, "DNS.", "SetHost", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    amxc_var_for_each(ip_address, ip_addresses) {
        expect_check(_unit_test_host_address_added, data, data_equal_check, ip_address);
    }
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&ip_addresses);
}

void test_remove_host(UNUSED void** state) {
    amxb_bus_ctx_t* bus = amxb_be_who_has("DNS.");
    amxc_var_t args;
    amxc_var_t ret;
    nah_t host[] = {
        { .alias = "host-1", .name = "example.com", .interface = "Device.Logical.Interface.3.", .origin = "Static", .enable = true },
    };
    amxc_var_t* h1 = new_add_host(&host[0]);
    amxc_var_t* ip_addresses = new_host_addresses("host-1", "192.168.1.101,192.168.1.103,192.168.1.102");
    int rv = -1;

    assert_non_null(bus);

    amxc_var_init(&args);
    amxc_var_init(&ret);
    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "Alias", "host-1");

    print_message("Call RemoveHost with Alias should pass\n");
    rv = amxb_call(bus, "DNS.", "RemoveHost", &args, &ret, 1);
    assert_int_equal(rv, AMXB_STATUS_OK);
    amxc_var_for_each(ip_address, ip_addresses) {
        expect_check(_unit_test_host_address_removed, data, data_equal_check, ip_address);
    }
    expect_check(_unit_test_host_removed, data, data_equal_check, h1);
    handle_events();

    amxc_var_clean(&args);
    amxc_var_clean(&ret);
    amxc_var_delete(&ip_addresses);
    amxc_var_delete(&h1);
}