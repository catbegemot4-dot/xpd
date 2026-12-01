// panel.c — панель задач XPd (стиль Luna)
#include <gtk/gtk.h>
#include <gtk-layer-shell/gtk-layer-shell.h>
#include <time.h>

static gboolean update_clock(gpointer data) {
  GtkLabel *l = GTK_LABEL(data);
  char buf[16];
  time_t t = time(NULL);
  struct tm tm; localtime_r(&t, &tm);
  strftime(buf, sizeof(buf), "%H:%M", &tm);
  gtk_label_set_text(l, buf);
  return G_SOURCE_CONTINUE;
}

static void on_start_clicked(GtkButton *b, gpointer data) {
  GtkWidget *menu = gtk_menu_new();
  const char *items[] = { "Программы", "Документы", "Настройка",
                          "Найти", "Справка", "Выполнить...", NULL };
  for (int i = 0; items[i]; i++) {
    GtkWidget *item = gtk_menu_item_new_with_label(items[i]);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
  }
  gtk_widget_show_all(menu);
  gtk_menu_popup_at_pointer(GTK_MENU(menu), NULL);
}

static void apply_css(void) {
  GtkCssProvider *p = gtk_css_provider_new();
  gtk_css_provider_load_from_data(p,
    ".xp-panel { background: linear-gradient(to bottom,"
    "    #245edb 0%, #3f8cf3 8%, #245edb 40%, #1941a5 88%, #1941a5 100%);"
    "  border-top: 1px solid #0f1089; }"
    ".xp-start { background: linear-gradient(to bottom, #7cbf5a, #3f8c37);"
    "  color: white; font-weight: bold; font-style: italic;"
    "  border-radius: 0 12px 12px 0; padding: 3px 16px 3px 8px;"
    "  text-shadow: 1px 1px 0 #1e4d1e; }"
    ".xp-start:hover { background: linear-gradient(to bottom, #9fd47e, #55a04a); }"
    ".xp-task { background: linear-gradient(to bottom, #4a83e8, #2d64c4);"
    "  color: white; border-radius: 3px; padding: 2px 10px;"
    "  font-size: 11px; }"
    ".xp-tray { background: rgba(255,255,255,0.12); color: white;"
    "  padding: 2px 8px; font-size: 11px; }"
    ".xp-clock { color: white; font-size: 11px; padding: 0 10px; }",
    -1, NULL);
  gtk_style_context_add_provider_for_screen(
      gdk_screen_get_default(), GTK_STYLE_PROVIDER(p),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

int main(int argc, char **argv) {
  gtk_init(&argc, &argv);
  apply_css();

  GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_layer_init_for_window(GTK_LAYER_SHELL(win));
  gtk_layer_set_layer(GTK_LAYER_SHELL(win), GTK_LAYER_SHELL_LAYER_TOP);
  gtk_layer_set_anchor(GTK_LAYER_SHELL(win), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
  gtk_layer_set_anchor(GTK_LAYER_SHELL(win), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
  gtk_layer_set_anchor(GTK_LAYER_SHELL(win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
  gtk_layer_set_exclusive_zone(GTK_LAYER_SHELL(win), 30);
  gtk_layer_set_namespace(GTK_LAYER_SHELL(win), "xpd-panel");

  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_style_context_add_class(gtk_widget_get_style_context(bar), "xp-panel");

  GtkWidget *start = gtk_button_new_with_label("пуск");
  gtk_style_context_add_class(gtk_widget_get_style_context(start), "xp-start");
  g_signal_connect(start, "clicked", G_CALLBACK(on_start_clicked), NULL);

  GtkWidget *tasks = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3); // кнопки задач

  GtkWidget *right = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *tray = gtk_label_new("🔔");
  gtk_style_context_add_class(gtk_widget_get_style_context(tray), "xp-tray");
  GtkWidget *clock = gtk_label_new("--:--");
  gtk_style_context_add_class(gtk_widget_get_style_context(clock), "xp-clock");

  gtk_box_pack_start(GTK_BOX(bar), start, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(bar), tasks, TRUE, TRUE, 4);
  gtk_box_pack_end(GTK_BOX(bar), right, FALSE, FALSE, 0);
  gtk_box_pack_end(GTK_BOX(right), clock, FALSE, FALSE, 0);
  gtk_box_pack_end(GTK_BOX(right), tray, FALSE, FALSE, 0);

  gtk_container_add(GTK_CONTAINER(win), bar);
  g_timeout_add_seconds(1, update_clock, clock);

  gtk_widget_show_all(win);
  gtk_main();
  return 0;
}
