#ifndef BIA_CURVE_CHART_H
#define BIA_CURVE_CHART_H

#include <stddef.h>
#include <gtk/gtk.h>

#include "bia_types.h"

typedef struct bia_curve_chart bia_curve_chart_t;

bia_curve_chart_t *bia_curve_chart_new(void);
GtkWidget *bia_curve_chart_widget(bia_curve_chart_t *chart);
void bia_curve_chart_set_data(bia_curve_chart_t *chart,
                              const bia_curve_point_t *points,
                              size_t count,
                              double sla_trigger_hours);
void bia_curve_chart_clear(bia_curve_chart_t *chart);
void bia_curve_chart_free(bia_curve_chart_t **chart);

#endif /* BIA_CURVE_CHART_H */
