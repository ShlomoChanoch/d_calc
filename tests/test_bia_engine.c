#include <math.h>
#include <string.h>

#include "bia_comparator.h"
#include "bia_engine.h"
#include "bia_errors.h"
#include "bia_scenario.h"
#include "test_helpers.h"

static bia_status_t build_baseline(bia_scenario_t **out_scenario)
{
    bia_params_t params;
    bia_status_t status;

    params.rto_hours = 4.0;
    params.rpo_hours = 2.0;
    params.aro_rate = 0.25;
    params.sla_trigger_hours = 1.0;
    params.dr_annual_cost = 10000.0;

    status = bia_scenario_create("Base", out_scenario);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_set_params(*out_scenario, &params);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Receita perdida",
                                   BIA_IMPACT_RTO_LINEAR, 1000.0, 0.5);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Retrabalho",
                                   BIA_IMPACT_RPO_LINEAR, 100.0, 2.0);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Multa SLA",
                                   BIA_IMPACT_SLA_TRIGGER, 5000.0, 1.0);
    if (status != BIA_OK) {
        return status;
    }
    return bia_scenario_add_item(*out_scenario, "Hora extra TI",
                                 BIA_IMPACT_FIXED_RECOVERY, 2000.0, 1.0);
}

static void test_errors_and_null_pointers(void)
{
    bia_scenario_t *scenario = NULL;
    bia_scenario_t *extra = NULL;
    bia_result_t result;
    bia_curve_point_t point;
    double hours = 1.0;
    bia_params_t params;
    size_t count = 0;

    CHECK(strlen(bia_status_to_string(BIA_OK)) > 0);
    CHECK(strlen(bia_status_to_string((bia_status_t)-99)) > 0);

    CHECK(bia_scenario_create(NULL, &scenario) == BIA_ERR_NULL_POINTER);
    CHECK(bia_scenario_create("x", NULL) == BIA_ERR_NULL_POINTER);
    CHECK(bia_calculate(NULL, &result) == BIA_ERR_NULL_POINTER);
    CHECK(bia_calculate_downtime_curve(NULL, &hours, 1, &point) == BIA_ERR_NULL_POINTER);
    CHECK(bia_compare(NULL, 0, NULL) == BIA_ERR_NULL_POINTER);

    CHECK(build_baseline(&scenario) == BIA_OK);
    CHECK(bia_calculate(scenario, NULL) == BIA_ERR_NULL_POINTER);
    CHECK(bia_calculate_downtime_curve(scenario, NULL, 1, &point) == BIA_ERR_NULL_POINTER);
    CHECK(bia_calculate_downtime_curve(scenario, &hours, 1, NULL) == BIA_ERR_NULL_POINTER);
    CHECK(bia_calculate_downtime_curve(scenario, NULL, 0, &point) == BIA_OK);
    CHECK(bia_scenario_set_params(NULL, &params) == BIA_ERR_NULL_POINTER);
    CHECK(bia_scenario_set_params(scenario, NULL) == BIA_ERR_NULL_POINTER);
    CHECK(bia_scenario_add_item(scenario, NULL, BIA_IMPACT_RTO_LINEAR, 1.0, 1.0)
          == BIA_ERR_NULL_POINTER);
    CHECK(bia_scenario_remove_item(scenario, 99) == BIA_ERR_INDEX_OUT_OF_BOUNDS);
    CHECK(bia_scenario_remove_item(scenario, 0) == BIA_OK);
    CHECK(bia_scenario_item_count(scenario, &count) == BIA_OK);
    CHECK(count == 3);

    CHECK(bia_scenario_clone(NULL, &extra) == BIA_ERR_NULL_POINTER);
    CHECK(bia_scenario_clone(scenario, NULL) == BIA_ERR_NULL_POINTER);
    bia_scenario_destroy(&scenario);
    CHECK(scenario == NULL);
    bia_scenario_destroy(&scenario);
    bia_scenario_destroy(&extra);
}

static void test_invalid_values(void)
{
    bia_scenario_t *scenario = NULL;
    bia_params_t params;

    params.rto_hours = 1.0;
    params.rpo_hours = 1.0;
    params.aro_rate = 0.1;
    params.sla_trigger_hours = 1.0;
    params.dr_annual_cost = 100.0;

    CHECK(bia_scenario_create("Invalid", &scenario) == BIA_OK);
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_OK);

    params.rto_hours = -1.0;
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_ERR_INVALID_ARGUMENT);
    params.rto_hours = NAN;
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_ERR_INVALID_ARGUMENT);
    params.rto_hours = INFINITY;
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_ERR_INVALID_ARGUMENT);
    params.rto_hours = 1.0;
    params.dr_annual_cost = -0.01;
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_ERR_INVALID_ARGUMENT);

    CHECK(bia_scenario_add_item(scenario, "bad type", (bia_impact_type_t)99, 1.0, 1.0)
          == BIA_ERR_INVALID_ARGUMENT);
    CHECK(bia_scenario_add_item(scenario, "nan rate", BIA_IMPACT_RTO_LINEAR, NAN, 1.0)
          == BIA_ERR_INVALID_ARGUMENT);
    CHECK(bia_scenario_add_item(scenario, "inf rate", BIA_IMPACT_RTO_LINEAR, INFINITY, 1.0)
          == BIA_ERR_INVALID_ARGUMENT);
    CHECK(bia_scenario_add_item(scenario, "negative", BIA_IMPACT_RTO_LINEAR, -1.0, 1.0)
          == BIA_ERR_INVALID_ARGUMENT);

    bia_scenario_destroy(&scenario);
}

static void test_empty_scenario(void)
{
    bia_scenario_t *scenario = NULL;
    bia_result_t result;
    bia_curve_point_t point;
    double hours = 1.0;

    CHECK(bia_scenario_create("Empty", &scenario) == BIA_OK);
    CHECK(bia_calculate(scenario, &result) == BIA_ERR_EMPTY_SCENARIO);
    CHECK(bia_calculate_downtime_curve(scenario, &hours, 1, &point)
          == BIA_ERR_EMPTY_SCENARIO);
    bia_scenario_destroy(&scenario);
}

static void test_calculate(void)
{
    bia_scenario_t *scenario = NULL;
    bia_result_t result;

    CHECK(build_baseline(&scenario) == BIA_OK);
    CHECK(bia_calculate(scenario, &result) == BIA_OK);
    CHECK(bia_approx(result.total_rto_cost, 2000.0));
    CHECK(bia_approx(result.total_rpo_cost, 400.0));
    CHECK(bia_approx(result.total_sla_cost, 5000.0));
    CHECK(bia_approx(result.total_fixed_cost, 2000.0));
    CHECK(bia_approx(result.sle, 9400.0));
    CHECK(bia_approx(result.ale, 2350.0));
    CHECK(bia_approx(result.annual_balance, -7650.0));
    CHECK(bia_approx(result.roi_percent, -76.5));
    CHECK(result.viability == BIA_STATUS_REVIEW);
    bia_scenario_destroy(&scenario);
}

static void test_sla_strict_operator(void)
{
    bia_scenario_t *scenario = NULL;
    bia_params_t params;
    bia_result_t result;

    params.rto_hours = 1.0;
    params.rpo_hours = 0.0;
    params.aro_rate = 1.0;
    params.sla_trigger_hours = 1.0;
    params.dr_annual_cost = 0.0;

    CHECK(bia_scenario_create("SLA", &scenario) == BIA_OK);
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_OK);
    CHECK(bia_scenario_add_item(scenario, "Multa", BIA_IMPACT_SLA_TRIGGER, 500.0, 1.0)
          == BIA_OK);

    CHECK(bia_calculate(scenario, &result) == BIA_OK);
    CHECK(bia_approx(result.total_sla_cost, 0.0));
    CHECK(result.viability == BIA_STATUS_VIABLE);
    CHECK(bia_approx(result.roi_percent, 0.0));

    params.rto_hours = 1.5;
    CHECK(bia_scenario_set_params(scenario, &params) == BIA_OK);
    CHECK(bia_calculate(scenario, &result) == BIA_OK);
    CHECK(bia_approx(result.total_sla_cost, 500.0));
    bia_scenario_destroy(&scenario);
}

static void test_downtime_curve(void)
{
    bia_scenario_t *scenario = NULL;
    const double hours[] = {0.0, 0.5, 1.0, 1.5, 2.0, 4.0};
    const double expected[] = {0.0, 2250.0, 2500.0, 7750.0, 8000.0, 9000.0};
    const int expected_flags[] = {0, 0, 0, 1, 1, 1};
    bia_curve_point_t points[6];
    size_t i;
    double invalid_hours[] = {-1.0, NAN};

    CHECK(build_baseline(&scenario) == BIA_OK);
    CHECK(bia_calculate_downtime_curve(scenario, hours, 6, points) == BIA_OK);
    for (i = 0; i < 6; ++i) {
        CHECK(bia_approx(points[i].downtime_hours, hours[i]));
        CHECK(bia_approx(points[i].accumulated_cost, expected[i]));
        CHECK(points[i].sla_triggered == expected_flags[i]);
    }
    CHECK(bia_calculate_downtime_curve(scenario, invalid_hours, 1, points)
          == BIA_ERR_INVALID_ARGUMENT);
    CHECK(bia_calculate_downtime_curve(scenario, &invalid_hours[1], 1, points)
          == BIA_ERR_INVALID_ARGUMENT);
    bia_scenario_destroy(&scenario);
}

static void test_clone_and_comparator(void)
{
    bia_scenario_t *base = NULL;
    bia_scenario_t *clone = NULL;
    bia_scenario_t *scenarios[2];
    bia_comparison_row_t rows[2];
    bia_result_t result;
    bia_params_t params;
    size_t count = 0;
    const char *name = NULL;

    CHECK(build_baseline(&base) == BIA_OK);
    CHECK(bia_scenario_clone(base, &clone) == BIA_OK);
    CHECK(bia_scenario_item_count(base, &count) == BIA_OK);
    CHECK(count == 4);
    CHECK(bia_scenario_item_count(clone, &count) == BIA_OK);
    CHECK(count == 4);

    CHECK(bia_scenario_add_item(base, "Novo", BIA_IMPACT_FIXED_RECOVERY, 1.0, 1.0)
          == BIA_OK);
    CHECK(bia_scenario_item_count(clone, &count) == BIA_OK);
    CHECK(count == 4);
    CHECK(bia_scenario_name(clone, &name) == BIA_OK);
    CHECK(strcmp(name, "Base") == 0);

    params.rto_hours = 2.0;
    params.rpo_hours = 2.0;
    params.aro_rate = 0.25;
    params.sla_trigger_hours = 1.0;
    params.dr_annual_cost = 5000.0;
    CHECK(bia_scenario_set_params(clone, &params) == BIA_OK);

    scenarios[0] = base;
    scenarios[1] = clone;
    CHECK(bia_compare((const bia_scenario_t *const *)scenarios, 2, rows) == BIA_OK);
    CHECK(strcmp(rows[0].name, "Base") == 0);
    CHECK(bia_approx(rows[0].sle, 9400.0 + 1.0));
    CHECK(bia_approx(rows[0].ale, (9400.0 + 1.0) * 0.25));
    CHECK(bia_approx(rows[0].roi_percent,
                     ((9400.0 + 1.0) * 0.25 - 10000.0) / 10000.0 * 100.0));
    CHECK(strcmp(rows[1].name, "Base") == 0);
    CHECK(bia_approx(rows[1].sle, 8400.0));
    CHECK(rows[1].viability == BIA_STATUS_REVIEW);

    CHECK(bia_calculate(base, &result) == BIA_OK);
    CHECK(bia_approx(result.sle, 9401.0));

    scenarios[1] = NULL;
    CHECK(bia_compare((const bia_scenario_t *const *)scenarios, 2, rows) == BIA_ERR_NULL_POINTER);
    bia_scenario_destroy(&clone);
    bia_scenario_destroy(&base);
}

static bia_status_t build_spreadsheet_scenario(const char *name,
                                               double rto_hours,
                                               double rpo_hours,
                                               double dr_annual_cost,
                                               bia_scenario_t **out_scenario)
{
    bia_params_t params;
    bia_status_t status;

    params.rto_hours = rto_hours;
    params.rpo_hours = rpo_hours;
    params.aro_rate = 0.2;
    params.sla_trigger_hours = 1.0;
    params.dr_annual_cost = dr_annual_cost;

    status = bia_scenario_create(name, out_scenario);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_set_params(*out_scenario, &params);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Receita / Vendas Perdidas",
                                   BIA_IMPACT_RTO_LINEAR, 15000.0, 0.6);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Produtividade Ociosa",
                                   BIA_IMPACT_RTO_LINEAR, 60.0, 25.0);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Perda e Retrabalho de Dados",
                                   BIA_IMPACT_RPO_LINEAR, 35.0, 80.0);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Multas / SLA Contratual",
                                   BIA_IMPACT_SLA_TRIGGER, 2500.0, 1.0);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Horas Extras de Engenharia",
                                   BIA_IMPACT_FIXED_RECOVERY, 120.0, 16.0);
    if (status != BIA_OK) {
        return status;
    }
    return bia_scenario_add_item(*out_scenario, "Infraestrutura Temporaria",
                                 BIA_IMPACT_FIXED_RECOVERY, 1200.0, 1.0);
}

static void test_reference_spreadsheet(void)
{
    bia_scenario_t *scenarios[4] = {NULL, NULL, NULL, NULL};
    bia_comparison_row_t rows[4];
    bia_result_t result;
    const double curve_hours[7] = {0.5, 1.0, 2.0, 4.0, 8.0, 12.0, 24.0};
    const double curve_expected[7] = {
        8370.0, 13620.0, 26620.0, 47620.0, 89620.0, 131620.0, 257620.0
    };
    const int curve_sla[7] = {0, 0, 1, 1, 1, 1, 1};
    bia_curve_point_t points[7];
    size_t i;

    /* Aba 1: Calculadora BIA (Cenario Base) */
    CHECK(build_spreadsheet_scenario("Base", 2.0, 4.0, 30000.0, &scenarios[0]) == BIA_OK);
    CHECK(bia_calculate(scenarios[0], &result) == BIA_OK);
    CHECK(bia_approx(result.total_rto_cost, 21000.0));
    CHECK(bia_approx(result.total_rpo_cost, 11200.0));
    CHECK(bia_approx(result.total_sla_cost, 2500.0));
    CHECK(bia_approx(result.total_fixed_cost, 3120.0));
    CHECK(bia_approx(result.sle, 37820.0));
    CHECK(bia_approx(result.ale, 7564.0));
    CHECK(bia_approx(result.annual_balance, -22436.0));
    CHECK(bia_approx(result.roi_percent, (-22436.0 / 30000.0) * 100.0));
    CHECK(result.viability == BIA_STATUS_REVIEW);

    /* Aba 2: Comparador de Cenarios */
    CHECK(build_spreadsheet_scenario("Intermediario", 1.0, 1.0, 45000.0, &scenarios[1]) == BIA_OK);
    CHECK(build_spreadsheet_scenario("Avancado", 0.5, 0.25, 75000.0, &scenarios[2]) == BIA_OK);
    CHECK(build_spreadsheet_scenario("Personalizado", 1.5, 2.0, 50000.0, &scenarios[3]) == BIA_OK);
    CHECK(bia_compare((const bia_scenario_t *const *)scenarios, 4, rows) == BIA_OK);

    CHECK(bia_approx(rows[0].sle, 37820.0));
    CHECK(bia_approx(rows[0].ale, 7564.0));
    CHECK(bia_approx(rows[0].annual_balance, -22436.0));
    CHECK(rows[0].viability == BIA_STATUS_REVIEW);

    CHECK(bia_approx(rows[1].sle, 16420.0));
    CHECK(bia_approx(rows[1].ale, 3284.0));
    CHECK(bia_approx(rows[1].annual_balance, -41716.0));
    CHECK(rows[1].viability == BIA_STATUS_REVIEW);

    CHECK(bia_approx(rows[2].sle, 9070.0));
    CHECK(bia_approx(rows[2].ale, 1814.0));
    CHECK(bia_approx(rows[2].annual_balance, -73186.0));
    CHECK(rows[2].viability == BIA_STATUS_REVIEW);

    CHECK(bia_approx(rows[3].sle, 26970.0));
    CHECK(bia_approx(rows[3].ale, 5394.0));
    CHECK(bia_approx(rows[3].annual_balance, -44606.0));
    CHECK(rows[3].viability == BIA_STATUS_REVIEW);

    /* Aba 3: Curva de Downtime */
    CHECK(bia_calculate_downtime_curve(scenarios[0], curve_hours, 7, points) == BIA_OK);
    for (i = 0; i < 7; ++i) {
        CHECK(bia_approx(points[i].downtime_hours, curve_hours[i]));
        CHECK(bia_approx(points[i].accumulated_cost, curve_expected[i]));
        CHECK(points[i].sla_triggered == curve_sla[i]);
    }

    for (i = 0; i < 4; ++i) {
        bia_scenario_destroy(&scenarios[i]);
    }
}

int main(void)
{
    test_errors_and_null_pointers();
    test_invalid_values();
    test_empty_scenario();
    test_calculate();
    test_sla_strict_operator();
    test_downtime_curve();
    test_clone_and_comparator();
    test_reference_spreadsheet();

    TEST_REPORT("test_bia_engine");
    return bia_tests_failed == 0 ? 0 : 1;
}
