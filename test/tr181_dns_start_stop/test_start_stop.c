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

#include "dm_relay.h"
#include "tr181-dns.h"
#include "test_start_stop.h"
#include "mock.h"

static amxd_dm_t _dm;
static amxd_dm_t* dm = &_dm;
static amxo_parser_t _parser;
static amxo_parser_t* parser = &_parser;

int test_setup(UNUSED void** state) {
    amxd_object_t* root = NULL;
    int retval = 0;
    const char* odl =
        "%config {"
        "    include-dirs = ["
        "        \"../../odl/\""
        "    ];"
        "    modules = {"
        "        directory = \"" MOD_DIR "\""
        "    };"
        "}"
        "include \"tr181-dns_definition.odl\";"
        "%define {"
        "}";

    assert_int_equal(amxd_dm_init(dm), amxd_status_ok);
    assert_int_equal(amxo_parser_init(parser), 0);

    root = amxd_dm_get_root(dm);
    assert_non_null(root);

    amxo_resolver_ftab_add(parser, "enable_changed", AMXO_FUNC(_enable_changed));
    amxo_resolver_ftab_add(parser, "forwarding_changed", AMXO_FUNC(_forwarding_changed));
    amxo_resolver_ftab_add(parser, "forwarding_added_or_removed", AMXO_FUNC(_forwarding_added_or_removed));

    test_init_dummy_dm(dm, parser);

    retval = amxo_parser_parse_string(parser, odl, root);
    printf("PARSER MESSAGE = %s\n", amxc_string_get(&parser->msg, 0));
    assert_int_equal(retval, 0);

    handle_events();

    return 0;
}

int test_teardown(UNUSED void** state) {
    test_clean_dummy_dm(dm, parser);

    amxo_parser_clean(parser);
    amxd_dm_clean(dm);

    return 0;
}

void test_can_start_plugin(UNUSED void** state) {
    assert_int_equal(_tr181_dns_main(0, dm, parser), 0);
}

#define assert_status_is(O, S) do { \
        amxc_var_t params; \
        amxc_var_init(&params); \
        assert_int_equal(amxd_object_get_params(O, &params, amxd_dm_access_protected), 0); \
        amxc_var_dump(&params, STDOUT_FILENO); \
        assert_string_equal(GET_CHAR(&params, "Status"), S); \
        amxc_var_clean(&params); \
} while(0);

#define assert_sigalarm() do { \
        assert_int_equal(received_sigalrm_before_timeout(), 0); \
} while(0);

#define assert_not_sigalarm() do { \
        assert_int_equal(received_sigalrm_before_timeout(), 1); \
} while(0);

#define set_enable_with_transaction(T, D, O, E) do { \
        amxd_trans_init(T); \
        amxd_trans_select_object(T, O); \
        amxd_trans_set_value(bool, T, "Enable", E); \
        assert_int_equal(amxd_trans_apply(T, D), 0); \
        amxd_trans_clean(T); \
        handle_events(); \
} while(0);

void test_forwarding(UNUSED void** state) {
    amxd_trans_t trans;
    amxd_object_t* google1 = NULL;
    amxd_object_t* google2 = NULL;
    amxd_object_t* relay = amxd_dm_findf(dm, "DNS.Relay.");
    const fn_counter_t* count_ptr = test_get_fn_counter();
    unsigned int count = count_ptr->commit_count;

    assert_non_null(relay);

    print_message("step: add 2 instances\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_add_inst(&trans, 0, "google-1");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "8.8.8.8");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_select_pathf(&trans, ".^");
    amxd_trans_add_inst(&trans, 0, "google-2");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "8.8.4.4");
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: there should be 2 new instances of 'DNS.Relay.Forwarding.' and DNS.Relay.Forwarding.{i}.Status should be 'Enabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    google1 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.google-1.");
    assert_non_null(google1);
    google2 = amxd_dm_findf(dm, "DNS.Relay.Forwarding.google-2.");
    assert_non_null(google2);
    assert_status_is(google1, "Enabled");
    assert_status_is(google2, "Enabled");

    print_message("step: disable instance 'google-1'\n");
    set_enable_with_transaction(&trans, dm, google1, false);
    print_message("check: DNS.Relay.Forwarding.google-1.Status should have changed\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google1, "Disabled");
    assert_status_is(google2, "Enabled");

    print_message("step: disable 'DNS.Relay.'\n");
    set_enable_with_transaction(&trans, dm, relay, false);
    print_message("check: DNS.Relay.Status should be 'Disabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(relay, "Disabled");
    assert_status_is(google2, "Disabled");

    print_message("step: re-enable instance 'google-1'\n");
    set_enable_with_transaction(&trans, dm, google1, true);
    print_message("check: 'DNS.Relay.Forwarding.google-1.Status' should be 'Disabled' because 'DNS.Relay.Status' is 'Disabled'\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count); // DNS.Relay is still disabled so no uci commit
    assert_status_is(google1, "Disabled");
    assert_status_is(google2, "Disabled");

    print_message("step: enable DNS.Relay.\n");
    set_enable_with_transaction(&trans, dm, relay, true);
    print_message("check: 'DNS.Relay.Status' should be 'Enabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(relay, "Enabled");
    assert_status_is(google1, "Enabled");
    assert_status_is(google2, "Enabled");

    print_message("step: disable 'DNS.Relay.'\n");
    set_enable_with_transaction(&trans, dm, relay, false);
    print_message("check: DNS.Relay.Status should be 'Disabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(relay, "Disabled");

    print_message("step: disable instance 'google-2'\n");
    set_enable_with_transaction(&trans, dm, google2, false);
    print_message("check: no uci commit because DNS.Relay is still disabled\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    assert_status_is(google2, "Disabled");

    print_message("step: enable all\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, relay);
    amxd_trans_set_value(bool, &trans, "Enable", true);
    amxd_trans_select_object(&trans, google2);
    amxd_trans_set_value(bool, &trans, "Enable", true);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: 'DNS.Relay.Status' should be 'Enabled' and 'DNS.Relay.Forwarding.google-2.Status' should be 'Enabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(relay, "Enabled");
    assert_status_is(google1, "Enabled");
    assert_status_is(google2, "Enabled");

    print_message("step: disable all instances of 'DNS.Relay.Forwarding.'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, google1);
    amxd_trans_set_value(bool, &trans, "Enable", false);
    amxd_trans_select_object(&trans, google2);
    amxd_trans_set_value(bool, &trans, "Enable", false);
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: all instances of 'DNS.Relay.Forwarding.' should be 'Disabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google1, "Disabled");
    assert_status_is(google2, "Disabled");

    print_message("step: disable 'DNS.Relay.'\n");
    set_enable_with_transaction(&trans, dm, relay, false);
    print_message("check: 'DNS.Relay.Status' should be 'Disabled'\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count); // no uci commit because there are no enabled forwardings
    assert_status_is(relay, "Disabled");

    print_message("step: enable DNS.Relay.\n");
    set_enable_with_transaction(&trans, dm, relay, true);
    print_message("check: 'DNS.Relay.Status' should be 'Enabled'\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count); // no uci commit because there are no enabled forwardings
    assert_status_is(relay, "Enabled");

    print_message("step: re-enable instance 'google-1'\n");
    set_enable_with_transaction(&trans, dm, google1, true);
    print_message("check: 'DNS.Relay.Forwarding.google-1.Status' should be 'Enabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google1, "Enabled");
    assert_status_is(google2, "Disabled");

    print_message("step: change DNSServer of enabled instance 'google-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, google1);
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "1.1.1.1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: uci commit should be called\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google1, "Enabled");
    assert_status_is(google2, "Disabled");

    print_message("step: change DNSServer of disabled instance 'google-2'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_object(&trans, google2);
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "2.2.2.2");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: uci commit should not be called\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    assert_status_is(google1, "Enabled");
    assert_status_is(google2, "Disabled");

    print_message("step: remove instance 'google-1'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "google-1");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: 1 uci commit call because 'google-1' was enabled when it was removed\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google2, "Disabled");
    google1 = NULL;

    print_message("step: disable 'DNS.Relay.'\n");
    set_enable_with_transaction(&trans, dm, relay, false);
    print_message("check: no uci commit because 'google-2' (the only instance left) is still disabled\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    assert_status_is(relay, "Disabled");
    assert_status_is(google2, "Disabled");

    print_message("step: re-enable instance 'google-2'\n");
    set_enable_with_transaction(&trans, dm, google2, true);
    print_message("check: no uci commit because relays is still disabled\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    assert_status_is(google2, "Disabled");

    print_message("step: disable instance 'google-2'\n");
    set_enable_with_transaction(&trans, dm, google2, false);
    print_message("check: no uci commit because relays is still disabled\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    assert_status_is(google2, "Disabled");

    print_message("step: enable 'DNS.Relay.'\n");
    set_enable_with_transaction(&trans, dm, relay, true);
    print_message("check: nu uci commit because no forwarding instance enabled\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    assert_status_is(relay, "Enabled");
    assert_status_is(google2, "Disabled");

    print_message("step: re-enable instance 'google-2'\n");
    set_enable_with_transaction(&trans, dm, google2, true);
    print_message("check: uci commit\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google2, "Enabled");

    print_message("step: disable instance 'google-2'\n");
    set_enable_with_transaction(&trans, dm, google2, false);
    print_message("check: 'DNS.Relay.Forwarding.google-2.Status' should be 'Disabled'\n");
    assert_sigalarm();
    assert_int_equal(count_ptr->commit_count, ++count);
    assert_status_is(google2, "Disabled");

    print_message("step: remove instance 'google-2'\n");
    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Relay.Forwarding.");
    amxd_trans_del_inst(&trans, 0, "google-2");
    assert_int_equal(amxd_trans_apply(&trans, dm), 0);
    amxd_trans_clean(&trans);
    handle_events();
    print_message("check: no uci commit call because 'google-2' was disabled when it was removed\n");
    assert_not_sigalarm();
    assert_int_equal(count_ptr->commit_count, count);
    google2 = NULL;
}

void test_can_stop_plugin(UNUSED void** state) {
    assert_int_equal(_tr181_dns_main(1, dm, parser), 0);
}
