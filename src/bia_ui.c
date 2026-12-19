#include <gtk/gtk.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bia_comparator.h"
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
    ITEM_COLUMNS
} item_column_t;

typedef struct {
    GtkWidget *window;
    GtkWidget *notebook;

    GtkWidget *name_entry;
    GtkWidget *rto_entry;
    GtkWidget *rpo_entry;
    GtkWidget *aro_entry;
    GtkWidget *sla_entry;
    GtkWidget *cost_entry;
    GtkListStore *items_store;
    GtkWidget *items_view;
    GtkWidget *result_labels[5];

    GtkListStore *compare_store;
    GtkWidget *compare_view;
    bia_scenario_t **comparison;
    size_t comparison_count;
    size_t comparison_capacity;

    GtkWidget *steps_entry;
    GtkListStore *curve_store;
    GtkWidget *curve_view;
} bia_ui_t;

static const char *const BIA_TYPE_NAMES[4] = {
    "RTO_LINEAR", "RPO_LINEAR", "SLA_TRIGGER", "FIXED_RECOVERY"
};

static const char *const BIA_RESULT_NAMES[5] = {
    "SLE", "ALE", "Saldo anual", "ROI", "Viabilidade"
};

/* ---------- utilitarios ---------- */

static void show_error(bia_ui_t *ui, const char *title, bia_status_t status)
{
    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(ui->window), GTK_DIALOG_MODAL,
        GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title);

    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog),
                                             "%s", bia_status_to_string(status));
    (void)gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

static void show_message(bia_ui_t *ui, const char *message)
{
    GtkWidget *dialog = gtk_message_dialog_new(
        GTK_WINDOW(ui->window), GTK_DIALOG_MODAL,
        GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE, "%s", message);

    (void)gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

static int parse_double_text(const char *text, double *out_value)
{
    char *end = NULL;
    double value = 0.0;

    if (!text || !*text) {
        return 0;
    }
    value = g_ascii_strtod(text, &end);
    while (g_ascii_isspace(*end)) {
        ++end;
    }
    if (end == text || *end != '\0' || !isfinite(value)) {
        return 0;
    }
    *out_value = value;
    return 1;
}

static int parse_nonnegative(GtkWidget *entry, double *out_value)
{
    double value = 0.0;

    if (!parse_double_text(gtk_entry_get_text(GTK_ENTRY(entry)), &value) ||
        value < 0.0) {
        return 0;
    }
    *out_value = value;
    return 1;
}

static int type_from_text(const char *text, bia_impact_type_t *out_type)
{
    size_t i;

    for (i = 0; i < 4; ++i) {
        if (!strcmp(text, BIA_TYPE_NAMES[i])) {
            *out_type = (bia_impact_type_t)i;
            return 1;
        }
    }
    return 0;
}

static const char *type_to_text(bia_impact_type_t type)
{
    if ((int)type < 0 || (int)type > 3) {
        return BIA_TYPE_NAMES[0];
    }
    return BIA_TYPE_NAMES[(size_t)type];
}

static gchar *format_money(double value)
{
    return g_strdup_printf("%.2f", value);
}

static void set_entry_double(GtkWidget *entry, double value)
{
    gchar buffer[G_ASCII_DTOSTR_BUF_SIZE];

    g_ascii_dtostr(buffer, sizeof(buffer), value);
    gtk_entry_set_text(GTK_ENTRY(entry), buffer);
}

static void append_item_row(bia_ui_t *ui, const char *description,
                            const char *type, double rate, double multiplier)
{
    GtkTreeIter iter;

    gtk_list_store_append(ui->items_store, &iter);
    gtk_list_store_set(ui->items_store, &iter,
                       COL_DESCRIPTION, description,
                       COL_TYPE, type,
                       COL_RATE, rate,
                       COL_MULTIPLIER, multiplier,
                       -1);
}

static bia_status_t scenario_from_ui(bia_ui_t *ui, bia_scenario_t **out_scenario)
{
    bia_params_t params;
    bia_scenario_t *scenario = NULL;
    bia_status_t status = BIA_OK;
    GtkTreeIter iter;
    gboolean valid;
    const char *name = gtk_entry_get_text(GTK_ENTRY(ui->name_entry));

    if (!parse_nonnegative(ui->rto_entry, &params.rto_hours) ||
        !parse_nonnegative(ui->rpo_entry, &params.rpo_hours) ||
        !parse_nonnegative(ui->aro_entry, &params.aro_rate) ||
        !parse_nonnegative(ui->sla_entry, &params.sla_trigger_hours) ||
        !parse_nonnegative(ui->cost_entry, &params.dr_annual_cost)) {
        show_message(ui, "Parâmetros inválidos: use números maiores ou iguais a zero.");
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
            type_text = g_strdup(BIA_TYPE_NAMES[0]);
        }
        if (!type_from_text(type_text, &type) ||
            !isfinite(rate) || rate < 0.0 ||
            !isfinite(multiplier) || multiplier < 0.0) {
            show_message(ui, "Item inválido: revise o tipo e os valores numéricos.");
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
            append_item_row(ui, description, type_to_text(type), rate, multiplier);
        }
    }
}

/* ---------- callbacks da aba Cenário ---------- */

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
        show_message(ui, "Tipo inválido.");
        return;
    }
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter, COL_TYPE, new_text, -1);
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
        show_message(ui, "Informe um número maior ou igual a zero.");
        return;
    }
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter, COL_RATE, value, -1);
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
        show_message(ui, "Informe um número maior ou igual a zero.");
        return;
    }
    if (gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(ui->items_store),
                                            &iter, path)) {
        gtk_list_store_set(ui->items_store, &iter, COL_MULTIPLIER, value, -1);
    }
}

static void on_add_item(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;

    (void)button;
    append_item_row(ui, "Novo item", BIA_TYPE_NAMES[0], 0.0, 0.0);
}

static void on_remove_item(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->items_view));
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;

    (void)button;
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) {
        show_message(ui, "Selecione um item na tabela.");
        return;
    }
    gtk_list_store_remove(ui->items_store, &iter);
}

static void on_calculate(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    bia_scenario_t *scenario = NULL;
    bia_result_t result;
    bia_status_t status;

    (void)button;
    status = scenario_from_ui(ui, &scenario);
    if (status != BIA_OK) {
        if (status != BIA_ERR_INVALID_ARGUMENT) {
            show_error(ui, "Não foi possível montar o cenário", status);
        }
        return;
    }
    status = bia_calculate(scenario, &result);
    if (status == BIA_OK) {
        gchar *text;

        text = format_money(result.sle);
        gtk_label_set_text(GTK_LABEL(ui->result_labels[0]), text);
        g_free(text);
        text = format_money(result.ale);
        gtk_label_set_text(GTK_LABEL(ui->result_labels[1]), text);
        g_free(text);
        text = format_money(result.annual_balance);
        gtk_label_set_text(GTK_LABEL(ui->result_labels[2]), text);
        g_free(text);
        text = format_money(result.roi_percent);
        gtk_label_set_text(GTK_LABEL(ui->result_labels[3]), text);
        g_free(text);
        gtk_label_set_text(GTK_LABEL(ui->result_labels[4]),
                           result.viability == BIA_STATUS_VIABLE
                               ? "VIÁVEL" : "REVISAR");
    } else {
        show_error(ui, "Não foi possível calcular", status);
    }
    bia_scenario_destroy(&scenario);
}

static void on_load_scenario(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    GtkWidget *dialog;

    (void)button;
    dialog = gtk_file_chooser_dialog_new(
        "Carregar cenário (CSV ou JSON)", GTK_WINDOW(ui->window),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancelar", GTK_RESPONSE_CANCEL,
        "_Abrir", GTK_RESPONSE_ACCEPT, NULL);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        gchar *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        bia_scenario_t *scenario = NULL;
        bia_status_t status = bia_io_import_scenario(filename, &scenario);

        if (status == BIA_OK) {
            ui_load_scenario(ui, scenario);
            bia_scenario_destroy(&scenario);
        } else {
            show_error(ui, "Falha ao carregar o cenário", status);
        }
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

static void save_scenario(bia_ui_t *ui, gboolean as_json)
{
    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        as_json ? "Salvar relatório em JSON" : "Salvar relatório em CSV",
        GTK_WINDOW(ui->window), GTK_FILE_CHOOSER_ACTION_SAVE,
        "_Cancelar", GTK_RESPONSE_CANCEL,
        "_Salvar", GTK_RESPONSE_ACCEPT, NULL);
    bia_scenario_t *scenario = NULL;
    bia_result_t result;
    bia_status_t status;

    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog),
                                      as_json ? "cenario.json" : "cenario.csv");

    if (gtk_dialog_run(GTK_DIALOG(dialog)) != GTK_RESPONSE_ACCEPT) {
        gtk_widget_destroy(dialog);
        return;
    }

    status = scenario_from_ui(ui, &scenario);
    if (status == BIA_OK) {
        status = bia_calculate(scenario, &result);
    }
    if (status == BIA_OK) {
        gchar *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        status = as_json ? bia_io_export_json(filename, scenario, &result)
                         : bia_io_export_csv(filename, scenario, &result);
        g_free(filename);
    }
    if (status != BIA_OK && status != BIA_ERR_INVALID_ARGUMENT) {
        show_error(ui, "Falha ao salvar o relatório", status);
    }
    bia_scenario_destroy(&scenario);
    gtk_widget_destroy(dialog);
}

static void on_save_csv(GtkButton *button, gpointer data)
{
    (void)button;
    save_scenario((bia_ui_t *)data, FALSE);
}

static void on_save_json(GtkButton *button, gpointer data)
{
    (void)button;
    save_scenario((bia_ui_t *)data, TRUE);
}

/* ---------- callbacks da aba Comparação ---------- */

static bia_status_t append_comparison(bia_ui_t *ui, bia_scenario_t *scenario)
{
    bia_scenario_t **temporary = NULL;
    size_t new_capacity;
    GtkTreeIter iter;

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

    gtk_list_store_append(ui->compare_store, &iter);
    gtk_list_store_set(ui->compare_store, &iter,
                       0, "-", 1, "-", 2, "-", 3, "-", 4, "-",
                       5, "-", 6, "-", 7, "-", 8, "-", -1);
    return BIA_OK;
}

static void refresh_comparison(bia_ui_t *ui)
{
    bia_comparison_row_t *rows = NULL;
    bia_status_t status = BIA_OK;
    size_t i;

    if (ui->comparison_count == 0) {
        gtk_list_store_clear(ui->compare_store);
        return;
    }

    rows = g_new0(bia_comparison_row_t, ui->comparison_count);
    status = bia_compare((const bia_scenario_t *const *)ui->comparison,
                         ui->comparison_count, rows);
    if (status != BIA_OK) {
        show_error(ui, "Falha ao comparar cenários", status);
        g_free(rows);
        return;
    }

    gtk_list_store_clear(ui->compare_store);
    for (i = 0; i < ui->comparison_count; ++i) {
        GtkTreeIter iter;
        gchar *values[9];

        values[0] = g_strdup(rows[i].name);
        values[1] = format_money(rows[i].rto_hours);
        values[2] = format_money(rows[i].rpo_hours);
        values[3] = format_money(rows[i].sle);
        values[4] = format_money(rows[i].ale);
        values[5] = format_money(rows[i].dr_annual_cost);
        values[6] = format_money(rows[i].annual_balance);
        values[7] = format_money(rows[i].roi_percent);
        values[8] = g_strdup(rows[i].viability == BIA_STATUS_VIABLE
                                 ? "VIÁVEL" : "REVISAR");

        gtk_list_store_append(ui->compare_store, &iter);
        gtk_list_store_set(ui->compare_store, &iter,
                           0, values[0], 1, values[1], 2, values[2],
                           3, values[3], 4, values[4], 5, values[5],
                           6, values[6], 7, values[7], 8, values[8], -1);
        for (size_t column = 0; column < 9; ++column) {
            g_free(values[column]);
        }
    }
    g_free(rows);
}

static void on_add_comparison(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    bia_scenario_t *scenario = NULL;
    bia_scenario_t *snapshot = NULL;
    bia_result_t check_result;
    bia_status_t status;

    (void)button;
    status = scenario_from_ui(ui, &scenario);
    if (status != BIA_OK) {
        if (status != BIA_ERR_INVALID_ARGUMENT) {
            show_error(ui, "Não foi possível montar o cenário", status);
        }
        return;
    }
    status = bia_calculate(scenario, &check_result);
    if (status != BIA_OK) {
        bia_scenario_destroy(&scenario);
        show_error(ui, "Não foi possível adicionar o cenário", status);
        return;
    }
    status = bia_scenario_clone(scenario, &snapshot);
    bia_scenario_destroy(&scenario);
    if (status != BIA_OK) {
        show_error(ui, "Não foi possível clonar o cenário", status);
        return;
    }

    status = append_comparison(ui, snapshot);
    if (status != BIA_OK) {
        bia_scenario_destroy(&snapshot);
        show_error(ui, "Não foi possível adicionar o cenário", status);
        return;
    }
    refresh_comparison(ui);
}

static void on_refresh_comparison(GtkButton *button, gpointer data)
{
    (void)button;
    refresh_comparison((bia_ui_t *)data);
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
        show_message(ui, "Selecione uma linha na comparação.");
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

static void on_generate_curve(GtkButton *button, gpointer data)
{
    bia_ui_t *ui = (bia_ui_t *)data;
    bia_scenario_t *scenario = NULL;
    bia_status_t status;
    gchar **tokens = NULL;
    double *steps = NULL;
    bia_curve_point_t *points = NULL;
    size_t count = 0;
    size_t i;

    (void)button;
    tokens = g_strsplit(gtk_entry_get_text(GTK_ENTRY(ui->steps_entry)), ",", -1);
    while (tokens[count]) {
        ++count;
    }
    if (count == 0) {
        g_strfreev(tokens);
        show_message(ui, "Informe ao menos uma hora para a curva.");
        return;
    }

    steps = g_new(double, count);
    points = g_new(bia_curve_point_t, count);
    for (i = 0; i < count; ++i) {
        if (!parse_double_text(tokens[i], &steps[i]) || steps[i] < 0.0) {
            show_message(ui, "Passos inválidos: use horas separadas por vírgula.");
            g_free(steps);
            g_free(points);
            g_strfreev(tokens);
            return;
        }
    }
    g_strfreev(tokens);

    status = scenario_from_ui(ui, &scenario);
    if (status != BIA_OK) {
        g_free(steps);
        g_free(points);
        if (status != BIA_ERR_INVALID_ARGUMENT) {
            show_error(ui, "Não foi possível montar o cenário", status);
        }
        return;
    }
    status = bia_calculate_downtime_curve(scenario, steps, count, points);
    bia_scenario_destroy(&scenario);
    g_free(steps);
    if (status != BIA_OK) {
        g_free(points);
        show_error(ui, "Não foi possível calcular a curva", status);
        return;
    }

    gtk_list_store_clear(ui->curve_store);
    for (i = 0; i < count; ++i) {
        GtkTreeIter iter;
        gchar *hours = format_money(points[i].downtime_hours);
        gchar *cost = format_money(points[i].accumulated_cost);
        const char *flag = points[i].sla_triggered ? "Sim" : "Não";

        gtk_list_store_append(ui->curve_store, &iter);
        gtk_list_store_set(ui->curve_store, &iter,
                           0, hours, 1, cost, 2, flag, -1);
        g_free(hours);
        g_free(cost);
    }
    g_free(points);
}

/* ---------- construção das abas ---------- */

static GtkWidget *add_labeled_entry(GtkWidget *grid, const char *label_text,
                                    gint left, gint top, const char *initial)
{
    GtkWidget *entry = gtk_entry_new();

    gtk_grid_attach(GTK_GRID(grid), gtk_label_new(label_text), left, top, 1, 1);
    gtk_entry_set_text(GTK_ENTRY(entry), initial);
    gtk_grid_attach(GTK_GRID(grid), entry, left + 1, top, 1, 1);
    return entry;
}

static void add_button(GtkWidget *grid, const char *label_text,
                       gint left, gint top, GCallback callback, gpointer data)
{
    GtkWidget *button = gtk_button_new_with_label(label_text);

    gtk_grid_attach(GTK_GRID(grid), button, left, top, 1, 1);
    g_signal_connect(button, "clicked", callback, data);
}

static void add_text_column(GtkTreeView *view, const char *title, gint column_id,
                            gboolean editable, GCallback callback, gpointer data)
{
    GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *column;

    if (editable) {
        g_object_set(renderer, "editable", TRUE, NULL);
        g_signal_connect(renderer, "edited", callback, data);
    }
    column = gtk_tree_view_column_new_with_attributes(title, renderer,
                                                      "text", column_id, NULL);
    gtk_tree_view_append_column(view, column);
}

static void build_scenario_tab(bia_ui_t *ui)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *fields = gtk_grid_new();
    GtkWidget *buttons = gtk_grid_new();
    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
    GtkWidget *results = gtk_grid_new();
    GtkListStore *type_store = gtk_list_store_new(1, G_TYPE_STRING);
    GtkTreeIter type_iter;
    GtkCellRenderer *renderer;
    GtkTreeViewColumn *column;
    size_t i;

    gtk_container_set_border_width(GTK_CONTAINER(page), 10);
    gtk_grid_set_row_spacing(GTK_GRID(fields), 6);
    gtk_grid_set_column_spacing(GTK_GRID(fields), 6);
    gtk_grid_set_row_spacing(GTK_GRID(buttons), 6);
    gtk_grid_set_column_spacing(GTK_GRID(buttons), 6);

    ui->name_entry = add_labeled_entry(fields, "Nome", 0, 0, "Base");
    ui->rto_entry = add_labeled_entry(fields, "RTO (h)", 2, 0, "4");
    ui->rpo_entry = add_labeled_entry(fields, "RPO (h)", 0, 1, "2");
    ui->aro_entry = add_labeled_entry(fields, "ARO", 2, 1, "0.25");
    ui->sla_entry = add_labeled_entry(fields, "Gatilho SLA (h)", 0, 2, "1");
    ui->cost_entry = add_labeled_entry(fields, "Custo anual DR", 2, 2, "10000");
    gtk_box_pack_start(GTK_BOX(page), fields, FALSE, FALSE, 0);

    add_button(buttons, "Calcular", 0, 0, G_CALLBACK(on_calculate), ui);
    add_button(buttons, "Adicionar item", 1, 0, G_CALLBACK(on_add_item), ui);
    add_button(buttons, "Remover item", 2, 0, G_CALLBACK(on_remove_item), ui);
    add_button(buttons, "Carregar...", 0, 1, G_CALLBACK(on_load_scenario), ui);
    add_button(buttons, "Salvar CSV", 1, 1, G_CALLBACK(on_save_csv), ui);
    add_button(buttons, "Salvar JSON", 2, 1, G_CALLBACK(on_save_json), ui);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);

    ui->items_store = gtk_list_store_new(ITEM_COLUMNS,
                                         G_TYPE_STRING, G_TYPE_STRING,
                                         G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    ui->items_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui->items_store));
    add_text_column(GTK_TREE_VIEW(ui->items_view), "Descrição",
                    COL_DESCRIPTION, TRUE,
                    G_CALLBACK(on_description_edited), ui);

    for (i = 0; i < 4; ++i) {
        gtk_list_store_append(type_store, &type_iter);
        gtk_list_store_set(type_store, &type_iter, 0, BIA_TYPE_NAMES[i], -1);
    }
    renderer = gtk_cell_renderer_combo_new();
    g_object_set(renderer, "model", type_store, "text-column", 0,
                 "editable", TRUE, NULL);
    g_signal_connect(renderer, "edited", G_CALLBACK(on_type_edited), ui);
    column = gtk_tree_view_column_new_with_attributes("Tipo", renderer,
                                                      "text", COL_TYPE, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(ui->items_view), column);

    add_text_column(GTK_TREE_VIEW(ui->items_view), "Taxa unitária",
                    COL_RATE, TRUE, G_CALLBACK(on_rate_edited), ui);
    add_text_column(GTK_TREE_VIEW(ui->items_view), "Multiplicador",
                    COL_MULTIPLIER, TRUE, G_CALLBACK(on_multiplier_edited), ui);

    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scrolled), ui->items_view);
    gtk_box_pack_start(GTK_BOX(page), scrolled, TRUE, TRUE, 0);

    for (i = 0; i < 5; ++i) {
        gtk_grid_attach(GTK_GRID(results), gtk_label_new(BIA_RESULT_NAMES[i]),
                        (gint)i * 2, 0, 1, 1);
        ui->result_labels[i] = gtk_label_new("-");
        gtk_grid_attach(GTK_GRID(results), ui->result_labels[i],
                        (gint)i * 2 + 1, 0, 1, 1);
    }
    gtk_box_pack_start(GTK_BOX(page), results, FALSE, FALSE, 0);

    append_item_row(ui, "Receita perdida", BIA_TYPE_NAMES[0], 1000.0, 0.5);
    append_item_row(ui, "Multa SLA", BIA_TYPE_NAMES[2], 5000.0, 1.0);
    append_item_row(ui, "Hora extra TI", BIA_TYPE_NAMES[3], 2000.0, 1.0);

    g_object_unref(type_store);
    gtk_notebook_append_page(GTK_NOTEBOOK(ui->notebook), page,
                             gtk_label_new("Cenário"));
}

static void build_comparison_tab(bia_ui_t *ui)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *buttons = gtk_grid_new();
    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
    static const char *const titles[9] = {
        "Cenário", "RTO", "RPO", "SLE", "ALE",
        "Custo DR", "Saldo", "ROI", "Status"
    };
    gint i;

    gtk_container_set_border_width(GTK_CONTAINER(page), 10);
    gtk_grid_set_column_spacing(GTK_GRID(buttons), 6);

    add_button(buttons, "Adicionar à comparação", 0, 0,
               G_CALLBACK(on_add_comparison), ui);
    add_button(buttons, "Atualizar", 1, 0,
               G_CALLBACK(on_refresh_comparison), ui);
    add_button(buttons, "Remover selecionado", 2, 0,
               G_CALLBACK(on_remove_comparison), ui);
    gtk_box_pack_start(GTK_BOX(page), buttons, FALSE, FALSE, 0);

    ui->compare_store = gtk_list_store_new(9,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING, G_TYPE_STRING,
                                           G_TYPE_STRING);
    ui->compare_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui->compare_store));
    for (i = 0; i < 9; ++i) {
        add_text_column(GTK_TREE_VIEW(ui->compare_view), titles[i], i,
                        FALSE, NULL, NULL);
    }
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scrolled), ui->compare_view);
    gtk_box_pack_start(GTK_BOX(page), scrolled, TRUE, TRUE, 0);

    gtk_notebook_append_page(GTK_NOTEBOOK(ui->notebook), page,
                             gtk_label_new("Comparação"));
}

static void build_curve_tab(bia_ui_t *ui)
{
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *button = gtk_button_new_with_label("Gerar curva");
    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);

    gtk_container_set_border_width(GTK_CONTAINER(page), 10);

    ui->steps_entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(ui->steps_entry), "0.5,1,2,4,8,12,24");
    gtk_widget_set_hexpand(ui->steps_entry, TRUE);
    gtk_box_pack_start(GTK_BOX(controls), gtk_label_new("Horas:"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(controls), ui->steps_entry, TRUE, TRUE, 0);
    g_signal_connect(button, "clicked", G_CALLBACK(on_generate_curve), ui);
    gtk_box_pack_start(GTK_BOX(controls), button, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), controls, FALSE, FALSE, 0);

    ui->curve_store = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING,
                                         G_TYPE_STRING);
    ui->curve_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(ui->curve_store));
    add_text_column(GTK_TREE_VIEW(ui->curve_view), "Hora", 0, FALSE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->curve_view), "Custo acumulado",
                    1, FALSE, NULL, NULL);
    add_text_column(GTK_TREE_VIEW(ui->curve_view), "Gatilho SLA",
                    2, FALSE, NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scrolled), ui->curve_view);
    gtk_box_pack_start(GTK_BOX(page), scrolled, TRUE, TRUE, 0);

    gtk_notebook_append_page(GTK_NOTEBOOK(ui->notebook), page,
                             gtk_label_new("Curva"));
}

static gboolean on_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
    (void)data;
    if (event->keyval == GDK_KEY_Escape) {
        gtk_widget_destroy(widget);
        return TRUE;
    }
    return FALSE;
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

    if (ui->items_store) {
        g_object_unref(ui->items_store);
    }
    if (ui->compare_store) {
        g_object_unref(ui->compare_store);
    }
    if (ui->curve_store) {
        g_object_unref(ui->curve_store);
    }
    gtk_main_quit();
}

int bia_ui_run(int argc, char **argv)
{
    bia_ui_t ui;

    memset(&ui, 0, sizeof(ui));
    gtk_init(&argc, &argv);

    ui.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(ui.window), "d_calc - BIA / SLE / ALE");
    gtk_window_set_default_size(GTK_WINDOW(ui.window), 1000, 640);
    g_signal_connect(ui.window, "destroy", G_CALLBACK(on_window_destroy), &ui);
    g_signal_connect(ui.window, "key-press-event", G_CALLBACK(on_key_press), NULL);

    ui.notebook = gtk_notebook_new();
    gtk_container_add(GTK_CONTAINER(ui.window), ui.notebook);

    build_scenario_tab(&ui);
    build_comparison_tab(&ui);
    build_curve_tab(&ui);

    gtk_widget_show_all(ui.window);
    gtk_main();
    return 0;
}
