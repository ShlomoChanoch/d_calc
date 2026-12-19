#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bia_curve_chart.h"

struct bia_curve_chart {
    GtkWidget *area;
    bia_curve_point_t *points;
    size_t count;
    double sla_trigger_hours;
};

static void format_compact_currency(char *buf, size_t size, double value)
{
    double abs_v = fabs(value);

    if (abs_v >= 1e6) {
        (void)snprintf(buf, size, "R$ %.1fM", value / 1e6);
    } else if (abs_v >= 1e3) {
        (void)snprintf(buf, size, "R$ %.1fk", value / 1e3);
    } else {
        (void)snprintf(buf, size, "R$ %.0f", value);
    }
}

static void format_compact_hours(char *buf, size_t size, double hours)
{
    double rounded = floor(hours + 0.5);

    if (fabs(hours - rounded) < 1e-6) {
        (void)snprintf(buf, size, "%.0fh", hours);
    } else {
        (void)snprintf(buf, size, "%.1fh", hours);
    }
}

static void draw_pango_text(cairo_t *cr, GtkWidget *widget, const char *text,
                            double x, double y, double align_x, double align_y,
                            int bold, double scale)
{
    PangoLayout *layout = gtk_widget_create_pango_layout(widget, text);
    PangoAttrList *attrs = pango_attr_list_new();
    int tw = 0;
    int th = 0;

    pango_attr_list_insert(attrs, pango_attr_scale_new(scale));
    if (bold) {
        pango_attr_list_insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_SEMIBOLD));
    }
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);

    pango_layout_get_pixel_size(layout, &tw, &th);
    cairo_move_to(cr, x - align_x * (double)tw, y - align_y * (double)th);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static double nice_ceiling(double value)
{
    double exp_pow;
    double norm;
    double nice;

    if (value <= 0.0 || !isfinite(value)) {
        return 100.0;
    }
    exp_pow = pow(10.0, floor(log10(value)));
    norm = value / exp_pow;
    if (norm <= 1.0) {
        nice = 1.0;
    } else if (norm <= 2.0) {
        nice = 2.0;
    } else if (norm <= 5.0) {
        nice = 5.0;
    } else {
        nice = 10.0;
    }
    return nice * exp_pow;
}

static gboolean on_chart_draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    const bia_curve_chart_t *chart = (const bia_curve_chart_t *)data;
    GtkStyleContext *ctx = gtk_widget_get_style_context(widget);
    GdkRGBA fg;
    int width = gtk_widget_get_allocated_width(widget);
    int height = gtk_widget_get_allocated_height(widget);
    double pad_left = 78.0;
    double pad_right = 24.0;
    double pad_top = 36.0;
    double pad_bottom = 34.0;
    double plot_w = (double)width - pad_left - pad_right;
    double plot_h = (double)height - pad_top - pad_bottom;
    double min_x = 0.0;
    double max_x = 1.0;
    double max_y = 0.0;
    size_t i;

    gtk_render_background(ctx, cr, 0.0, 0.0, (double)width, (double)height);
    gtk_style_context_get_color(ctx, GTK_STATE_FLAG_NORMAL, &fg);

    if (plot_w < 40.0 || plot_h < 40.0) {
        return FALSE;
    }

    if (chart->count == 0 || !chart->points) {
        cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.6);
        draw_pango_text(cr, widget,
                        "Configure itens de impacto na aba Cenário para visualizar a curva.",
                        (double)width * 0.5, (double)height * 0.5,
                        0.5, 0.5, 0, 0.92);
        return FALSE;
    }

    min_x = chart->points[0].downtime_hours;
    max_x = chart->points[0].downtime_hours;
    for (i = 0; i < chart->count; ++i) {
        double h = chart->points[i].downtime_hours;
        double c = chart->points[i].accumulated_cost;
        if (h < min_x) {
            min_x = h;
        }
        if (h > max_x) {
            max_x = h;
        }
        if (c > max_y) {
            max_y = c;
        }
    }
    if (min_x > 0.0) {
        min_x = 0.0;
    }
    if (max_x <= min_x) {
        max_x = min_x + 1.0;
    }
    max_y = nice_ceiling(max_y * 1.12);

    /* Subtitulo discreto */
    cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.65);
    draw_pango_text(cr, widget,
                    "Custo acumulado da parada (RTO + SLA + Fixo · exclui RPO)",
                    pad_left, 14.0, 0.0, 0.5, 0, 0.85);

    /* Grade horizontal e eixo Y */
    for (i = 0; i <= 4; ++i) {
        double frac = (double)i / 4.0;
        double val = max_y * (1.0 - frac);
        double y = pad_top + frac * plot_h;
        char label[32];

        cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue,
                              i == 4 ? 0.28 : 0.12);
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, pad_left, floor(y) + 0.5);
        cairo_line_to(cr, pad_left + plot_w, floor(y) + 0.5);
        cairo_stroke(cr);

        format_compact_currency(label, sizeof(label), val);
        cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.72);
        draw_pango_text(cr, widget, label, pad_left - 8.0, y,
                        1.0, 0.5, 0, 0.82);
    }

    /* Linha vertical do Gatilho de SLA */
    if (chart->sla_trigger_hours >= min_x && chart->sla_trigger_hours <= max_x) {
        double sx = pad_left +
                    ((chart->sla_trigger_hours - min_x) / (max_x - min_x)) * plot_w;
        const double dashes[2] = {5.0, 4.0};
        char sla_label[40];
        char hbuf[16];

        cairo_save(cr);
        cairo_set_source_rgba(cr, 0.85, 0.37, 0.08, 0.85);
        cairo_set_line_width(cr, 1.5);
        cairo_set_dash(cr, dashes, 2, 0.0);
        cairo_move_to(cr, sx, pad_top);
        cairo_line_to(cr, sx, pad_top + plot_h);
        cairo_stroke(cr);
        cairo_restore(cr);

        format_compact_hours(hbuf, sizeof(hbuf), chart->sla_trigger_hours);
        (void)snprintf(sla_label, sizeof(sla_label), "SLA (%s)", hbuf);
        cairo_set_source_rgba(cr, 0.85, 0.37, 0.08, 0.95);
        draw_pango_text(cr, widget, sla_label,
                        sx + (sx > pad_left + plot_w * 0.78 ? -6.0 : 6.0),
                        pad_top + 6.0,
                        sx > pad_left + plot_w * 0.78 ? 1.0 : 0.0,
                        0.0, 1, 0.80);
    }

    /* Area preenchida sob a curva */
    if (chart->count >= 2) {
        cairo_new_path(cr);
        for (i = 0; i < chart->count; ++i) {
            double px = pad_left +
                        ((chart->points[i].downtime_hours - min_x) / (max_x - min_x)) * plot_w;
            double py = pad_top +
                        (1.0 - (chart->points[i].accumulated_cost / max_y)) * plot_h;
            if (i == 0) {
                cairo_move_to(cr, px, pad_top + plot_h);
                cairo_line_to(cr, px, py);
            } else {
                cairo_line_to(cr, px, py);
            }
        }
        {
            double last_x = pad_left +
                            ((chart->points[chart->count - 1u].downtime_hours - min_x) /
                             (max_x - min_x)) * plot_w;
            cairo_line_to(cr, last_x, pad_top + plot_h);
        }
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 0.15, 0.45, 0.85, 0.14);
        cairo_fill(cr);

        /* Linha principal */
        cairo_new_path(cr);
        for (i = 0; i < chart->count; ++i) {
            double px = pad_left +
                        ((chart->points[i].downtime_hours - min_x) / (max_x - min_x)) * plot_w;
            double py = pad_top +
                        (1.0 - (chart->points[i].accumulated_cost / max_y)) * plot_h;
            if (i == 0) {
                cairo_move_to(cr, px, py);
            } else {
                cairo_line_to(cr, px, py);
            }
        }
        cairo_set_source_rgba(cr, 0.15, 0.45, 0.85, 0.95);
        cairo_set_line_width(cr, 2.2);
        cairo_stroke(cr);
    }

    /* Pontos e rotulos do eixo X */
    {
        double last_label_x = -1000.0;

        for (i = 0; i < chart->count; ++i) {
            double px = pad_left +
                        ((chart->points[i].downtime_hours - min_x) / (max_x - min_x)) * plot_w;
            double py = pad_top +
                        (1.0 - (chart->points[i].accumulated_cost / max_y)) * plot_h;
            char hbuf[16];

            if (chart->points[i].sla_triggered) {
                cairo_set_source_rgba(cr, 0.85, 0.37, 0.08, 1.0);
            } else {
                cairo_set_source_rgba(cr, 0.15, 0.45, 0.85, 1.0);
            }
            cairo_arc(cr, px, py, 3.8, 0.0, 2.0 * 3.14159265358979323846);
            cairo_fill(cr);

            if (px - last_label_x >= 38.0 || i + 1u == chart->count) {
                format_compact_hours(hbuf, sizeof(hbuf), chart->points[i].downtime_hours);
                cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.72);
                draw_pango_text(cr, widget, hbuf, px, pad_top + plot_h + 14.0,
                                0.5, 0.5, 0, 0.82);
                last_label_x = px;
            }
        }
    }

    return FALSE;
}

bia_curve_chart_t *bia_curve_chart_new(void)
{
    bia_curve_chart_t *chart = calloc(1, sizeof(*chart));

    if (!chart) {
        return NULL;
    }
    chart->area = gtk_drawing_area_new();
    gtk_widget_set_size_request(chart->area, 420, 230);
    gtk_widget_set_hexpand(chart->area, TRUE);
    gtk_widget_set_vexpand(chart->area, FALSE);
    g_signal_connect(chart->area, "draw", G_CALLBACK(on_chart_draw), chart);
    return chart;
}

GtkWidget *bia_curve_chart_widget(bia_curve_chart_t *chart)
{
    return chart ? chart->area : NULL;
}

void bia_curve_chart_set_data(bia_curve_chart_t *chart,
                              const bia_curve_point_t *points,
                              size_t count,
                              double sla_trigger_hours)
{
    bia_curve_point_t *copy = NULL;

    if (!chart) {
        return;
    }
    if (count > 0 && points) {
        copy = malloc(count * sizeof(*copy));
        if (!copy) {
            return;
        }
        memcpy(copy, points, count * sizeof(*copy));
    }
    free(chart->points);
    chart->points = copy;
    chart->count = copy ? count : 0u;
    chart->sla_trigger_hours = sla_trigger_hours;
    if (chart->area) {
        gtk_widget_queue_draw(chart->area);
    }
}

void bia_curve_chart_clear(bia_curve_chart_t *chart)
{
    if (!chart) {
        return;
    }
    free(chart->points);
    chart->points = NULL;
    chart->count = 0u;
    if (chart->area) {
        gtk_widget_queue_draw(chart->area);
    }
}

void bia_curve_chart_free(bia_curve_chart_t **chart)
{
    if (!chart || !*chart) {
        return;
    }
    free((*chart)->points);
    free(*chart);
    *chart = NULL;
}
