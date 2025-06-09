/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2024 SoftAtHome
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
#include <amxd/amxd_function.h>
#include <amxd/amxd_object.h>
#include <amxd/amxd_transaction.h>
#include <amxo/amxo.h>
#include <amxm/amxm.h>
#include <amxut/amxut_bus.h>
#include <amxut/amxut_timer.h>
#include <amxut/amxut_dm.h>

#include "tr181-dns.h"
#include "test_dns_diagnostic.h"
#include "nslookup.h"
#include "mock.h"

#include <debug/sahtrace.h>


typedef struct _rpc_diagnostic_result_ {
    uint32_t callback_counter;
    uint32_t status;
    uint32_t success_count;
    char diagnostics_state[64];
} rpc_diagnostic_result_t;

static void clean(void) {
    nslookup_query_t* query = get_query();
    free(query->domain);
    free(query->server);
    amxp_timer_delete(&query->timer_next_query);
    amxp_timer_delete(&query->timer_timeout_server);
    amxp_timer_delete(&query->timer_timeout_network);
    amxp_timer_delete(&query->timer_repetition);
    amxp_timer_delete(&query->timer_clean);
    if(query->ares_fds != NULL) {
        amxc_var_for_each(var, query->ares_fds) {
            amxp_connection_remove(GET_INT32(var, NULL));
        }
        amxc_var_delete(&query->ares_fds);
    }
    ares_destroy(query->channel);
    free(query);
}

int test_setup(void** state) {
    sahTraceOpen("test", TRACE_TYPE_STDERR);
    sahTraceSetLevel(TRACE_LEVEL_INFO);
    sahTraceSetTimeFormat(TRACE_TIME_APP_SECONDS);

    dns_unit_test_setup(state, false);
    return 0;
}

int test_teardown(void** state) {
    dns_unit_test_teardown(state);
    return 0;
}

void test_diagnostic_error_domain(UNUSED void** state) {
    amxd_trans_t trans;
    const char* domain = "domainnotfound";

    sahTraceOpen("test", TRACE_TYPE_STDERR);
    sahTraceSetLevel(TRACE_LEVEL_INFO);
    sahTraceSetTimeFormat(TRACE_TIME_APP_SECONDS);

    expect_string(__wrap_ares_query, name, domain);

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics");
    amxd_trans_set_value(cstring_t, &trans, "DiagnosticsState", "Requested");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "");
    // Hostname doesn't exist
    amxd_trans_set_value(cstring_t, &trans, "HostName", domain);
    amxd_trans_set_value(uint32_t, &trans, "NumberOfRepetitions", 1);
    amxd_trans_set_value(uint32_t, &trans, "Timeout", 1000);
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);

    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_Other");

    clean();
}

void test_diagnostic_error_server(UNUSED void** state) {
    amxd_trans_t trans;
    const char* domain = "google.com";

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics");
    amxd_trans_set_value(cstring_t, &trans, "DiagnosticsState", "Requested");
    amxd_trans_set_value(cstring_t, &trans, "Interface", "");
    // Server hostname doesn't exist
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", "servernotfound");
    amxd_trans_set_value(cstring_t, &trans, "HostName", domain);
    amxd_trans_set_value(uint32_t, &trans, "NumberOfRepetitions", 1);
    amxd_trans_set_value(uint32_t, &trans, "Timeout", 1000);
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);

    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_DNSServerNotResolved");
}

void test_diagnostic_error_interface(UNUSED void** state) {
    amxd_trans_t trans;
    const char* domain = "google.com";

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics");
    amxd_trans_set_value(cstring_t, &trans, "DiagnosticsState", "Requested");
    // Interface 'Device.IP.Interface.2' doesn't exist
    amxd_trans_set_value(cstring_t, &trans, "Interface", "IP.Interface.2.");
    amxd_trans_set_value(cstring_t, &trans, "DNSServer", domain);
    amxd_trans_set_value(cstring_t, &trans, "HostName", domain);
    amxd_trans_set_value(uint32_t, &trans, "NumberOfRepetitions", 1);
    amxd_trans_set_value(uint32_t, &trans, "Timeout", 1000);
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);

    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_Internal");
}

static void nslookup_rpc_deferred_cb(const amxc_var_t* const data, void* const priv) {
    rpc_diagnostic_result_t* result = (rpc_diagnostic_result_t*) priv;
    const char* diagnostics_state = NULL;

    assert_non_null(data);
    assert_non_null(result);

    diagnostics_state = GETP_CHAR(data, "args.Status");
    result->status = GET_UINT32(data, "status");
    result->success_count = GETP_UINT32(data, "args.SuccessCount");
    result->diagnostics_state[0] = '\0';
    if(diagnostics_state != NULL) {
        strncpy(result->diagnostics_state, diagnostics_state, sizeof(result->diagnostics_state) - 1);
        result->diagnostics_state[sizeof(result->diagnostics_state) - 1] = '\0';
    }
    result->callback_counter++;
}

static void seed_diagnostic_result(const char* state, uint32_t success_count) {
    amxd_trans_t trans;

    amxd_trans_init(&trans);
    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics");
    amxd_trans_set_value(cstring_t, &trans, "DiagnosticsState", state);
    amxd_trans_set_value(uint32_t, &trans, "SuccessCount", success_count);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics.Result");
    amxd_trans_add_inst(&trans, 1, NULL);
    amxd_trans_set_value(cstring_t, &trans, "Status", "Success");
    amxd_trans_set_value(cstring_t, &trans, "AnswerType", "Authoritative");
    amxd_trans_set_value(cstring_t, &trans, "HostNameReturned", "example.com");
    amxd_trans_set_value(cstring_t, &trans, "IPAddresses", "1.1.1.1");
    amxd_trans_set_value(cstring_t, &trans, "DNSServerIP", "8.8.8.8");
    amxd_trans_set_value(uint32_t, &trans, "ResponseTime", 10);
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);
}

void test_diagnostic_option_change_reset_state(UNUSED void** state) {
    amxd_trans_t trans;

    seed_diagnostic_result("Complete", 1);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Complete");
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "SuccessCount", 1);
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "ResultNumberOfEntries", 1);

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics");
    amxd_trans_set_value(cstring_t, &trans, "HostName", "new.example.com");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);

    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "None");
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "SuccessCount", 0);
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "ResultNumberOfEntries", 0);
}

void test_diagnostic_set_none_reset_state(UNUSED void** state) {
    amxd_trans_t trans;

    seed_diagnostic_result("Complete", 1);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Complete");
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "SuccessCount", 1);
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "ResultNumberOfEntries", 1);

    amxd_trans_init(&trans);
    amxd_trans_select_pathf(&trans, "DNS.Diagnostics.NSLookupDiagnostics");
    amxd_trans_set_value(cstring_t, &trans, "DiagnosticsState", "None");
    assert_int_equal(amxd_trans_apply(&trans, amxut_bus_dm()), 0);
    amxd_trans_clean(&trans);

    amxut_bus_handle_events();

    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "None");
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "SuccessCount", 0);
    amxut_dm_param_equals(uint32_t, "DNS.Diagnostics.NSLookupDiagnostics", "ResultNumberOfEntries", 0);
}

void test_rpc_nslookup_domain_error(UNUSED void** state) {
    amxc_var_t args;
    amxc_var_t ret;
    amxd_object_t* diagnostic_obj = NULL;
    rpc_diagnostic_result_t result = {0};
    uint64_t call_id = 0;
    const char* domain = "domainnotfound";

    amxc_var_init(&args);
    amxc_var_init(&ret);

    diagnostic_obj = amxd_dm_findf(amxut_bus_dm(), "DNS.Diagnostics.");
    assert_non_null(diagnostic_obj);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "HostName", domain);
    amxc_var_add_key(uint32_t, &args, "Timeout", 1000);
    amxc_var_add_key(uint32_t, &args, "NumberOfRepetitions", 1);
    amxc_var_add_key(cstring_t, &args, "Interface", "");
    amxc_var_add_key(cstring_t, &args, "DNSServer", "8.8.8.8");

    expect_string(__wrap_ares_query, name, domain);
    assert_int_equal(amxd_object_invoke_function(diagnostic_obj, "NSLookupDiagnostics", &args, &ret), amxd_status_deferred);
    assert_int_equal(result.callback_counter, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Requested");

    call_id = amxc_var_constcast(uint64_t, &ret);
    assert_int_equal(amxd_function_set_deferred_cb(call_id, nslookup_rpc_deferred_cb, &result), 0);

    // amxut_bus_handle_events drains queued signals in one pass. Depending on timing the deferred callback can already run during intermediate pumps.
    amxut_bus_handle_events();
    assert_true(result.callback_counter <= 1);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_Other");

    amxut_bus_handle_events();
    assert_true(result.callback_counter <= 1);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_Other");

    amxut_bus_handle_events();

    assert_int_equal(result.callback_counter, 1);
    assert_int_equal(result.status, amxd_status_ok);
    assert_string_equal(result.diagnostics_state, "Error_Other");
    assert_int_equal(result.success_count, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_Other");

    clean();
    amxc_var_clean(&ret);
    amxc_var_clean(&args);
}

void test_rpc_nslookup_server_error(UNUSED void** state) {
    amxc_var_t args;
    amxc_var_t ret;
    amxd_object_t* diagnostic_obj = NULL;
    rpc_diagnostic_result_t result = {0};
    uint64_t call_id = 0;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    diagnostic_obj = amxd_dm_findf(amxut_bus_dm(), "DNS.Diagnostics.");
    assert_non_null(diagnostic_obj);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "HostName", "google.com");
    amxc_var_add_key(uint32_t, &args, "Timeout", 1000);
    amxc_var_add_key(uint32_t, &args, "NumberOfRepetitions", 1);
    amxc_var_add_key(cstring_t, &args, "Interface", "");
    amxc_var_add_key(cstring_t, &args, "DNSServer", "servernotfound");

    assert_int_equal(amxd_object_invoke_function(diagnostic_obj, "NSLookupDiagnostics", &args, &ret), amxd_status_deferred);
    assert_int_equal(result.callback_counter, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Requested");

    call_id = amxc_var_constcast(uint64_t, &ret);
    assert_int_equal(amxd_function_set_deferred_cb(call_id, nslookup_rpc_deferred_cb, &result), 0);

    // The first pump must at least drive the datamodel to terminal state.
    // Deferred callback delivery can happen in this same pass.
    amxut_bus_handle_events();
    assert_true(result.callback_counter <= 1);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_DNSServerNotResolved");

    amxut_bus_handle_events();

    assert_int_equal(result.callback_counter, 1);
    assert_int_equal(result.status, amxd_status_ok);
    assert_string_equal(result.diagnostics_state, "Error_DNSServerNotResolved");
    assert_int_equal(result.success_count, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_DNSServerNotResolved");

    amxc_var_clean(&ret);
    amxc_var_clean(&args);
}

void test_rpc_nslookup_interface_error(UNUSED void** state) {
    amxc_var_t args;
    amxc_var_t ret;
    amxd_object_t* diagnostic_obj = NULL;
    rpc_diagnostic_result_t result = {0};
    uint64_t call_id = 0;

    amxc_var_init(&args);
    amxc_var_init(&ret);

    diagnostic_obj = amxd_dm_findf(amxut_bus_dm(), "DNS.Diagnostics.");
    assert_non_null(diagnostic_obj);

    amxc_var_set_type(&args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &args, "HostName", "google.com");
    amxc_var_add_key(uint32_t, &args, "Timeout", 1000);
    amxc_var_add_key(uint32_t, &args, "NumberOfRepetitions", 1);
    amxc_var_add_key(cstring_t, &args, "Interface", "IP.Interface.2.");
    amxc_var_add_key(cstring_t, &args, "DNSServer", "8.8.8.8");

    assert_int_equal(amxd_object_invoke_function(diagnostic_obj, "NSLookupDiagnostics", &args, &ret), amxd_status_deferred);
    assert_int_equal(result.callback_counter, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Requested");

    call_id = amxc_var_constcast(uint64_t, &ret);
    assert_int_equal(amxd_function_set_deferred_cb(call_id, nslookup_rpc_deferred_cb, &result), 0);

    amxut_bus_handle_events();
    amxut_bus_handle_events();

    assert_int_equal(result.callback_counter, 1);
    assert_int_equal(result.status, amxd_status_ok);
    assert_string_equal(result.diagnostics_state, "Error_Internal");
    assert_int_equal(result.success_count, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_Internal");

    amxc_var_clean(&ret);
    amxc_var_clean(&args);
}

void test_rpc_nslookup_replaces_pending_call(UNUSED void** state) {
    amxc_var_t first_args;
    amxc_var_t second_args;
    amxc_var_t first_ret;
    amxc_var_t second_ret;
    amxd_object_t* diagnostic_obj = NULL;
    rpc_diagnostic_result_t second_result = {0};
    uint64_t first_call_id = 0;
    uint64_t second_call_id = 0;

    amxc_var_init(&first_args);
    amxc_var_init(&second_args);
    amxc_var_init(&first_ret);
    amxc_var_init(&second_ret);

    diagnostic_obj = amxd_dm_findf(amxut_bus_dm(), "DNS.Diagnostics.");
    assert_non_null(diagnostic_obj);

    amxc_var_set_type(&first_args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &first_args, "HostName", "google.com");
    amxc_var_add_key(uint32_t, &first_args, "Timeout", 1000);
    amxc_var_add_key(uint32_t, &first_args, "NumberOfRepetitions", 1);
    amxc_var_add_key(cstring_t, &first_args, "Interface", "");
    amxc_var_add_key(cstring_t, &first_args, "DNSServer", "servernotfound");

    amxc_var_set_type(&second_args, AMXC_VAR_ID_HTABLE);
    amxc_var_add_key(cstring_t, &second_args, "HostName", "google.com");
    amxc_var_add_key(uint32_t, &second_args, "Timeout", 1000);
    amxc_var_add_key(uint32_t, &second_args, "NumberOfRepetitions", 1);
    amxc_var_add_key(cstring_t, &second_args, "Interface", "");
    amxc_var_add_key(cstring_t, &second_args, "DNSServer", "servernotfound");

    assert_int_equal(amxd_object_invoke_function(diagnostic_obj, "NSLookupDiagnostics", &first_args, &first_ret), amxd_status_deferred);
    first_call_id = amxc_var_constcast(uint64_t, &first_ret);

    assert_int_equal(amxd_object_invoke_function(diagnostic_obj, "NSLookupDiagnostics", &second_args, &second_ret), amxd_status_deferred);
    second_call_id = amxc_var_constcast(uint64_t, &second_ret);

    assert_int_not_equal(first_call_id, second_call_id);
    assert_int_not_equal(amxd_function_set_deferred_cb(first_call_id, nslookup_rpc_deferred_cb, &second_result), 0);
    assert_int_equal(amxd_function_set_deferred_cb(second_call_id, nslookup_rpc_deferred_cb, &second_result), 0);

    amxut_bus_handle_events();
    amxut_bus_handle_events();

    assert_int_equal(second_result.callback_counter, 1);
    assert_int_equal(second_result.status, amxd_status_ok);
    assert_string_equal(second_result.diagnostics_state, "Error_DNSServerNotResolved");
    assert_int_equal(second_result.success_count, 0);
    amxut_dm_param_equals(cstring_t, "DNS.Diagnostics.NSLookupDiagnostics", "DiagnosticsState", "Error_DNSServerNotResolved");

    amxc_var_clean(&second_ret);
    amxc_var_clean(&first_ret);
    amxc_var_clean(&second_args);
    amxc_var_clean(&first_args);
}
