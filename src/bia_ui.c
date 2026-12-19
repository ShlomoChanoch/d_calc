#include <gdk/gdkkeysyms.h>
#include <gtk/gtk.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bia_comparator.h"
#include "bia_curve_chart.h"
#include "bia_engine.h"
#include "bia_errors.h"
#include "bia_io.h"
#include "bia_scenario.h"
#include "bia_ui.h"

typedef enum {
    COL_DESCRIPTION = 0,
    COL_TYPE,
    COL_RATE,
    COL_MULTIPLIER,
    COL_IMPACT,
    ITEM_COLUMNS
} item_column_t;

typedef enum {
    CMP_NAME = 0,
    CMP_RTO,
    CMP_RPO,
    CMP_SLE,
    CMP_ALE,
    CMP_COST,
    CMP_BALANCE,
    CMP_ROI,
    CMP_STATUS,
    CMP_BALANCE_COLOR,
    CMP_STATUS_COLOR,
    CMP_COLUMNS
} compare_column_t;

typedef enum {
    CRV_HOURS = 0,
    CRV_COST,
    CRV_SLA,
    CRV_SLA_COLOR,
    CRV_COLUMNS
} curve_column_t;

typedef struct {
    GtkWidget *window;
    GtkWidget *stack;
    GtkWidget *info_bar;
    GtkWidget *info_label;
    GtkCssProvider *css_provider;

    GtkWidget *name_entry;
    GtkWidget *rto_entry;
    GtkWidget *rpo_entry;
    GtkWidget *aro_entry;
    GtkWidget *sla_entry;
    GtkWidget *cost_entry;
    GtkWidget *remove_item_btn;
    GtkWidget *send_compare_btn;
    GtkListStore *items_store;
    GtkWidget *items_view;
    GtkWidget *kpi_values[5];
    GtkWidget *breakdown_label;

    GtkWidget *compare_stack;
    GtkWidget *remove_compare_btn;
    GtkListStore *compare_store;
    GtkWidget *compare_view;
    bia_scenario_t **comparison;
    size_t comparison_count;
    size_t comparison_capacity;

    GtkWidget *steps_entry;
    bia_curve_chart_t *curve_chart;
    GtkListStore *curve_store;
    GtkWidget *curve_view;

    gboolean suppress_recalc;
} bia_ui_t;

static const char *const BIA_TYPE_NAMES[4] = {
    "RTO_LINEAR", "RPO_LINEAR", "SLA_TRIGGER", "FIXED_RECOVERY"
};

static const char *const BIA_TYPE_LABELS[4] = {
    "RTO linear (parada)",
    "RPO linear (dados)",
    "Gatilho SLA (multa)",
    "Fixo (recuperação)"
};

static const char *const BIA_UI_CSS =
    ".panel-card {"
    "  background-color: @theme_base_color;"
    "  border: 1px solid alpha(@borders, 0.8);"
    "  border-radius: 8px;"
    "  padding: 12px;"
    "}"
    ".section-title {"
    "  font-weight: 700;"
    "  font-size: 0.96em;"
    "}"
    ".field-label {"
    "  font-size: 0.90em;"
    "  opacity: 0.82;"
    "}"
    ".kpi-label {"
    "  font-size: 0.82em;"
    "  opacity: 0.72;"
    "}"
    ".kpi-value {"
    "  font-size: 1.28em;"
    "  font-weight: 700;"
    "}"
    ".breakdown-label {"
    "  font-size: 0.86em;"
    "  opacity: 0.78;"
    "}"
    ".badge-viable {"
    "  color: #166534;"
    "  background-color: rgba(22, 163, 74, 0.14);"
    "  border: 1px solid rgba(22, 163, 74, 0.35);"
    "  border-radius: 999px;"
    "  padding: 2px 12px;"
    "  font-weight: 700;"
    "  font-size: 0.92em;"
    "}"
    ".badge-review {"
    "  color: #b45309;"
    "  background-color: rgba(217, 119, 6, 0.16);"
    "  border: 1px solid rgba(217, 119, 6, 0.38);"
    "  border-radius: 999px;"
    "  padding: 2px 12px;"
    "  font-weight: 700;"
    "  font-size: 0.92em;"
    "}"
    ".badge-neutral {"
    "  opacity: 0.65;"
    "  border: 1px solid alpha(@borders, 0.7);"
    "  border-radius: 999px;"
    "  padding: 2px 12px;"
    "  font-weight: 600;"
    "  font-size: 0.92em;"
    "}"
    ".value-positive {"
    "  color: #15803d;"
    "}"
    ".value-negative {"
    "  color: #c2410c;"
    "}"
    ".entry-invalid {"
    "  border-color: #dc2626;"
    "  box-shadow: inset 0 0 0 1px rgba(220, 38, 38, 0.35);"
    "}"
    ".empty-title {"
    "  font-size: 1.18em;"
    "  font-weight: 700;"
    "}"
    ".empty-subtitle {"
    "  opacity: 0.75;"
    "}"
    ".preset-btn {"
    "  padding: 2px 8px;"
    "  font-size: 0.88em;"
    "}";

static void recalculate_scenario(bia_ui_t *ui);
static void regenerate_curve(bia_ui_t *ui, gboolean notify_on_error);
static gboolean on_items_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data);
static gboolean on_compare_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data);

/* ---------- utilitarios de estilo e feedback ---------- */

static void widget_add_class(GtkWidget *widget, const char *class_name)
{
    gtk_style_context_add_class(gtk_widget_get_style_context(widget), class_name);
}

static void widget_remove_class(GtkWidget *widget, const char *class_name)
{
    gtk_style_context_remove_class(gtk_widget_get_style_context(widget), class_name);
}

static void set_entry_invalid(GtkWidget *entry, gboolean invalid)
{
    if (invalid) {
        widget_add_class(entry, "entry-invalid");
    } else {
        widget_remove_class(entry, "entry-invalid");
    }
}

static void ui_set_notice(bia_ui_t *ui, GtkMessageType type, const char *message)
{
    gtk_info_bar_set_message_type(GTK_INFO_BAR(ui->info_bar), type);
    gtk_label_set_text(GTK_LABEL(ui->info_label), message);
    gtk_widget_show(ui->info_bar);
}

static void ui_clear_notice(bia_ui_t *ui)
{
    gtk_widget_hide(ui->info_bar);
}

static void show_error_dialog(bia_ui_t *ui, const char *title, bia_status_t status)
{
    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(ui->window), GTK_DIALOG_MODAL,
        GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title);

    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog),
                                             "%s", bia_status_to_string(status));
    (void)gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

/* ---------- formatacao e parsing numerico ---------- */

static int parse_double_text(const char *text, double *out_value)
{
    char buffer[128];
    char *end = NULL;
    double value = 0.0;
    size_t i = 0;
    int seen_sep = 0;

    if (!text) {
        return 0;
    }
    while (g_ascii_isspace(*text)) {
        ++text;
    }
    if (*text == '\0') {
        return 0;
    }
    while (*text != '\0' && !g_ascii_isspace(*text)) {
        char ch = *text++;

        if (ch == ',' || ch == '.') {
            if (seen_sep) {
                return 0;
            }
            seen_sep = 1;
            ch = '.';
        }
        if (i + 1u >= sizeof(buffer)) {
            return 0;
        }
        buffer[i++] = ch;
    }
    while (g_ascii_isspace(*text)) {
        ++text;
    }
    if (*text != '\0') {
        return 0;
    }
    buffer[i] = '\0';

    value = g_ascii_strtod(buffer, &end);
    if (end == buffer || *end != '\0' || !isfinite(value)) {
        return 0;
    }
    *out_value = value;
    return 1;
}

static int parse_nonnegative(GtkWidget *entry, double *out_value)
{
    double value = 0.0;
    int ok = parse_double_text(gtk_entry_get_text(GTK_ENTRY(entry)), &value) &&
             value >= 0.0;

    set_entry_invalid(entry, !ok);
    if (!ok) {
        return 0;
    }
    *out_value = value;
    return 1;
}

static int type_from_text(const char *text, bia_impact_type_t *out_type)
{
    size_t i;

    if (!text) {
        return 0;
    }
    for (i = 0; i < 4; ++i) {
        if (!strcmp(text, BIA_TYPE_LABELS[i]) || !strcmp(text, BIA_TYPE_NAMES[i])) {
            *out_type = (bia_impact_type_t)i;
            return 1;
        }
    }
    return 0;
}

static const char *type_to_label(bia_impact_type_t type)
{
    if ((int)type < 0 || (int)type > 3) {
        return BIA_TYPE_LABELS[0];
    }
    return BIA_TYPE_LABELS[(size_t)type];
}

static gchar *format_brl(double value)
{
    if (value < 0.0) {
        return g_strdup_printf("-R$ %.2f", -value);
    }
    return g_strdup_printf("R$ %.2f", value);
}

static gchar *format_percent(double value)
{
    return g_strdup_printf("%.2f%%", value);
}

static gchar *format_hours(double value)
{
    double rounded = floor(value + 0.5);

    if (fabs(value - rounded) < 1e-6) {
        return g_strdup_printf("%.0f h", value);
    }
    return g_strdup_printf("%.2f h", value);
}

static void set_entry_double(GtkWidget *entry, double value)
{
    gchar buffer[G_ASCII_DTOSTR_BUF_SIZE];

    g_ascii_dtostr(buffer, sizeof(buffer), value);
    gtk_entry_set_text(GTK_ENTRY(entry), buffer);
}

static double compute_item_impact(bia_impact_type_t type, double rate,
                                  double multiplier, const bia_params_t *params)
{
    double base = rate * multiplier;

    switch (type) {
    case BIA_IMPACT_RTO_LINEAR:
        return base * params->rto_hours;
    case BIA_IMPACT_RPO_LINEAR:
        return base * params->rpo_hours;
    case BIA_IMPACT_SLA_TRIGGER:
        return params->rto_hours > params->sla_trigger_hours ? base : 0.0;
    case BIA_IMPACT_FIXED_RECOVERY:
        return base;
    default:
        return 0.0;
    }
}

/* ---------- manipulacao de cenario e tabela de itens ---------- */

static void append_item_row(bia_ui_t *ui, const char *description,
                            const char *type_label, double rate, double multiplier)
{
    GtkTreeIter iter;

    gtk_list_store_append(ui->items_store, &iter);
    gtk_list_store_set(ui->items_store, &iter,
                       COL_DESCRIPTION, description,
                       COL_TYPE, type_label,
                       COL_RATE, rate,
                       COL_MULTIPLIER, multiplier,
                       COL_IMPACT, 0.0,
                       -1);
}

static bia_status_t scenario_from_ui(bia_ui_t *ui, bia_scenario_t **out_scenario,
                                     bia_params_t *out_params)
{
    bia_params_t params;
    bia_scenario_t *scenario = NULL;
    bia_status_t status = BIA_OK;
    GtkTreeIter iter;
    gboolean valid;
    int ok_rto, ok_rpo, ok_aro, ok_sla, ok_cost;
    const char *name = gtk_entry_get_text(GTK_ENTRY(ui->name_entry));

    ok_rto = parse_nonnegative(ui->rto_entry, &params.rto_hours);
    ok_rpo = parse_nonnegative(ui->rpo_entry, &params.rpo_hours);
    ok_aro = parse_nonnegative(ui->aro_entry, &params.aro_rate);
    ok_sla = parse_nonnegative(ui->sla_entry, &params.sla_trigger_hours);
    ok_cost = parse_nonnegative(ui->cost_entry, &params.dr_annual_cost);
    if (!ok_rto || !ok_rpo || !ok_aro || !ok_sla || !ok_cost) {
        return BIA_ERR_INVALID_ARGUMENT;
    }

    status = bia_scenario_create(name[0] ? name : "Sem nome", &scenario);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_set_params(scenario, &params);
    if (status != BIA_OK) {
        bia_scenario_destroy(&scenario);
        return status;
    }

    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(ui->items_store), &iter);
    while (valid) {
        gchar *description = NULL;
        gchar *type_text = NULL;
        double rate = 0.0;
        double multiplier = 0.0;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;

        gtk_tree_model_get(GTK_TREE_MODEL(ui->items_store), &iter,
                           COL_DESCRIPTION, &description,
                           COL_TYPE, &type_text,
                           COL_RATE, &rate,
                           COL_MULTIPLIER, &multiplier,
                           -1);
        if (!description) {
            description = g_strdup("");
        }
        if (!type_text) {
            type_text = g_strdup(BIA_TYPE_LABELS[0]);
        }
        if (!type_from_text(type_text, &type) ||
            !isfinite(rate) || rate < 0.0 ||
            !isfinite(multiplier) || multiplier < 0.0) {
            g_free(description);
            g_free(type_text);
            bia_scenario_destroy(&scenario);
            return BIA_ERR_INVALID_ARGUMENT;
        }

        status = bia_scenario_add_item(scenario, description, type,
                                       rate, multiplier);
        g_free(description);
        g_free(type_text);
        if (status != BIA_OK) {
            bia_scenario_destroy(&scenario);
            return status;
        }
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(ui->items_store), &iter);
    }

    if (out_params) {
        *out_params = params;
    }
    *out_scenario = scenario;
    return BIA_OK;
}

static void ui_load_scenario(bia_ui_t *ui, const bia_scenario_t *scenario)
{
    const char *name = NULL;
    bia_params_t params;
    size_t count = 0;
    size_t i;

    if (bia_scenario_name(scenario, &name) != BIA_OK ||
        bia_scenario_params(scenario, &params) != BIA_OK ||
        bia_scenario_item_count(scenario, &count) != BIA_OK) {
        return;
    }

    ui->suppress_recalc = TRUE;
    gtk_entry_set_text(GTK_ENTRY(ui->name_entry), name);
    set_entry_double(ui->rto_entry, params.rto_hours);
    set_entry_double(ui->rpo_entry, params.rpo_hours);
    set_entry_double(ui->aro_entry, params.aro_rate);
    set_entry_double(ui->sla_entry, params.sla_trigger_hours);
    set_entry_double(ui->cost_entry, params.dr_annual_cost);
    gtk_list_store_clear(ui->items_store);

    for (i = 0; i < count; ++i) {
        const char *description = NULL;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
        double rate = 0.0;
        double multiplier = 0.0;

        if (bia_scenario_item_at(scenario, i, &description, &type,
                                 &rate, &multiplier) == BIA_OK) {
            append_item_row(ui, description, type_to_label(type), rate, multiplier);
        }
    }
    ui->suppress_recalc = FALSE;
    recalculate_scenario(ui);
}

static void update_item_impacts(bia_ui_t *ui, const bia_params_t *params, gboolean valid_params)
{
    GtkTreeIter iter;
    gboolean valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(ui->items_store), &iter);

    while (valid) {
        gchar *type_text = NULL;
        double rate = 0.0;
        double multiplier = 0.0;
        double impact = 0.0;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;

        if (valid_params) {
            gtk_tree_model_get(GTK_TREE_MODEL(ui->items_store), &iter,
                               COL_TYPE, &type_text,
                               COL_RATE, &rate,
                               COL_MULTIPLIER, &multiplier,
                               -1);
            if (type_from_text(type_text, &type)) {
                impact = compute_item_impact(type, rate, multiplier, params);
            }
            g_free(type_text);
        }
        gtk_list_store_set(ui->items_store, &iter, COL_IMPACT, impact, -1);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(ui->items_store), &iter);
    }
}

static void clear_kpis(bia_ui_t *ui)
{
    size_t i;

    for (i = 0; i < 4; ++i) {
        gtk_label_set_text(GTK_LABEL(ui->kpi_values[i]), "—");
    }
    widget_remove_class(ui->kpi_values[2], "value-positive");
    widget_remove_class(ui->kpi_values[2], "value-negative");
    widget_remove_class(ui->kpi_values[3], "value-positive");
    widget_remove_class(ui->kpi_values[3], "value-negative");

    gtk_label_set_text(GTK_LABEL(ui->kpi_values[4]), "—");
    widget_remove_class(ui->kpi_values[4], "badge-viable");
    widget_remove_class(ui->kpi_values[4], "badge-review");
    widget_add_class(ui->kpi_values[4], "badge-neutral");

    gtk_label_set_text(GTK_LABEL(ui->breakdown_label),
                       "Composição do SLE — adicione ao menos um fator de impacto válido.");
    gtk_widget_set_sensitive(ui->send_compare_btn, FALSE);
}

static void recalculate_scenario(bia_ui_t *ui)
{
    bia_scenario_t *scenario = NULL;
    bia_params_t params;
    bia_result_t result;
    bia_status_t status;
    gchar *text;

    if (ui->suppress_recalc) {
        return;
    }

    status = scenario_from_ui(ui, &scenario, &params);
    if (status != BIA_OK) {
        update_item_impacts(ui, NULL, FALSE);
        clear_kpis(ui);
        if (status == BIA_ERR_INVALID_ARGUMENT) {
            ui_set_notice(ui, GTK_MESSAGE_WARNING,
                          "Revise os campos destacados: informe números maiores ou iguais a zero (vírgula ou ponto).");
        } else {
            ui_set_notice(ui, GTK_MESSAGE_ERROR, bia_status_to_string(status));
        }
        return;
    }

    update_item_impacts(ui, &params, TRUE);

    status = bia_calculate(scenario, &result);
    bia_scenario_destroy(&scenario);
    if (status != BIA_OK) {
        clear_kpis(ui);
        if (status == BIA_ERR_EMPTY_SCENARIO) {
            ui_set_notice(ui, GTK_MESSAGE_INFO,
                          "Adicione ao menos um fator de impacto na tabela para calcular SLE, ALE e ROI.");
        } else {
            ui_set_notice(ui, GTK_MESSAGE_ERROR, bia_status_to_string(status));
        }
        return;
    }

    ui_clear_notice(ui);
    gtk_widget_set_sensitive(ui->send_compare_btn, TRUE);

    text = format_brl(result.sle);
    gtk_label_set_text(GTK_LABEL(ui->kpi_values[0]), text);
    g_free(text);

    text = format_brl(result.ale);
    gtk_label_set_text(GTK_LABEL(ui->kpi_values[1]), text);
    g_free(text);

    text = format_brl(result.annual_balance);
    gtk_label_set_text(GTK_LABEL(ui->kpi_values[2]), text);
    g_free(text);
    widget_remove_class(ui->kpi_values[2], "value-positive");
    widget_remove_class(ui->kpi_values[2], "value-negative");
    widget_add_class(ui->kpi_values[2],
                     result.annual_balance >= 0.0 ? "value-positive" : "value-negative");

    text = format_percent(result.roi_percent);
    gtk_label_set_text(GTK_LABEL(ui->kpi_values[3]), text);
    g_free(text);
    widget_remove_class(ui->kpi_values[3], "value-positive");
    widget_remove_class(ui->kpi_values[3], "value-negative");
    widget_add_class(ui->kpi_values[3],
                     result.roi_percent >= 0.0 ? "value-positive" : "value-negative");

    widget_remove_class(ui->kpi_values[4], "badge-neutral");
    widget_remove_class(ui->kpi_values[4], "badge-viable");
    widget_remove_class(ui->kpi_values[4], "badge-review");
    if (result.viability == BIA_STATUS_VIABLE) {
        gtk_label_set_text(GTK_LABEL(ui->kpi_values[4]), "VIÁVEL");
        widget_add_class(ui->kpi_values[4], "badge-viable");
    } else {
        gtk_label_set_text(GTK_LABEL(ui->kpi_values[4]), "REVISAR");
        widget_add_class(ui->kpi_values[4], "badge-review");
    }

    {
        gchar *rto_s = format_brl(result.total_rto_cost);
        gchar *rpo_s = format_brl(result.total_rpo_cost);
        gchar *sla_s = format_brl(result.total_sla_cost);
        gchar *fix_s = format_brl(result.total_fixed_cost);
        gchar *summary = g_strdup_printf(
            "Composição do SLE — RTO: %s  ·  RPO: %s  ·  SLA: %s  ·  Fixo: %s",
            rto_s, rpo_s, sla_s, fix_s);

        gtk_label_set_text(GTK_LABEL(ui->breakdown_label), summary);
        g_free(rto_s);
        g_free(rpo_s);
        g_free(sla_s);
        g_free(fix_s);
        g_free(summary);
    }
}

/* ---------- cell data funcs para formatacao numerica ---------- */

static void render_brl_cell(GtkTreeViewColumn *col, GtkCellRenderer *cell,
                            GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    gint column_id = GPOINTER_TO_INT(data);
    double value = 0.0;
    gchar *text;

    (void)col;
    gtk_tree_model_get(model, iter, column_id, &value, -1);
    text = format_brl(value);
    g_object_set(cell, "text", text, NULL);
    g_free(text);
}

static void render_multiplier_cell(GtkTreeViewColumn *col, GtkCellRenderer *cell,
                                   GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
    gint column_id = GPOINTER_TO_INT(data);
    double value = 0.0;
    gchar *text;

    (void)col;
    gtk_tree_model_get(model, iter, column_id, &value, -1);
    text = g_strdup_printf("%.4g", value);
    g_object_set(cell, "text", text, NULL);
    g_free(text);
}

/* ---------- callbacks da aba Cenário ---------- */

static void on_param_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    recalculate_scenario((bia_ui_t *)data);
}

static void on_item_selection_changed(GtkTreeSelection *selection, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    gboolean has_selection = gtk_tree_selection_get_selected(selection, NULL, NULL);

    gtk_widget_set_sensitive(ui->remove_item_btn, has_selection);
}

static void on_description_edited(GtkCellRendererText *renderer, gchar *path,
                                  gchar *new_text, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeIter iter;

    (void)renderer;
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter,
                           COL_DESCRIPTION, new_text, -1);
    }
}

static void on_type_edited(GtkCellRendererText *renderer, gchar *path,
                           gchar *new_text, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeIter iter;
    bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;

    (void)renderer;
    if (!type_from_text(new_text, &type)) {
        ui_set_notice(ui, GTK_MESSAGE_WARNING,
                      "Tipo de impacto inválido. Selecione uma opção da lista.");
        return;
    }
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter,
                           COL_TYPE, type_to_label(type), -1);
        recalculate_scenario(ui);
    }
}

static void on_rate_edited(GtkCellRendererText *renderer, gchar *path,
                           gchar *new_text, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeIter iter;
    double value = 0.0;

    (void)renderer;
    if (!parse_double_text(new_text, &value) || value < 0.0) {
        ui_set_notice(ui, GTK_MESSAGE_WARNING,
                      "Taxa unitária inválida: informe um número maior ou igual a zero.");
        return;
    }
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter, COL_RATE, value, -1);
        recalculate_scenario(ui);
    }
}

static void on_multiplier_edited(GtkCellRendererText *renderer, gchar *path,
                                 gchar *new_text, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeIter iter;
    double value = 0.0;

    (void)renderer;
    if (!parse_double_text(new_text, &value) || value < 0.0) {
        ui_set_notice(ui, GTK_MESSAGE_WARNING,
                      "Multiplicador inválido: informe um número maior ou igual a zero.");
        return;
    }
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter, COL_MULTIPLIER, value, -1);
        recalculate_scenario(ui);
    }
}

static void on_add_item(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeIter iter;
    GtkTreePath *path;
    GtkTreeViewColumn *first_col;

    (void)button;
    gtk_list_store_append(ui->items_store, &iter);
    gtk_list_store_set(ui->items_store, &iter,
                       COL_DESCRIPTION, "Novo item",
                       COL_TYPE, BIA_TYPE_LABELS[0],
                       COL_RATE, 0.0,
                       COL_MULTIPLIER, 1.0,
                       COL_IMPACT, 0.0,
                       -1);
    recalculate_scenario(ui);

    path = gtk_tree_model_get_path(GTK_TREE_MODEL(ui->items_store), &iter);
    first_col = gtk_tree_view_get_column(GTK_TREE_VIEW(ui->items_view), 0);
    if (path) {
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(ui->items_view), path, first_col, TRUE);
        gtk_tree_path_free(path);
    }
}

static void on_remove_item(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->items_view));
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;

    (void)button;
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) {
        return;
    }
    gtk_list_store_remove(ui->items_store, &iter);
    recalculate_scenario(ui);
}

static void on_load_scenario(GtkWidget *widget, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkWidget *dialog;
    GtkFileFilter *filter;

    (void)widget;
    dialog = gtk_file_chooser_dialog_new(
        "Carregar cenário (CSV ou JSON)", GTK_WINDOW(ui->window),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancelar", GTK_RESPONSE_CANCEL,
        "_Abrir", GTK_RESPONSE_ACCEPT, NULL);

    filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "Cenários BIA (*.csv, *.json)");
    gtk_file_filter_add_pattern(filter, "*.csv");
    gtk_file_filter_add_pattern(filter, "*.json");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gchar *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        bia_scenario_t *scenario = NULL;
        bia_status_t status = bia_io_import_scenario(filename, &scenario);

        if (status == BIA_OK) {
            ui_load_scenario(ui, scenario);
            bia_scenario_destroy(&scenario);
            gtk_stack_set_visible_child_name(GTK_STACK(ui->stack), "scenario");
        } else {
            show_error_dialog(ui, "Falha ao carregar o cenário", status);
        }
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

static void save_scenario(bia_ui_t *ui, gboolean as_json)
{
    bia_scenario_t *scenario = NULL;
    bia_result_t result;
    bia_status_t status;
    GtkWidget *dialog;

    status = scenario_from_ui(ui, &scenario, NULL);
    if (status == BIA_OK) {
        status = bia_calculate(scenario, &result);
    }
    if (status != BIA_OK) {
        bia_scenario_destroy(&scenario);
        recalculate_scenario(ui);
        return;
    }

    dialog = gtk_file_chooser_dialog_new(
        as_json ? "Salvar relatório em JSON" : "Salvar relatório em CSV",
        GTK_WINDOW(ui->window), GTK_FILE_CHOOSER_ACTION_SAVE,
        "_Cancelar", GTK_RESPONSE_CANCEL,
        "_Salvar", GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog),
                                      as_json ? "cenario.json" : "cenario.csv");

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gchar *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        status = as_json ? bia_io_export_json(filename, scenario, &result)
                         : bia_io_export_csv(filename, scenario, &result);
        g_free(filename);
        if (status != BIA_OK) {
            show_error_dialog(ui, "Falha ao salvar o relatório", status);
        }
    }
    bia_scenario_destroy(&scenario);
    gtk_widget_destroy(dialog);
}

static void on_save_csv(GtkWidget *widget, gpointer data)
{
    (void)widget;
    save_scenario((bia_ui_t *)data, FALSE);
}

static void on_save_json(GtkWidget *widget, gpointer data)
{
    (void)widget;
    save_scenario((bia_ui_t *)data, TRUE);
}

/* ---------- callbacks da aba Comparação ---------- */

static bia_status_t append_comparison(bia_ui_t *ui, bia_scenario_t *scenario)
{
    bia_scenario_t **temporary = NULL;
    size_t new_capacity;

    if (ui->comparison_count == ui->comparison_capacity) {
        new_capacity = ui->comparison_capacity ? ui->comparison_capacity * 2u : 4u;
        temporary = realloc(ui->comparison, new_capacity * sizeof(*ui->comparison));
        if (!temporary) {
            return BIA_ERR_OUT_OF_MEMORY;
        }
        ui->comparison = temporary;
        ui->comparison_capacity = new_capacity;
    }
    ui->comparison[ui->comparison_count++] = scenario;
    return BIA_OK;
}

static void refresh_comparison(bia_ui_t *ui)
{
    bia_comparison_row_t *rows = NULL;
    bia_status_t status = BIA_OK;
    size_t i;

    if (ui->comparison_count == 0) {
        gtk_list_store_clear(ui->compare_store);
        gtk_stack_set_visible_child_name(GTK_STACK(ui->compare_stack), "empty");
        gtk_widget_set_sensitive(ui->remove_compare_btn, FALSE);
        return;
    }

    rows = g_new0(bia_comparison_row_t, ui->comparison_count);
    status = bia_compare((const bia_scenario_t *const *)ui->comparison,
                         ui->comparison_count, rows);
    if (status != BIA_OK) {
        show_error_dialog(ui, "Falha ao comparar cenários", status);
        g_free(rows);
        return;
    }

    gtk_list_store_clear(ui->compare_store);
    for (i = 0; i < ui->comparison_count; ++i) {
        GtkTreeIter iter;
        gchar *rto_s = format_hours(rows[i].rto_hours);
        gchar *rpo_s = format_hours(rows[i].rpo_hours);
        gchar *sle_s = format_brl(rows[i].sle);
        gchar *ale_s = format_brl(rows[i].ale);
        gchar *cost_s = format_brl(rows[i].dr_annual_cost);
        gchar *bal_s = format_brl(rows[i].annual_balance);
        gchar *roi_s = format_percent(rows[i].roi_percent);
        const char *status_s = rows[i].viability == BIA_STATUS_VIABLE ? "VIÁVEL" : "REVISAR";
        const char *bal_color = rows[i].annual_balance >= 0.0 ? "#15803d" : "#c2410c";
        const char *status_color = rows[i].viability == BIA_STATUS_VIABLE ? "#166534" : "#b45309";

        gtk_list_store_append(ui->compare_store, &iter);
        gtk_list_store_set(ui->compare_store, &iter,
                           CMP_NAME, rows[i].name,
                           CMP_RTO, rto_s,
                           CMP_RPO, rpo_s,
                           CMP_SLE, sle_s,
                           CMP_ALE, ale_s,
                           CMP_COST, cost_s,
                           CMP_BALANCE, bal_s,
                           CMP_ROI, roi_s,
                           CMP_STATUS, status_s,
                           CMP_BALANCE_COLOR, bal_color,
                           CMP_STATUS_COLOR, status_color,
                           -1);
        g_free(rto_s);
        g_free(rpo_s);
        g_free(sle_s);
        g_free(ale_s);
        g_free(cost_s);
        g_free(bal_s);
        g_free(roi_s);
    }
    g_free(rows);
    gtk_stack_set_visible_child_name(GTK_STACK(ui->compare_stack), "table");
}

static void on_compare_selection_changed(GtkTreeSelection *selection, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    gboolean has_selection = gtk_tree_selection_get_selected(selection, NULL, NULL);

    gtk_widget_set_sensitive(ui->remove_compare_btn, has_selection);
}

static void on_add_comparison(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    bia_scenario_t *scenario = NULL;
    bia_scenario_t *snapshot = NULL;
    bia_result_t check_result;
    bia_status_t status;

    (void)button;
    status = scenario_from_ui(ui, &scenario, NULL);
    if (status != BIA_OK) {
        recalculate_scenario(ui);
        return;
    }
    status = bia_calculate(scenario, &check_result);
    if (status != BIA_OK) {
        bia_scenario_destroy(&scenario);
        recalculate_scenario(ui);
        return;
    }
    status = bia_scenario_clone(scenario, &snapshot);
    bia_scenario_destroy(&scenario);
    if (status != BIA_OK) {
        show_error_dialog(ui, "Não foi possível clonar o cenário", status);
        return;
    }

    status = append_comparison(ui, snapshot);
    if (status != BIA_OK) {
        bia_scenario_destroy(&snapshot);
        show_error_dialog(ui, "Não foi possível adicionar o cenário", status);
        return;
    }
    refresh_comparison(ui);
    gtk_stack_set_visible_child_name(GTK_STACK(ui->stack), "comparison");
}

static void on_remove_comparison(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->compare_view));
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;
    GtkTreePath *path = NULL;
    gint *indices = NULL;
    size_t index;
    size_t i;

    (void)button;
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) {
        return;
    }
    path = gtk_tree_model_get_path(model, &iter);
    if (!path) {
        return;
    }
    indices = gtk_tree_path_get_indices(path);
    index = (size_t)indices[0];
    gtk_tree_path_free(path);

    if (index >= ui->comparison_count) {
        return;
    }
    bia_scenario_destroy(&ui->comparison[index]);
    for (i = index + 1u; i < ui->comparison_count; ++i) {
        ui->comparison[i - 1u] = ui->comparison[i];
    }
    --ui->comparison_count;
    refresh_comparison(ui);
}

/* ---------- callbacks da aba Curva ---------- */

static void regenerate_curve(bia_ui_t *ui, gboolean notify_on_error)
{
    bia_scenario_t *scenario = NULL;
    bia_params_t params;
    bia_status_t status;
    gchar **tokens = NULL;
    double *steps = NULL;
    bia_curve_point_t *points = NULL;
    size_t count = 0;
    size_t i;

    tokens = g_strsplit(gtk_entry_get_text(GTK_ENTRY(ui->steps_entry)), ",", -1);
    while (tokens[count]) {
        ++count;
    }
    if (count == 0) {
        g_strfreev(tokens);
        gtk_list_store_clear(ui->curve_store);
        bia_curve_chart_clear(ui->curve_chart);
        set_entry_invalid(ui->steps_entry, TRUE);
        if (notify_on_error) {
            ui_set_notice(ui, GTK_MESSAGE_WARNING,
                          "Informe ao menos uma hora para gerar a curva.");
        }
        return;
    }

    steps = g_new(double, count);
    points = g_new(bia_curve_point_t, count);
    for (i = 0; i < count; ++i) {
        if (!parse_double_text(tokens[i], &steps[i]) || steps[i] < 0.0) {
            set_entry_invalid(ui->steps_entry, TRUE);
            if (notify_on_error) {
                ui_set_notice(ui, GTK_MESSAGE_WARNING,
                              "Passos inválidos: informe horas >= 0 separadas por vírgula (ex.: 0.5, 1, 2, 4).");
            }
            g_free(steps);
            g_free(points);
            g_strfreev(tokens);
            return;
        }
    }
    g_strfreev(tokens);
    set_entry_invalid(ui->steps_entry, FALSE);

    status = scenario_from_ui(ui, &scenario, &params);
    if (status != BIA_OK) {
        g_free(steps);
        g_free(points);
        gtk_list_store_clear(ui->curve_store);
        bia_curve_chart_clear(ui->curve_chart);
        if (notify_on_error) {
            recalculate_scenario(ui);
        }
        return;
    }
    status = bia_calculate_downtime_curve(scenario, steps, count, points);
    bia_scenario_destroy(&scenario);
    g_free(steps);
    if (status != BIA_OK) {
        g_free(points);
        gtk_list_store_clear(ui->curve_store);
        bia_curve_chart_clear(ui->curve_chart);
        if (notify_on_error) {
            ui_set_notice(ui, GTK_MESSAGE_INFO, bia_status_to_string(status));
        }
        return;
    }

    ui_clear_notice(ui);
    bia_curve_chart_set_data(ui->curve_chart, points, count, params.sla_trigger_hours);

    gtk_list_store_clear(ui->curve_store);
    for (i = 0; i < count; ++i) {
        GtkTreeIter iter;
        gchar *hours = format_hours(points[i].downtime_hours);
        gchar *cost = format_brl(points[i].accumulated_cost);
        const char *flag = points[i].sla_triggered ? "Ativado" : "Dentro do SLA";
        const char *color = points[i].sla_triggered ? "#b45309" : "#15803d";

        gtk_list_store_append(ui->curve_store, &iter);
        gtk_list_store_set(ui->curve_store, &iter,
                           CRV_HOURS, hours,
                           CRV_COST, cost,
                           CRV_SLA, flag,
                           CRV_SLA_COLOR, color,
                           -1);
        g_free(hours);
        g_free(cost);
    }
    g_free(points);
}

static void on_generate_curve(GtkWidget *widget, gpointer data)
{
    (void)widget;
    regenerate_curve((bia_ui_t *)data, TRUE);
}

static void apply_curve_preset(bia_ui_t *ui, const char *preset)
{
    gtk_entry_set_text(GTK_ENTRY(ui->steps_entry), preset);
    regenerate_curve(ui, TRUE);
}

static void on_preset_24h(GtkButton *button, gpointer data)
{
    (void)button;
    apply_curve_preset((bia_ui_t *)data, "0.5, 1, 2, 4, 8, 12, 24");
}

static void on_preset_72h(GtkButton *button, gpointer data)
{
    (void)button;
    apply_curve_preset((bia_ui_t *)data, "0.5, 1, 2, 4, 8, 12, 24, 48, 72");
}

static void on_preset_7d(GtkButton *button, gpointer data)
{
    (void)button;
    apply_curve_preset((bia_ui_t *)data, "1, 4, 8, 24, 48, 72, 120, 168");
}

static void on_stack_visible_changed(GObject *stack, GParamSpec *pspec, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    const char *name = gtk_stack_get_visible_child_name(GTK_STACK(stack));

    (void)pspec;
    if (name && !strcmp(name, "curve")) {
        regenerate_curve(ui, FALSE);
    }
}

/* ---------- construcao dos componentes ---------- */

static GtkWidget *add_labeled_entry(GtkWidget *grid, const char *label_text,
                                    const char *tooltip, gint left, gint top,
                                    const char *initial, GCallback on_change,
                                    gpointer data)
{
    GtkWidget *label = gtk_label_new(label_text);
    GtkWidget *entry = gtk_entry_new();

    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    widget_add_class(label, "field-label");
    gtk_entry_set_text(GTK_ENTRY(entry), initial);
    gtk_widget_set_hexpand(entry, TRUE);
    if (tooltip) {
        gtk_widget_set_tooltip_text(entry, tooltip);
        gtk_widget_set_tooltip_text(label, tooltip);
    }
    if (on_change) {
        g_signal_connect(entry, "changed", on_change, data);
    }
    gtk_grid_attach(GTK_GRID(grid), label, left, top, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry, left + 1, top, 1, 1);
    return entry;
}

static GtkTreeViewColumn *add_text_column(GtkTreeView *view, const char *title,
                                          gint column_id, gboolean editable,
                                          gfloat xalign, gboolean expand,
                                          GCallback callback, gpointer data)
{
    GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *column;

    g_object_set(renderer, "xalign", xalign, NULL);
    if (editable) {
        g_object_set(renderer, "editable", TRUE, NULL);
        g_signal_connect(renderer, "edited", callback, data);
    }
    column = gtk_tree_view_column_new_with_attributes(title, renderer,
                                                      "text", column_id, NULL);
    gtk_tree_view_column_set_alignment(column, xalign);
    gtk_tree_view_column_set_expand(column, expand);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_append_column(view, column);
    return column;
}

static GtkTreeViewColumn *add_colored_column(GtkTreeView *view, const char *title,
                                             gint text_col, gint color_col,
                                             gfloat xalign, gboolean bold)
{
    GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *column;

    g_object_set(renderer, "xalign", xalign, NULL);
    if (bold) {
        g_object_set(renderer, "weight", PANGO_WEIGHT_BOLD, NULL);
    }
    column = gtk_tree_view_column_new_with_attributes(title, renderer,
                                                      "text", text_col,
                                                      "foreground", color_col, NULL);
    gtk_tree_view_column_set_alignment(column, xalign);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_append_column(view, column);
    return column;
}

static void label_enable_tabular_nums(GtkWidget *label)
{
#if PANGO_VERSION_CHECK(1, 38, 0)
    PangoAttrList *attrs = pango_attr_list_new();

    pango_attr_list_insert(attrs, pango_attr_font_features_new("tnum=1"));
    gtk_label_set_attributes(GTK_LABEL(label), attrs);
    pango_attr_list_unref(attrs);
#else
    (void)label;
#endif
}

static GtkWidget *make_kpi_column(const char *label_text, GtkWidget **out_value_label)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *title = gtk_label_new(label_text);
    GtkWidget *value = gtk_label_new("—");

    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    gtk_label_set_xalign(GTK_LABEL(value), 0.0f);
    widget_add_class(title, "kpi-label");
    widget_add_class(value, "kpi-value");
    label_enable_tabular_nums(value);

    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), value, FALSE, FALSE, 0);
    gtk_widget_set_hexpand(box, TRUE);
    *out_value_label = value;
    return box;
}

static void build_scenario_tab(bia_ui_t *ui)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    GtkWidget *params_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget *params_title = gtk_label_new("Parâmetros do cenário");
    GtkWidget *fields = gtk_grid_new();

    GtkWidget *items_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *items_header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *items_title = gtk_label_new("Fatores de impacto (BIA)");
    GtkWidget *add_btn = gtk_button_new_with_label("Adicionar item");
    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);

    GtkWidget *results_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget *kpi_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    GtkWidget *viab_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *viab_title = gtk_label_new("Viabilidade");

    GtkListStore *type_store = gtk_list_store_new(1, G_TYPE_STRING);
    GtkTreeIter type_iter;
    GtkCellRenderer *renderer;
    GtkTreeViewColumn *column;
    GtkTreeSelection *selection;
    static const char *const kpi_titles[4] = {
        "SLE (por incidente)", "ALE (anual)", "Saldo anual", "ROI da solução DR"
    };
    size_t i;

    gtk_container_set_border_width(GTK_CONTAINER(page), 14);

    /* Painel de parametros */
    widget_add_class(params_panel, "panel-card");
    gtk_label_set_xalign(GTK_LABEL(params_title), 0.0f);
    widget_add_class(params_title, "section-title");
    gtk_box_pack_start(GTK_BOX(params_panel), params_title, FALSE, FALSE, 0);

    gtk_grid_set_row_spacing(GTK_GRID(fields), 8);
    gtk_grid_set_column_spacing(GTK_GRID(fields), 12);
    ui->name_entry = add_labeled_entry(
        fields, "Nome", "Identificação deste cenário na comparação e exportação.",
        0, 0, "Cenário Base", G_CALLBACK(on_param_changed), ui);
    ui->rto_entry = add_labeled_entry(
        fields, "RTO (h)", "Tempo máximo de indisponibilidade em horas (>= 0).",
        2, 0, "2", G_CALLBACK(on_param_changed), ui);
    ui->rpo_entry = add_labeled_entry(
        fields, "RPO (h)", "Janela de perda de dados em horas (>= 0).",
        4, 0, "4", G_CALLBACK(on_param_changed), ui);
    ui->aro_entry = add_labeled_entry(
        fields, "ARO (×/ano)", "Frequência anual esperada do desastre (ex.: 0,2 = 1× a cada 5 anos).",
        0, 1, "0.2", G_CALLBACK(on_param_changed), ui);
    ui->sla_entry = add_labeled_entry(
        fields, "Gatilho SLA (h)", "Penalidades de SLA disparam quando RTO > gatilho.",
        2, 1, "1", G_CALLBACK(on_param_changed), ui);
    ui->cost_entry = add_labeled_entry(
        fields, "Custo anual DR (R$)", "Investimento anual na solução de backup/DR (>= 0).",
        4, 1, "30000", G_CALLBACK(on_param_changed), ui);
    gtk_box_pack_start(GTK_BOX(params_panel), fields, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), params_panel, FALSE, FALSE, 0);

    /* Painel de fatores de impacto */
    widget_add_class(items_panel, "panel-card");
    gtk_label_set_xalign(GTK_LABEL(items_title), 0.0f);
    widget_add_class(items_title, "section-title");
    gtk_box_pack_start(GTK_BOX(items_header), items_title, TRUE, TRUE, 0);

    gtk_button_set_image(GTK_BUTTON(add_btn),
                         gtk_image_new_from_icon_name("list-add-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(add_btn), TRUE);
    g_signal_connect(add_btn, "clicked", G_CALLBACK(on_add_item), ui);
    gtk_box_pack_start(GTK_BOX(items_header), add_btn, FALSE, FALSE, 0);

    ui->remove_item_btn = gtk_button_new_with_label("Remover item");
    gtk_button_set_image(GTK_BUTTON(ui->remove_item_btn),
                         gtk_image_new_from_icon_name("list-remove-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(ui->remove_item_btn), TRUE);
    gtk_widget_set_sensitive(ui->remove_item_btn, FALSE);
    g_signal_connect(ui->remove_item_btn, "clicked", G_CALLBACK(on_remove_item), ui);
    gtk_box_pack_start(GTK_BOX(items_header), ui->remove_item_btn, FALSE, FALSE, 0);

    ui->send_compare_btn = gtk_button_new_with_label("Enviar à comparação");
    g_signal_connect(ui->send_compare_btn, "clicked", G_CALLBACK(on_add_comparison), ui);
    gtk_box_pack_start(GTK_BOX(items_header), ui->send_compare_btn, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(items_panel), items_header, FALSE, FALSE, 0);

    ui->items_store = gtk_list_store_new(ITEM_COLUMNS,
                                         G_TYPE_STRING, G_TYPE_STRING,
                                         G_TYPE_DOUBLE, G_TYPE_DOUBLE,
                                         G_TYPE_DOUBLE);
    ui->items_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui->items_store));
    gtk_tree_view_set_grid_lines(GTK_TREE_VIEW(ui->items_view),
                                 GTK_TREE_VIEW_GRID_LINES_HORIZONTAL);

    add_text_column(GTK_TREE_VIEW(ui->items_view), "Descrição",
                    COL_DESCRIPTION, TRUE, 0.0f, TRUE,
                    G_CALLBACK(on_description_edited), ui);

    for (i = 0; i < 4; ++i) {
        gtk_list_store_append(type_store, &type_iter);
        gtk_list_store_set(type_store, &type_iter, 0, BIA_TYPE_LABELS[i], -1);
    }
    renderer = gtk_cell_renderer_combo_new();
    g_object_set(renderer, "model", type_store, "text-column", 0,
                 "has-entry", FALSE, "editable", TRUE, NULL);
    g_signal_connect(renderer, "edited", G_CALLBACK(on_type_edited), ui);
    column = gtk_tree_view_column_new_with_attributes("Tipo de impacto", renderer,
                                                      "text", COL_TYPE, NULL);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(ui->items_view), column);

    /* Taxa unitaria formatada */
    renderer = gtk_cell_renderer_text_new();
    g_object_set(renderer, "editable", TRUE, "xalign", 1.0f, NULL);
    g_signal_connect(renderer, "edited", G_CALLBACK(on_rate_edited), ui);
    column = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(column, "Taxa unitária (R$)");
    gtk_tree_view_column_set_alignment(column, 1.0f);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_column_pack_start(column, renderer, TRUE);
    gtk_tree_view_column_set_cell_data_func(column, renderer, render_brl_cell,
                                            GINT_TO_POINTER(COL_RATE), NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(ui->items_view), column);

    /* Multiplicador formatado */
    renderer = gtk_cell_renderer_text_new();
    g_object_set(renderer, "editable", TRUE, "xalign", 1.0f, NULL);
    g_signal_connect(renderer, "edited", G_CALLBACK(on_multiplier_edited), ui);
    column = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(column, "Multiplicador");
    gtk_tree_view_column_set_alignment(column, 1.0f);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_column_pack_start(column, renderer, TRUE);
    gtk_tree_view_column_set_cell_data_func(column, renderer, render_multiplier_cell,
                                            GINT_TO_POINTER(COL_MULTIPLIER), NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(ui->items_view), column);

    /* Impacto calculado no SLE */
    renderer = gtk_cell_renderer_text_new();
    g_object_set(renderer, "xalign", 1.0f, "weight", PANGO_WEIGHT_SEMIBOLD, NULL);
    column = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(column, "Impacto no SLE");
    gtk_tree_view_column_set_alignment(column, 1.0f);
    gtk_tree_view_column_set_resizable(column, TRUE);
    gtk_tree_view_column_pack_start(column, renderer, TRUE);
    gtk_tree_view_column_set_cell_data_func(column, renderer, render_brl_cell,
                                            GINT_TO_POINTER(COL_IMPACT), NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(ui->items_view), column);

    selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->items_view));
    g_signal_connect(selection, "changed", G_CALLBACK(on_item_selection_changed), ui);
    g_signal_connect(ui->items_view, "key-press-event", G_CALLBACK(on_items_key_press), ui);

    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(scrolled), ui->items_view);
    gtk_box_pack_start(GTK_BOX(items_panel), scrolled, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(page), items_panel, TRUE, TRUE, 0);

    /* Painel de resultados (KPIs + breakdown) */
    widget_add_class(results_panel, "panel-card");
    for (i = 0; i < 4; ++i) {
        if (i > 0) {
            gtk_box_pack_start(GTK_BOX(kpi_row),
                               gtk_separator_new(GTK_ORIENTATION_VERTICAL),
                               FALSE, FALSE, 0);
        }
        gtk_box_pack_start(GTK_BOX(kpi_row),
                           make_kpi_column(kpi_titles[i], &ui->kpi_values[i]),
                           TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(kpi_row),
                       gtk_separator_new(GTK_ORIENTATION_VERTICAL),
                       FALSE, FALSE, 0);

    gtk_label_set_xalign(GTK_LABEL(viab_title), 0.0f);
    widget_add_class(viab_title, "kpi-label");
    ui->kpi_values[4] = gtk_label_new("—");
    gtk_widget_set_halign(ui->kpi_values[4], GTK_ALIGN_START);
    widget_add_class(ui->kpi_values[4], "badge-neutral");
    gtk_box_pack_start(GTK_BOX(viab_box), viab_title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(viab_box), ui->kpi_values[4], FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(kpi_row), viab_box, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(results_panel), kpi_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(results_panel),
                       gtk_separator_new(GTK_ORIENTATION_HORIZONTAL),
                       FALSE, FALSE, 0);

    ui->breakdown_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui->breakdown_label), 0.0f);
    widget_add_class(ui->breakdown_label, "breakdown-label");
    label_enable_tabular_nums(ui->breakdown_label);
    gtk_box_pack_start(GTK_BOX(results_panel), ui->breakdown_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), results_panel, FALSE, FALSE, 0);

    /* Itens iniciais alinhados ao cenario-base da planilha de referencia */
    ui->suppress_recalc = TRUE;
    append_item_row(ui, "Receita / Vendas perdidas", BIA_TYPE_LABELS[0], 15000.0, 0.6);
    append_item_row(ui, "Produtividade ociosa", BIA_TYPE_LABELS[0], 60.0, 25.0);
    append_item_row(ui, "Perda e retrabalho de dados", BIA_TYPE_LABELS[1], 35.0, 80.0);
    append_item_row(ui, "Multas / SLA contratual", BIA_TYPE_LABELS[2], 2500.0, 1.0);
    append_item_row(ui, "Horas extras de engenharia", BIA_TYPE_LABELS[3], 120.0, 16.0);
    append_item_row(ui, "Infraestrutura temporária", BIA_TYPE_LABELS[3], 1200.0, 1.0);
    ui->suppress_recalc = FALSE;

    g_object_unref(type_store);
    gtk_stack_add_titled(GTK_STACK(ui->stack), page, "scenario", "Cenário");
}

static void build_comparison_tab(bia_ui_t *ui)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    GtkWidget *empty_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget *empty_icon = gtk_image_new_from_icon_name("view-list-symbolic",
                                                         GTK_ICON_SIZE_DIALOG);
    GtkWidget *empty_title = gtk_label_new("Nenhum cenário em comparação");
    GtkWidget *empty_sub = gtk_label_new(
        "Configure parâmetros na aba Cenário e capture versões (Base, Intermediário, Avançado)\n"
        "para comparar RTO, RPO, ALE, saldo anual e ROI lado a lado.");
    GtkWidget *empty_btn = gtk_button_new_with_label("Adicionar cenário atual à comparação");

    GtkWidget *table_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *title = gtk_label_new("Comparação de cenários");
    GtkWidget *add_btn = gtk_button_new_with_label("Adicionar cenário atual");
    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
    GtkTreeSelection *selection;

    gtk_container_set_border_width(GTK_CONTAINER(page), 14);
    ui->compare_stack = gtk_stack_new();

    /* Empty state educativo */
    gtk_widget_set_halign(empty_box, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(empty_box, GTK_ALIGN_CENTER);
    widget_add_class(empty_title, "empty-title");
    widget_add_class(empty_sub, "empty-subtitle");
    gtk_label_set_justify(GTK_LABEL(empty_sub), GTK_JUSTIFY_CENTER);
    widget_add_class(empty_btn, "suggested-action");
    gtk_widget_set_halign(empty_btn, GTK_ALIGN_CENTER);
    g_signal_connect(empty_btn, "clicked", G_CALLBACK(on_add_comparison), ui);

    gtk_box_pack_start(GTK_BOX(empty_box), empty_icon, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(empty_box), empty_title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(empty_box), empty_sub, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(empty_box), empty_btn, FALSE, FALSE, 8);
    gtk_stack_add_named(GTK_STACK(ui->compare_stack), empty_box, "empty");

    /* Tabela de comparacao */
    widget_add_class(table_panel, "panel-card");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
    widget_add_class(title, "section-title");
    gtk_box_pack_start(GTK_BOX(toolbar), title, TRUE, TRUE, 0);

    gtk_button_set_image(GTK_BUTTON(add_btn),
                         gtk_image_new_from_icon_name("list-add-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(add_btn), TRUE);
    g_signal_connect(add_btn, "clicked", G_CALLBACK(on_add_comparison), ui);
    gtk_box_pack_start(GTK_BOX(toolbar), add_btn, FALSE, FALSE, 0);

    ui->remove_compare_btn = gtk_button_new_with_label("Remover selecionado");
    gtk_button_set_image(GTK_BUTTON(ui->remove_compare_btn),
                         gtk_image_new_from_icon_name("list-remove-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(ui->remove_compare_btn), TRUE);
    gtk_widget_set_sensitive(ui->remove_compare_btn, FALSE);
    g_signal_connect(ui->remove_compare_btn, "clicked", G_CALLBACK(on_remove_comparison), ui);
    gtk_box_pack_start(GTK_BOX(toolbar), ui->remove_compare_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(table_panel), toolbar, FALSE, FALSE, 0);

    ui->compare_store = gtk_list_store_new(CMP_COLUMNS,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING);
    ui->compare_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui->compare_store));
    gtk_tree_view_set_grid_lines(GTK_TREE_VIEW(ui->compare_view),
                                 GTK_TREE_VIEW_GRID_LINES_HORIZONTAL);

    add_text_column(GTK_TREE_VIEW(ui->compare_view), "Cenário", CMP_NAME, FALSE, 0.0f, TRUE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->compare_view), "RTO", CMP_RTO, FALSE, 1.0f, FALSE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->compare_view), "RPO", CMP_RPO, FALSE, 1.0f, FALSE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->compare_view), "SLE", CMP_SLE, FALSE, 1.0f, FALSE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->compare_view), "ALE", CMP_ALE, FALSE, 1.0f, FALSE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->compare_view), "Custo DR", CMP_COST, FALSE, 1.0f, FALSE, NULL, NULL);
    add_colored_column(GTK_TREE_VIEW(ui->compare_view), "Saldo anual", CMP_BALANCE, CMP_BALANCE_COLOR, 1.0f, TRUE);
    add_text_column(GTK_TREE_VIEW(ui->compare_view), "ROI", CMP_ROI, FALSE, 1.0f, FALSE, NULL, NULL);
    add_colored_column(GTK_TREE_VIEW(ui->compare_view), "Status", CMP_STATUS, CMP_STATUS_COLOR, 0.5f, TRUE);

    selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->compare_view));
    g_signal_connect(selection, "changed", G_CALLBACK(on_compare_selection_changed), ui);
    g_signal_connect(ui->compare_view, "key-press-event", G_CALLBACK(on_compare_key_press), ui);

    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(scrolled), ui->compare_view);
    gtk_box_pack_start(GTK_BOX(table_panel), scrolled, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(ui->compare_stack), table_panel, "table");

    gtk_stack_set_visible_child_name(GTK_STACK(ui->compare_stack), "empty");
    gtk_box_pack_start(GTK_BOX(page), ui->compare_stack, TRUE, TRUE, 0);
    gtk_stack_add_titled(GTK_STACK(ui->stack), page, "comparison", "Comparação");
}

static void build_curve_tab(bia_ui_t *ui)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *hours_label = gtk_label_new("Passos (h):");
    GtkWidget *preset_24 = gtk_button_new_with_label("24h");
    GtkWidget *preset_72 = gtk_button_new_with_label("72h");
    GtkWidget *preset_7d = gtk_button_new_with_label("7 dias");
    GtkWidget *gen_btn = gtk_button_new_with_label("Gerar curva");
    GtkWidget *chart_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);

    gtk_container_set_border_width(GTK_CONTAINER(page), 14);

    widget_add_class(hours_label, "field-label");
    ui->steps_entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(ui->steps_entry), "0.5, 1, 2, 4, 8, 12, 24");
    gtk_widget_set_hexpand(ui->steps_entry, TRUE);
    gtk_widget_set_tooltip_text(ui->steps_entry,
                                "Horas separadas por vírgula. Pressione Enter para atualizar.");
    g_signal_connect(ui->steps_entry, "activate", G_CALLBACK(on_generate_curve), ui);

    widget_add_class(preset_24, "preset-btn");
    widget_add_class(preset_72, "preset-btn");
    widget_add_class(preset_7d, "preset-btn");
    g_signal_connect(preset_24, "clicked", G_CALLBACK(on_preset_24h), ui);
    g_signal_connect(preset_72, "clicked", G_CALLBACK(on_preset_72h), ui);
    g_signal_connect(preset_7d, "clicked", G_CALLBACK(on_preset_7d), ui);
    g_signal_connect(gen_btn, "clicked", G_CALLBACK(on_generate_curve), ui);

    gtk_box_pack_start(GTK_BOX(controls), hours_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(controls), ui->steps_entry, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(controls), preset_24, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(controls), preset_72, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(controls), preset_7d, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(controls), gen_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), controls, FALSE, FALSE, 0);

    /* Grafico Cairo */
    widget_add_class(chart_panel, "panel-card");
    ui->curve_chart = bia_curve_chart_new();
    if (ui->curve_chart) {
        gtk_box_pack_start(GTK_BOX(chart_panel),
                           bia_curve_chart_widget(ui->curve_chart),
                           TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(page), chart_panel, FALSE, FALSE, 0);

    /* Tabela de pontos */
    ui->curve_store = gtk_list_store_new(CRV_COLUMNS, G_TYPE_STRING,
                                         G_TYPE_STRING, G_TYPE_STRING,
                                         G_TYPE_STRING);
    ui->curve_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui->curve_store));
    gtk_tree_view_set_grid_lines(GTK_TREE_VIEW(ui->curve_view),
                                 GTK_TREE_VIEW_GRID_LINES_HORIZONTAL);

    add_text_column(GTK_TREE_VIEW(ui->curve_view), "Duração da parada",
                    CRV_HOURS, FALSE, 1.0f, TRUE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->curve_view), "Custo acumulado",
                    CRV_COST, FALSE, 1.0f, TRUE, NULL, NULL);
    add_colored_column(GTK_TREE_VIEW(ui->curve_view), "Gatilho SLA",
                       CRV_SLA, CRV_SLA_COLOR, 0.5f, TRUE);

    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(scrolled), ui->curve_view);
    gtk_box_pack_start(GTK_BOX(page), scrolled, TRUE, TRUE, 0);

    gtk_stack_add_titled(GTK_STACK(ui->stack), page, "curve", "Curva de Downtime");
}

static gboolean on_items_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    (void)widget;
    if (event->keyval == GDK_KEY_Delete) {
        on_remove_item(NULL, data);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_compare_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    (void)widget;
    if (event->keyval == GDK_KEY_Delete) {
        on_remove_comparison(NULL, data);
        return TRUE;
    }
    return FALSE;
}

static void on_info_bar_response(GtkInfoBar *bar, gint response_id, gpointer data)
{
    (void)response_id;
    (void)data;
    gtk_widget_hide(GTK_WIDGET(bar));
}

static gboolean on_accel_quit(GtkAccelGroup *group, GObject *acceleratable,
                              guint keyval, GdkModifierType modifier, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;

    (void)group;
    (void)acceleratable;
    (void)keyval;
    (void)modifier;
    gtk_widget_destroy(ui->window);
    return TRUE;
}

static gboolean on_accel_load(GtkAccelGroup *group, GObject *acceleratable,
                              guint keyval, GdkModifierType modifier, gpointer data)
{
    (void)group;
    (void)acceleratable;
    (void)keyval;
    (void)modifier;
    on_load_scenario(NULL, data);
    return TRUE;
}

static gboolean on_accel_save_json(GtkAccelGroup *group, GObject *acceleratable,
                                   guint keyval, GdkModifierType modifier, gpointer data)
{
    (void)group;
    (void)acceleratable;
    (void)keyval;
    (void)modifier;
    save_scenario((bia_ui_t *)data, TRUE);
    return TRUE;
}

static gboolean on_accel_save_csv(GtkAccelGroup *group, GObject *acceleratable,
                                  guint keyval, GdkModifierType modifier, gpointer data)
{
    (void)group;
    (void)acceleratable;
    (void)keyval;
    (void)modifier;
    save_scenario((bia_ui_t *)data, FALSE);
    return TRUE;
}

static void on_window_destroy(GtkWidget *widget, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    size_t i;

    (void)widget;
    for (i = 0; i < ui->comparison_count; ++i) {
        bia_scenario_destroy(&ui->comparison[i]);
    }
    free(ui->comparison);
    ui->comparison = NULL;
    ui->comparison_count = 0;
    ui->comparison_capacity = 0;

    bia_curve_chart_free(&ui->curve_chart);

    if (ui->items_store) {
        g_object_unref(ui->items_store);
    }
    if (ui->compare_store) {
        g_object_unref(ui->compare_store);
    }
    if (ui->curve_store) {
        g_object_unref(ui->curve_store);
    }
    if (ui->css_provider) {
        g_object_unref(ui->css_provider);
    }
    gtk_main_quit();
}

int bia_ui_run(int argc, char **argv)
{
    bia_ui_t ui;
    GtkWidget *header;
    GtkWidget *switcher;
    GtkWidget *load_btn;
    GtkWidget *csv_btn;
    GtkWidget *json_btn;
    GtkWidget *main_box;
    GtkWidget *info_content;
    GtkAccelGroup *accel;
    GdkScreen *screen;

    memset(&ui, 0, sizeof(ui));
    gtk_init(&argc, &argv);

    ui.css_provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(ui.css_provider, BIA_UI_CSS, -1, NULL);
    screen = gdk_screen_get_default();
    if (screen) {
        gtk_style_context_add_provider_for_screen(
            screen, GTK_STYLE_PROVIDER(ui.css_provider),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }

    ui.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(ui.window), 1080, 700);
    g_signal_connect(ui.window, "destroy", G_CALLBACK(on_window_destroy), &ui);

    ui.stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(ui.stack),
                                  GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(ui.stack), 150);
    g_signal_connect(ui.stack, "notify::visible-child-name",
                     G_CALLBACK(on_stack_visible_changed), &ui);

    /* HeaderBar nativa */
    header = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(header), "d_calc");
    gtk_header_bar_set_subtitle(GTK_HEADER_BAR(header), "BIA · SLE · ALE");

    switcher = gtk_stack_switcher_new();
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(switcher), GTK_STACK(ui.stack));
    gtk_header_bar_set_custom_title(GTK_HEADER_BAR(header), switcher);

    load_btn = gtk_button_new_with_label("Carregar...");
    gtk_button_set_image(GTK_BUTTON(load_btn),
                         gtk_image_new_from_icon_name("document-open-symbolic",
                                                      GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(load_btn), TRUE);
    gtk_widget_set_tooltip_text(load_btn, "Carregar cenário CSV ou JSON (Ctrl+O)");
    g_signal_connect(load_btn, "clicked", G_CALLBACK(on_load_scenario), &ui);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(header), load_btn);

    json_btn = gtk_button_new_with_label("Salvar JSON");
    gtk_button_set_image(GTK_BUTTON(json_btn),
                         gtk_image_new_from_icon_name("document-save-symbolic",
                                                      GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(json_btn), TRUE);
    gtk_widget_set_tooltip_text(json_btn, "Exportar relatório em JSON (Ctrl+S)");
    g_signal_connect(json_btn, "clicked", G_CALLBACK(on_save_json), &ui);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), json_btn);

    csv_btn = gtk_button_new_with_label("Salvar CSV");
    gtk_widget_set_tooltip_text(csv_btn, "Exportar relatório em CSV (Ctrl+Shift+S)");
    g_signal_connect(csv_btn, "clicked", G_CALLBACK(on_save_csv), &ui);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), csv_btn);

    gtk_window_set_titlebar(GTK_WINDOW(ui.window), header);

    /* Atalhos de teclado */
    accel = gtk_accel_group_new();
    gtk_window_add_accel_group(GTK_WINDOW(ui.window), accel);
    gtk_accel_group_connect(accel, GDK_KEY_q, GDK_CONTROL_MASK, 0,
                            g_cclosure_new(G_CALLBACK(on_accel_quit), &ui, NULL));
    gtk_accel_group_connect(accel, GDK_KEY_o, GDK_CONTROL_MASK, 0,
                            g_cclosure_new(G_CALLBACK(on_accel_load), &ui, NULL));
    gtk_accel_group_connect(accel, GDK_KEY_s, GDK_CONTROL_MASK, 0,
                            g_cclosure_new(G_CALLBACK(on_accel_save_json), &ui, NULL));
    gtk_accel_group_connect(accel, GDK_KEY_s, GDK_CONTROL_MASK | GDK_SHIFT_MASK, 0,
                            g_cclosure_new(G_CALLBACK(on_accel_save_csv), &ui, NULL));
    g_object_unref(accel);

    /* Layout principal com InfoBar inline */
    main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    ui.info_bar = gtk_info_bar_new();
    gtk_info_bar_set_show_close_button(GTK_INFO_BAR(ui.info_bar), TRUE);
    g_signal_connect(ui.info_bar, "response", G_CALLBACK(on_info_bar_response), NULL);
    info_content = gtk_info_bar_get_content_area(GTK_INFO_BAR(ui.info_bar));
    ui.info_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui.info_label), 0.0f);
    gtk_container_add(GTK_CONTAINER(info_content), ui.info_label);
    gtk_widget_show_all(info_content);
    gtk_widget_set_no_show_all(ui.info_bar, TRUE);
    gtk_box_pack_start(GTK_BOX(main_box), ui.info_bar, FALSE, FALSE, 0);

    build_scenario_tab(&ui);
    build_comparison_tab(&ui);
    build_curve_tab(&ui);
    gtk_box_pack_start(GTK_BOX(main_box), ui.stack, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(ui.window), main_box);

    gtk_widget_show_all(ui.window);
    gtk_widget_hide(ui.info_bar);
    recalculate_scenario(&ui);
    regenerate_curve(&ui, FALSE);

    gtk_main();
    return 0;
}
