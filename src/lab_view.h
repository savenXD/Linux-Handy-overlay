#ifndef LAB_VIEW_H
#define LAB_VIEW_H
#include <gtk/gtk.h>
GtkWidget *lab_view_get_widget(void);
void lab_view_open(void);
void lab_view_back(void);
void lab_view_clipboard_action(const char *command);
void lab_view_apply_theme(void);
#endif
