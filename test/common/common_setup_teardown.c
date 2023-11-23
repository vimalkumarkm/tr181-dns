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
#include <amxd/amxd_object.h>
#include <amxd/amxd_transaction.h>
#include <amxd/amxd_path.h>
#include <amxo/amxo.h>
#include <amxb/amxb.h>
#include <amxm/amxm.h>

#include "mock.h"
#include "dummy_backend.h"
#include "mock_netmodel.h"
#include "dm_relay.h"
#include "dm_client.h"
#include "dm_common.h"
#include "dm_host.h"
#include "dm_fwzone.h"
#include "dm_rebind.h"
#include "tr181-dns.h"
#include "common_test_dns_rebind.h"
#include "dm_validators.h"

static amxd_dm_t* g_dm = NULL;
static amxo_parser_t* g_parser = NULL;

void handle_events(void) {
    while(amxp_signal_read() == 0) {
    }
}

amxd_dm_t* unit_tests_dm(void) {
    return g_dm;
}

void dns_unit_test_setup(amxd_dm_t** dm, amxo_parser_t** parser, const char* odl) {
    amxd_object_t* root = NULL;
    amxm_module_t* mod = NULL;
    int retval = 0;
    const char* default_odl =
        "%config {"
        "    prefix_ = \"\";"
        "    include-dirs = ["
        "        \"../../odl/\""
        "    ];"
        "    modules = {"
        "        dns-directory = \"../common/modules/\","
        "        fw-directory = \"../common/modules/\","
        "        failover-controller = \"\""
        "    };"
        "}"
        "include \"tr181-dns_definition.odl\";"
        "%define {"
        "}"
        "%populate {"
        "    object DNS {"
        "        parameter SupportedDNSControllers = \"mod-dns-dummy\";"
        "        parameter DNSController = \"mod-dns-dummy\";"
        "    }"
        "}";

    if(odl == NULL) {
        odl = default_odl;
    }

    assert_int_equal(amxd_dm_new(&g_dm), amxd_status_ok);
    assert_int_equal(amxo_parser_new(&g_parser), 0);

    root = amxd_dm_get_root(g_dm);
    assert_non_null(root);

    //events
    amxo_resolver_ftab_add(g_parser, "app_start", AMXO_FUNC(_app_start));
    amxo_resolver_ftab_add(g_parser, "common_dnsservers_changed", AMXO_FUNC(_common_dnsservers_changed));
    amxo_resolver_ftab_add(g_parser, "common_netdevname_changed", AMXO_FUNC(_common_netdevname_changed));
    amxo_resolver_ftab_add(g_parser, "common_cleanup", AMXO_FUNC(_common_cleanup));
    amxo_resolver_ftab_add(g_parser, "forwarding_added", AMXO_FUNC(_forwarding_added));
    amxo_resolver_ftab_add(g_parser, "sub_enable_changed", AMXO_FUNC(_sub_enable_changed));
    amxo_resolver_ftab_add(g_parser, "interface_changed", AMXO_FUNC(_interface_changed));
    amxo_resolver_ftab_add(g_parser, "dnsserver_changed", AMXO_FUNC(_dnsserver_changed));
    amxo_resolver_ftab_add(g_parser, "config_added", AMXO_FUNC(_config_added));
    amxo_resolver_ftab_add(g_parser, "config_changed", AMXO_FUNC(_config_changed));
    amxo_resolver_ftab_add(g_parser, "config_on_destroy", AMXO_FUNC(_config_on_destroy));
    amxo_resolver_ftab_add(g_parser, "lan_interface_netdevname_changed", AMXO_FUNC(_lan_interface_netdevname_changed));
    amxo_resolver_ftab_add(g_parser, "enable_changed", AMXO_FUNC(_enable_changed));

    amxo_resolver_ftab_add(g_parser, "server_added", AMXO_FUNC(_server_added));

    amxo_resolver_ftab_add(g_parser, "fwzone_added", AMXO_FUNC(_fwzone_added));
    amxo_resolver_ftab_add(g_parser, "fwzone_forwarding_added", AMXO_FUNC(_fwzone_forwarding_added));
    amxo_resolver_ftab_add(g_parser, "fwzone_enable_changed", AMXO_FUNC(_fwzone_enable_changed));
    amxo_resolver_ftab_add(g_parser, "fwzone_name_changed", AMXO_FUNC(_fwzone_name_changed));
    amxo_resolver_ftab_add(g_parser, "fwzone_cleanup", AMXO_FUNC(_fwzone_cleanup));

    amxo_resolver_ftab_add(g_parser, "host_added", AMXO_FUNC(_host_added));
    amxo_resolver_ftab_add(g_parser, "host_removed", AMXO_FUNC(_host_removed));
    amxo_resolver_ftab_add(g_parser, "host_name_changed", AMXO_FUNC(_host_name_changed));
    amxo_resolver_ftab_add(g_parser, "host_interface_changed", AMXO_FUNC(_host_interface_changed));
    amxo_resolver_ftab_add(g_parser, "host_enable_changed", AMXO_FUNC(_host_enable_changed));
    amxo_resolver_ftab_add(g_parser, "host_address_added", AMXO_FUNC(_host_address_added));
    amxo_resolver_ftab_add(g_parser, "host_address_changed", AMXO_FUNC(_host_address_changed));
    amxo_resolver_ftab_add(g_parser, "host_address_removed", AMXO_FUNC(_host_address_removed));
    amxo_resolver_ftab_add(g_parser, "host_netdevname_changed", AMXO_FUNC(_host_netdevname_changed));

    amxo_resolver_ftab_add(g_parser, "rebind_changed", AMXO_FUNC(_rebind_changed));
    amxo_resolver_ftab_add(g_parser, "rebind_config_event", AMXO_FUNC(_rebind_config_event));

    amxo_resolver_ftab_add(g_parser, "is_valid_ip_range", AMXO_FUNC(_is_valid_ip_range));
    amxo_resolver_ftab_add(g_parser, "is_private_ip_range", AMXO_FUNC(_is_private_ip_range));

    amxo_resolver_ftab_add(g_parser, "FlushCache", AMXO_FUNC(_FlushCache));

    // to be able to use cmocka's expect_check
    amxm_module_register(&mod, NULL, "unit_tests");
    amxm_module_add_function(mod, "fw_set_service", unit_tests_set_service);
    amxm_module_add_function(mod, "fw_delete_service", unit_tests_delete_service);
    amxm_module_add_function(mod, "dns_add_server", unit_tests_add_server);
    amxm_module_add_function(mod, "dns_remove_server", unit_tests_remove_server);
    amxm_module_add_function(mod, "dns_set_interface", unit_tests_set_interface);
    amxm_module_add_function(mod, "dns_remove_interface", unit_tests_remove_interface);
    amxm_module_add_function(mod, "dns_add_host", unit_tests_add_host);
    amxm_module_add_function(mod, "dns_remove_host", unit_tests_remove_host);
    amxm_module_add_function(mod, "dns_remove_host_address", unit_tests_remove_host_address);
    amxm_module_add_function(mod, "dns_enable_changed", unit_tests_enable_changed);
    amxm_module_add_function(mod, "dns_rebind_changed", unit_tests_rebind_changed);

    mock_netmodel_init(g_dm, g_parser, root);

    dummy_backend_init(g_dm, g_parser);

    retval = amxo_parser_parse_string(g_parser, odl, root);
    printf("PARSER MESSAGE = %s\n", amxc_string_get(&g_parser->msg, 0));
    assert_int_equal(retval, 0);

    assert_int_equal(_tr181_dns_main(AMXO_START, g_dm, g_parser), 0);
    handle_events();

    amxp_sigmngr_emit_signal(&g_dm->sigmngr, "app:start", NULL);
    handle_events();

    *dm = g_dm;
    *parser = g_parser;
}

void dns_unit_test_teardown(void) {
    assert_int_equal(_tr181_dns_main(AMXO_STOP, g_dm, g_parser), 0);

    amxp_sigmngr_emit_signal(&g_dm->sigmngr, "app:stop", NULL);
    handle_events();

    mock_netmodel_clean();

    dummy_backend_clean();

    amxo_parser_delete(&g_parser);
    amxd_dm_delete(&g_dm);
}