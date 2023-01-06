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
#include <event2/event.h>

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
#include "mock_uci.h"

static amxd_dm_t* g_dm = NULL;
static amxo_parser_t* g_parser = NULL;
static struct event_base* base = NULL;
static int timeout = 0;

void handle_events(void) {
    while(amxp_signal_read() == 0) {
    }
}

void dns_unit_test_setup(amxd_dm_t** dm, amxo_parser_t** parser) {
    amxd_object_t* root = NULL;

    assert_int_equal(amxd_dm_new(&g_dm), amxd_status_ok);
    assert_int_equal(amxo_parser_new(&g_parser), 0);

    root = amxd_dm_get_root(g_dm);
    assert_non_null(root);

    mock_uci_init(g_dm, g_parser, root);

    dummy_backend_init(g_dm, g_parser);

    handle_events();

    *dm = g_dm;
    *parser = g_parser;
}

void dns_unit_test_teardown(void) {
    mock_uci_clean();
    dummy_backend_clean();

    amxo_parser_delete(&g_parser);
    amxd_dm_delete(&g_dm);
}

static void test_timer_cb(UNUSED amxp_timer_t* t, void* priv) {
    int* timeout = (int*) priv;
    *timeout = 1;
    print_message("Test time out reached! (%s:%d)\n", __func__, __LINE__);
    event_base_loopbreak(base);
}

static void el_signal_timers(UNUSED evutil_socket_t fd,
                             UNUSED short event,
                             UNUSED void* arg) {
    amxp_timers_calculate();
    amxp_timers_check();
    event_base_loopbreak(base);
}

void wait_for_sigalarm(int seconds) {
    amxp_timer_t* test_timer = NULL;
    struct event* signal_alarm = NULL;

    timeout = 0;

    amxp_timer_new(&test_timer, test_timer_cb, &timeout);
    amxp_timer_start(test_timer, seconds * 1000);

    base = event_base_new();
    assert_non_null(base);

    signal_alarm = evsignal_new(base,
                                SIGALRM,
                                el_signal_timers,
                                NULL);
    event_add(signal_alarm, NULL);

    event_base_dispatch(base);

    amxp_timer_delete(&test_timer);
    event_del(signal_alarm);
    event_base_free(base);
    base = NULL;
    free(signal_alarm);

    assert_int_equal(timeout, 0);
}
