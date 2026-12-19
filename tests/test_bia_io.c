#include <locale.h>
#include <stdio.h>
#include <string.h>

#include "bia_engine.h"
#include "bia_errors.h"
#include "bia_io.h"
#include "bia_scenario.h"
#include "test_helpers.h"

#define CSV_PATH "build/io_roundtrip.csv"
#define JSON_PATH "build/io_roundtrip.json"
#define BAD_PATH "build/io_invalid.csv"
#define BAD_JSON_PATH "build/io_invalid.json"

static bia_status_t write_text_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        return BIA_ERR_IO_FAILURE;
    }
    if (fputs(text, fp) == EOF) {
        (void)fclose(fp);
        return BIA_ERR_IO_FAILURE;
    }
    return fclose(fp) == 0 ? BIA_OK : BIA_ERR_IO_FAILURE;
}

static bia_status_t build_scenario(bia_scenario_t **out_scenario)
{
    bia_params_t params;
    bia_status_t status;

    params.rto_hours = 4.0;
    params.rpo_hours = 2.0;
    params.aro_rate = 0.25;
    params.sla_trigger_hours = 1.0;
    params.dr_annual_cost = 10000.0;

    status = bia_scenario_create("Base, Principal \"A\"", out_scenario);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_set_params(*out_scenario, &params);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_add_item(*out_scenario, "Receita, ajustada",
                                   BIA_IMPACT_RTO_LINEAR, 1000.0, 0.5);
    if (status != BIA_OK) {
        return status;
    }
    return bia_scenario_add_item(*out_scenario, "Linha \"com aspas\"",
                                 BIA_IMPACT_SLA_TRIGGER, 5000.0, 1.0);
}

static void check_scenarios_match(const bia_scenario_t *original,
                                  const bia_scenario_t *imported)
{
    const char *name_a = NULL;
    const char *name_b = NULL;
    bia_params_t params_a;
    bia_params_t params_b;
    size_t count_a = 0;
    size_t count_b = 0;
    size_t i;

    CHECK(bia_scenario_name(original, &name_a) == BIA_OK);
    CHECK(bia_scenario_name(imported, &name_b) == BIA_OK);
    CHECK(strcmp(name_a, name_b) == 0);

    CHECK(bia_scenario_params(original, &params_a) == BIA_OK);
    CHECK(bia_scenario_params(imported, &params_b) == BIA_OK);
    CHECK(bia_approx(params_a.rto_hours, params_b.rto_hours));
    CHECK(bia_approx(params_a.rpo_hours, params_b.rpo_hours));
    CHECK(bia_approx(params_a.aro_rate, params_b.aro_rate));
    CHECK(bia_approx(params_a.sla_trigger_hours, params_b.sla_trigger_hours));
    CHECK(bia_approx(params_a.dr_annual_cost, params_b.dr_annual_cost));

    CHECK(bia_scenario_item_count(original, &count_a) == BIA_OK);
    CHECK(bia_scenario_item_count(imported, &count_b) == BIA_OK);
    CHECK(count_a == count_b);
    for (i = 0; i < count_a && i < count_b; ++i) {
        const char *description_a = NULL;
        const char *description_b = NULL;
        bia_impact_type_t type_a = BIA_IMPACT_RTO_LINEAR;
        bia_impact_type_t type_b = BIA_IMPACT_RTO_LINEAR;
        double rate_a = 0.0;
        double rate_b = 0.0;
        double multiplier_a = 0.0;
        double multiplier_b = 0.0;

        CHECK(bia_scenario_item_at(original, i, &description_a, &type_a,
                                   &rate_a, &multiplier_a) == BIA_OK);
        CHECK(bia_scenario_item_at(imported, i, &description_b, &type_b,
                                   &rate_b, &multiplier_b) == BIA_OK);
        CHECK(strcmp(description_a, description_b) == 0);
        CHECK(type_a == type_b);
        CHECK(bia_approx(rate_a, rate_b));
        CHECK(bia_approx(multiplier_a, multiplier_b));
    }
}

static void test_roundtrips(void)
{
    bia_scenario_t *original = NULL;
    bia_scenario_t *from_csv = NULL;
    bia_scenario_t *from_json = NULL;
    bia_result_t result;

    CHECK(build_scenario(&original) == BIA_OK);
    CHECK(bia_calculate(original, &result) == BIA_OK);
    CHECK(bia_io_export_csv(CSV_PATH, original, &result) == BIA_OK);
    CHECK(bia_io_export_json(JSON_PATH, original, &result) == BIA_OK);

    CHECK(bia_io_import_scenario(CSV_PATH, &from_csv) == BIA_OK);
    CHECK(bia_io_import_scenario(JSON_PATH, &from_json) == BIA_OK);
    if (from_csv) {
        check_scenarios_match(original, from_csv);
    }
    if (from_json) {
        check_scenarios_match(original, from_json);
    }

    bia_scenario_destroy(&from_json);
    bia_scenario_destroy(&from_csv);
    bia_scenario_destroy(&original);

    (void)remove(CSV_PATH);
    (void)remove(JSON_PATH);
}

static void test_io_errors(void)
{
    bia_scenario_t *scenario = NULL;
    bia_result_t result;

    CHECK(bia_io_import_scenario("build/arquivo_inexistente.csv", &scenario)
          == BIA_ERR_IO_FAILURE);
    CHECK(bia_scenario_create("x", &scenario) == BIA_OK);
    CHECK(bia_calculate(scenario, &result) == BIA_ERR_EMPTY_SCENARIO);
    CHECK(bia_io_export_csv(NULL, scenario, &result) == BIA_ERR_NULL_POINTER);
    CHECK(bia_io_export_json("build/out.json", NULL, &result) == BIA_ERR_NULL_POINTER);
    bia_scenario_destroy(&scenario);

    CHECK(write_text_file(BAD_PATH, "nao,csv,valido\n1,2,3,4\n") == BIA_OK);
    CHECK(bia_io_import_scenario(BAD_PATH, &scenario) == BIA_ERR_PARSE_FAILURE);
    CHECK(scenario == NULL);

    CHECK(write_text_file(BAD_JSON_PATH, "{ \"name\": ") == BIA_OK);
    CHECK(bia_io_import_scenario(BAD_JSON_PATH, &scenario) == BIA_ERR_PARSE_FAILURE);
    CHECK(scenario == NULL);

    CHECK(write_text_file(BAD_PATH,
                          "\"Base\",4,2,0.25,1,10000\n"
                          "\"Item sem fechar,RTO_LINEAR,100,1\n") == BIA_OK);
    CHECK(bia_io_import_scenario(BAD_PATH, &scenario) == BIA_ERR_PARSE_FAILURE);
    CHECK(scenario == NULL);

    CHECK(write_text_file(BAD_PATH,
                          "\"Base\",4,2,0.25,1,10000\n"
                          "\"Item\",RTO_LINEAR,100,1,extra\n") == BIA_OK);
    CHECK(bia_io_import_scenario(BAD_PATH, &scenario) == BIA_ERR_PARSE_FAILURE);
    CHECK(scenario == NULL);

    {
        char long_csv[4600];
        const char *header = "\"Base\",4,2,0.25,1,10000\n\"";
        size_t pos = strlen(header);

        memcpy(long_csv, header, pos);
        memset(long_csv + pos, 'a', 4200);
        pos += 4200;
        memcpy(long_csv + pos, "\",RTO_LINEAR,100,1\n", sizeof("\",RTO_LINEAR,100,1\n"));
        CHECK(write_text_file(BAD_PATH, long_csv) == BIA_OK);
        CHECK(bia_io_import_scenario(BAD_PATH, &scenario) == BIA_ERR_PARSE_FAILURE);
        CHECK(scenario == NULL);
    }

    (void)remove(BAD_PATH);
    (void)remove(BAD_JSON_PATH);
}

static void test_json_unicode_roundtrip(void)
{
    bia_scenario_t *original = NULL;
    bia_scenario_t *imported = NULL;
    bia_params_t params;
    bia_result_t result;

    params.rto_hours = 1.0;
    params.rpo_hours = 1.0;
    params.aro_rate = 0.5;
    params.sla_trigger_hours = 0.5;
    params.dr_annual_cost = 1000.0;

    CHECK(bia_scenario_create("Cenario\x0b\x1f", &original) == BIA_OK);
    CHECK(bia_scenario_set_params(original, &params) == BIA_OK);
    CHECK(bia_scenario_add_item(original, "Ctrl\x07item",
                                BIA_IMPACT_FIXED_RECOVERY, 500.0, 1.0) == BIA_OK);
    CHECK(bia_calculate(original, &result) == BIA_OK);
    CHECK(bia_io_export_json(JSON_PATH, original, &result) == BIA_OK);
    CHECK(bia_io_import_scenario(JSON_PATH, &imported) == BIA_OK);
    if (imported) {
        check_scenarios_match(original, imported);
    }

    bia_scenario_destroy(&imported);
    bia_scenario_destroy(&original);
    (void)remove(JSON_PATH);
}

static void test_locale_independence(void)
{
    char saved[64] = "C";
    const char *current = setlocale(LC_NUMERIC, NULL);
    bia_scenario_t *scenario = NULL;
    bia_result_t result;
    char buffer[4096];
    FILE *fp = NULL;
    size_t length = 0;

    if (current) {
        size_t n = strlen(current);
        if (n >= sizeof(saved)) {
            n = sizeof(saved) - 1u;
        }
        memcpy(saved, current, n);
        saved[n] = '\0';
    }

    if (!setlocale(LC_NUMERIC, "pt_BR.UTF-8")) {
        printf("test_bia_io: locale pt_BR.UTF-8 indisponivel; teste pulado\n");
        return;
    }

    CHECK(build_scenario(&scenario) == BIA_OK);
    CHECK(bia_calculate(scenario, &result) == BIA_OK);
    CHECK(bia_io_export_json(JSON_PATH, scenario, &result) == BIA_OK);

    fp = fopen(JSON_PATH, "rb");
    CHECK(fp != NULL);
    if (fp) {
        length = fread(buffer, 1, sizeof(buffer) - 1u, fp);
        buffer[length] = '\0';
        (void)fclose(fp);
        CHECK(strstr(buffer, "0.25") != NULL);
        CHECK(strstr(buffer, "0,25") == NULL);
    }

    (void)setlocale(LC_NUMERIC, saved);
    bia_scenario_destroy(&scenario);
    (void)remove(JSON_PATH);
}

int main(void)
{
    test_roundtrips();
    test_io_errors();
    test_json_unicode_roundtrip();
    test_locale_independence();

    TEST_REPORT("test_bia_io");
    return bia_tests_failed == 0 ? 0 : 1;
}
