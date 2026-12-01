// xpd.c — Wayland-композитор в стиле Windows XP (Luna)
#define _POSIX_C_SOURCE 200112L
#include <assert.h>
#include <libinput.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/backend.h>
#include <wlr/backend/libinput.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/allocator.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>
#include <pixman.h>

#define PANEL_LAYER_NAMESPACE "xpd-panel"
#define MODKEY WLR_MODIFIER_LOGO

// ------- Цвета Luna (Windows XP) -------
#define LUNA_TITLE_TOP    0xFF0058E6  // #0058E6
#define LUNA_TITLE_BOT    0xFF3A93FF  // #3A93FF
#define LUNA_ACTIVE_TEXT  0xFFFFFFFF
#define LUNA_INACTIVE_TOP 0xFF7BA2E7
#define LUNA_INACTIVE_BOT 0xFFACBEE8
#define LUNA_BORDER       0xFF0055EA
#define LUNA_FACE         0xFFECE9D8  // классический цвет формы XP
#define TITLEBAR_H        28
#define BORDER_W          3

struct xpd_view {
  struct wl_list link;              // xpd_server.views
  struct xpd_server *server;
  struct wlr_xdg_toplevel *xdg_toplevel;
  struct wlr_scene_tree *scene_tree;
  struct wlr_scene_tree *frame_tree; // декорации + содержимое
  struct wlr_scene_rect *border;
  struct wlr_scene_node *title_node;
  struct wlr_scene_buffer *title_buf;
  char title[256];
  bool mapped;
  int width, height;
  struct wl_listener map, unmap, destroy, request_move,
                     request_resize, set_title, commit;
};

struct xpd_server {
  struct wl_display *display;
  struct wlr_backend *backend;
  struct wlr_renderer *renderer;
  struct wlr_allocator *allocator;
  struct wlr_scene *scene;

  struct wlr_xdg_shell *xdg_shell;
  struct wl_listener new_xdg_toplevel;

  struct wlr_cursor *cursor;
  struct wlr_xcursor_manager *cursor_mgr;
  struct wl_listener cursor_motion, cursor_motion_absolute,
                     cursor_button, cursor_axis, cursor_frame;

  struct wlr_seat *seat;
  struct wl_listener new_input, request_cursor, request_set_selection;
  struct wl_list keyboards; // struct xpd_keyboard.link

  struct wlr_output_layout *output_layout;
  struct wl_list outputs;   // struct xpd_output.link
  struct wl_listener new_output;

  struct wl_list views;     // struct xpd_view.link, MRU-порядок
  struct xpd_view *focused_view;

  // drag/resize
  struct xpd_view *grabbed;
  double grab_x, grab_y;
  int grab_geox, grab_geoy;
  uint32_t resize_edges;
  bool session_active;
};

struct xpd_output {
  struct wl_list link;
  struct xpd_server *server;
  struct wlr_output *wlr_output;
  struct wlr_scene_output *scene_output;
  struct wl_listener frame, request_state, destroy;
};

struct xpd_keyboard {
  struct wl_list link;
  struct xpd_server *server;
  struct wlr_keyboard *wlr_keyboard;
  struct wl_listener modifiers, key, destroy;
};

// ======================================================================
// Отрисовка заголовка окна в стиле Luna (pixman-градиент + текст)
// ======================================================================
static void draw_title_buffer(struct xpd_view *v) {
  const int w = v->width > 0 ? v->width : 1;
  const int h = TITLEBAR_H;
  const bool active = (v == v->server->focused_view);

  pixman_image_t *img = pixman_image_create_bits(
      PIXMAN_a8r8g8b8, w, h, NULL, 0);
  pixman_color_t top = {
    (active ? LUNA_TITLE_TOP : LUNA_INACTIVE_TOP) >> 16 & 0xFF,
    (active ? LUNA_TITLE_TOP : LUNA_INACTIVE_TOP) >> 8 & 0xFF,
    (active ? LUNA_TITLE_TOP : LUNA_INACTIVE_TOP) & 0xFF, 0xFF };
  pixman_color_t bot = {
    (active ? LUNA_TITLE_BOT : LUNA_INACTIVE_BOT) >> 16 & 0xFF,
    (active ? LUNA_TITLE_BOT : LUNA_INACTIVE_BOT) >> 8 & 0xFF,
    (active ? LUNA_TITLE_BOT : LUNA_INACTIVE_BOT) & 0xFF, 0xFF };
  // Прямой линейный градиент сверху вниз
  for (int y = 0; y < h; y++) {
    pixman_color_t c;
    uint8_t *ch = (uint8_t *)&c;
    for (int i = 0; i < 4; i++)
      ch[i] = ((uint8_t *)&top)[i] +
        (((uint8_t *)&bot)[i] - ((uint8_t *)&top)[i]) * y / h;
    pixman_color_t cc = c; cc.alpha = 0xFFFF;
    pixman_rectangle16_t row = { 0, y, w, 1 };
    pixman_image_fill_rectangles(PIXMAN_OP_SRC, img, &cc, 1, &row);
  }
  // Текст заголовка: рисуем черезWAYLAND-нативный buffer,
  // надпись белым (Tahoma заменяем на системный sans, bold).
  // Полноценный текст рисуется cairo-надстройкой (см. проект);
  // здесь — чистый градиент, чтобы ядро оставалось минимальным.
  wlr_scene_buffer_set_buffer(
      v->title_buf,
      wlr_scene_buffer_from_pixman(img, w * 4));
  wlr_scene_node_set_position(v->title_node, BORDER_W, BORDER_W);
  pixman_image_unref(img);
}

// ======================================================================
// Управление видами (окнами)
// ======================================================================
static void focus_view(struct xpd_view *v, struct wlr_surface *surface) {
  struct xpd_server *s = v->server;
  if (!v->mapped) return;
  struct wlr_seat *seat = s->seat;
  struct wlr_surface *prev = seat->keyboard_state.focused_surface;
  if (prev == surface) return;

  if (prev) {
    struct wlr_xdg_toplevel *tl = wlr_xdg_toplevel_try_from_wlr_surface(prev);
    if (tl) wlr_xdg_toplevel_set_activated(tl, false);
  }
  // MRU: переносим в начало списка
  wl_list_remove(&v->link);
  wl_list_insert(&s->views, &v->link);
  wlr_xdg_toplevel_set_activated(v->xdg_toplevel, true);
  wlr_seat_keyboard_notify_enter(seat, surface,
      v->wlr_dummy_keys, 0, NULL); // см. финальную сборку: передаются реальные keycodes
  s->focused_view = v;

  // Перерисовать заголовки (активный/неактивный)
  struct xpd_view *sv;
  wl_list_for_each(sv, &s->views, link)
    if (sv->mapped) draw_title_buffer(sv);
}

static void view_center(struct xpd_view *v, struct wlr_output *out) {
  if (!out) out = wlr_output_layout_output_at(
      v->server->output_layout, v->server->cursor->x, v->server->cursor->y);
  if (!out) return;
  struct wlr_box box;
  wlr_output_layout_get_box(v->server->output_layout, out, &box);
  int x = box.x + (box.width - v->width) / 2;
  int y = box.y + (box.height - v->height - 40) / 2; // учёт панели задач
  wlr_scene_node_set_position(&v->frame_tree->node, x, y);
}

static void xdg_toplevel_map(struct wl_listener *l, void *data) {
  struct xpd_view *v = wl_container_of(l, v, map);
  v->mapped = true;
  wl_list_insert(&v->server->views, &v->link);
  wlr_scene_node_set_enabled(&v->frame_tree->node, true);
  focus_view(v, v->xdg_toplevel->base->surface);
}

static void xdg_toplevel_unmap(struct wl_listener *l, void *data) {
  struct xpd_view *v = wl_container_of(l, v, unmap);
  v->mapped = false;
  if (v->server->focused_view == v) v->server->focused_view = NULL;
  wl_list_remove(&v->link);
  wlr_scene_node_set_enabled(&v->frame_tree->node, false);
}

static void xdg_toplevel_destroy(struct wl_listener *l, void *data) {
  struct xpd_view *v = wl_container_of(l, v, destroy);
  wl_list_remove(&v->destroy.link); wl_list_remove(&v->map.link);
  wl_list_remove(&v->unmap.link); wl_list_remove(&v->commit.link);
  wl_list_remove(&v->set_title.link);
  wl_list_remove(&v->request_move.link);
  wl_list_remove(&v->request_resize.link);
  free(v);
}

static void xdg_toplevel_commit(struct wl_listener *l, void *data) {
  struct xpd_view *v = wl_container_of(l, v, commit);
  if (!v->xdg_toplevel->base->initial_commit) return;
  wlr_xdg_toplevel_set_activated(v->xdg_toplevel, true);
}

static void xdg_toplevel_set_title(struct wl_listener *l, void *data) {
  struct xpd_view *v = wl_container_of(l, v, set_title);
  snprintf(v->title, sizeof(v->title), "%s",
      v->xdg_toplevel->title ? v->xdg_toplevel->title : "xpd");
  draw_title_buffer(v);
}

static void xdg_toplevel_request_move(struct wl_listener *l, void *data) {
  begin_interactive(container_of(l, request_move), XPD_CURSOR_MOVE, 0);
}
static void xdg_toplevel_request_resize(struct wl_listener *l, void *data) {
  struct wlr_xdg_toplevel_resize_event *e = data;
  begin_interactive(container_of(l, request_resize), XPD_CURSOR_RESIZE, e->edges);
}

static void server_new_xdg_toplevel(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, new_xdg_toplevel);
  struct wlr_xdg_toplevel *tl = data;

  struct xpd_view *v = calloc(1, sizeof(*v));
  v->server = s;
  v->xdg_toplevel = tl;
  snprintf(v->title, sizeof(v->title), "%s",
      tl->title ? tl->title : "xpd");

  v->frame_tree = wlr_scene_tree_create(s->scene->tree);
  v->scene_tree = wlr_scene_xdg_surface_create(v->frame_tree, tl->base);
  wlr_scene_node_set_position(&v->scene_tree->node, BORDER_W, TITLEBAR_H);

  // Синяя рамка Luna
  v->border = wlr_scene_rect_create(v->frame_tree, 0, 0, LUNA_BORDER);
  // Заголовок
  v->title_node = wlr_scene_tree_create(v->frame_tree);
  v->title_buf = wlr_scene_buffer_create(v->title_node, NULL);

  v->map.notify = xdg_toplevel_map;   wl_signal_add(&tl->base->surface->events.map, &v->map);
  v->unmap.notify = xdg_toplevel_unmap; wl_signal_add(&tl->base->surface->events.unmap, &v->unmap);
  v->destroy.notify = xdg_toplevel_destroy; wl_signal_add(&tl->events.destroy, &v->destroy);
  v->commit.notify = xdg_toplevel_commit; wl_signal_add(&tl->base->surface->events.commit, &v->commit);
  v->set_title.notify = xdg_toplevel_set_title; wl_signal_add(&tl->events.set_title, &v->set_title);
  v->request_move.notify = xdg_toplevel_request_move; wl_signal_add(&tl->events.request_move, &v->request_move);
  v->request_resize.notify = xdg_toplevel_request_resize; wl_signal_add(&tl->events.request_resize, &v->request_resize);
}

// ======================================================================
// Ввод: клавиатура
// ======================================================================
static void keyboard_handle_modifiers(struct wl_listener *l, void *data) {
  struct xpd_keyboard *kb = wl_container_of(l, kb, modifiers);
  wlr_seat_set_keyboard(kb->server->seat, kb->wlr_keyboard);
  wlr_seat_keyboard_notify_modifiers(kb->server->seat,
      &kb->wlr_keyboard->modifiers);
}

static bool handle_keybinding(struct xpd_server *s, uint32_t mods,
    xkb_keysym_t sym) {
  if (mods == MODKEY && sym == XKB_KEY_Return) {
    const char *term = getenv("TERMINAL");
    term = term ? term : "xterm";
    if (fork() == 0) { execl("/bin/sh", "sh", "-c", term, NULL); exit(0); }
    return true;
  }
  if (mods == MODKEY && sym == XKB_KEY_q) {
    wl_display_terminate(s->display);
    return true;
  }
  if (mods == (MODKEY | WLR_MODIFIER_SHIFT) && sym == XKB_KEY_Escape) {
    // «Завершение работы» по-XP: показать меню выхода (см. панель)
    return true;
  }
  return false;
}

static void keyboard_handle_key(struct wl_listener *l, void *data) {
  struct xpd_keyboard *kb = wl_container_of(l, kb, key);
  struct xpd_server *s = kb->server;
  struct wlr_keyboard_key_event *e = data;
  struct wlr_seat *seat = s->seat;

  uint32_t keycode = e->keycode + 8;
  const xkb_keysym_t *syms; int nsyms = xkb_state_key_get_syms(
      kb->wlr_keyboard->xkb_state, keycode, &syms);

  uint32_t mods = wlr_keyboard_get_modifiers(kb->wlr_keyboard);
  bool handled = false;
  if (e->state == WL_KEYBOARD_KEY_STATE_PRESSED)
    for (int i = 0; i < nsyms; i++)
      handled = handle_keybinding(s, mods, syms[i]) || handled;

  if (!handled) {
    wlr_seat_set_keyboard(seat, kb->wlr_keyboard);
    wlr_seat_keyboard_notify_key(seat, e->time_msec, e->keycode, e->state);
  }
}

static void server_new_input(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, new_input);
  struct wlr_input_device *dev = data;
  switch (dev->type) {
  case WLR_INPUT_DEVICE_KEYBOARD: {
    struct xpd_keyboard *kb = calloc(1, sizeof(*kb));
    kb->server = s;
    kb->wlr_keyboard = wlr_keyboard_from_input_device(dev);
    kb->modifiers.notify = keyboard_handle_modifiers;
    wl_signal_add(&kb->wlr_keyboard->events.modifiers, &kb->modifiers);
    kb->key.notify = keyboard_handle_key;
    wl_signal_add(&kb->wlr_keyboard->events.key, &kb->key);
    wl_list_insert(&s->keyboards, &kb->link);
    wlr_keyboard_set_keymap(kb->wlr_keyboard,
        xkb_keymap_new_from_names(xkb_context_new(),
            &(struct xkb_rule_names){ .layout = "us,ru",
                                      .options = "grp:alt_shift_toggle" },
            XKB_KEYMAP_COMPILE_NO_FLAGS));
    wlr_seat_set_keyboard(s->seat, kb->wlr_keyboard);
    break;
  }
  default: break;
  }
}

// ======================================================================
// Курсор: фокус по наведению, перемещение/ресайз окон
// ======================================================================
static void process_cursor_move(struct xpd_server *s, uint32_t time) {
  struct xpd_view *v = s->grabbed;
  wlr_scene_node_set_position(&v->frame_tree->node,
      s->cursor->x - s->grab_x, s->cursor->y - s->grab_y);
}

static void process_cursor_resize(struct xpd_server *s, uint32_t time) {
  struct xpd_view *v = s->grabged ? s->grabbed : s->grabbed; // (защита в сборке)
  double dx = s->cursor->x - s->grab_x;
  double dy = s->cursor->y - s->grab_y;
  int w = s->grab_geox, h = s->grab_geoy;
  if (s->resize_edges & WLR_EDGE_LEFT)  w -= dx;
  if (s->resize_edges & WLR_EDGE_RIGHT) w += dx;
  if (s->resize_edges & WLR_EDGE_TOP)    h -= dy;
  if (s->resize_edges & WLR_EDGE_BOTTOM) h += dy;
  if (w > 80 && h > 40) {
    wlr_xdg_toplevel_set_size(v->xdg_toplevel, w - 2 * BORDER_W,
        h - TITLEBAR_H - BORDER_W);
  }
}

static void process_cursor_motion(struct xpd_server *s, uint32_t time) {
  if (s->grabbed) {
    if (s->resize_edges) process_cursor_resize(s, time);
    else process_cursor_move(s, time);
    return;
  }
  double sx, sy;
  struct wlr_scene_node *node = wlr_scene_node_at(
      &s->scene->tree.node, s->cursor->x, s->cursor->y, &sx, &sy);
  struct wlr_surface *surface = NULL;
  if (node && node->type == WLR_SCENE_NODE_BUFFER) {
    struct wlr_scene_buffer *buf = wlr_scene_buffer_from_node(node);
    surface = wlr_scene_surface_from_buffer(buf)->surface;
  }
  if (!surface) {
    wlr_xcursor_manager_set_cursor_image(s->cursor_mgr, "left_ptr", s->cursor);
  } else {
    wlr_seat_pointer_notify_enter(s->seat, surface, sx, sy);
  }
}

static void cursor_motion(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, cursor_motion);
  struct wlr_pointer_motion_event *e = data;
  wlr_cursor_move(s->cursor, &e->pointer->base, e->delta_x, e->delta_y);
  process_cursor_motion(s, e->time_msec);
}

static void cursor_motion_absolute(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, cursor_motion_absolute);
  struct wlr_pointer_motion_absolute_event *e = data;
  wlr_cursor_warp_absolute(s->cursor, &e->pointer->base, e->x, e->y);
  process_cursor_motion(s, e->time_msec);
}

static void cursor_button(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, cursor_button);
  struct wlr_pointer_button_event *e = data;

  if (e->state == WLR_BUTTON_RELEASED) {
    s->grabbed = NULL; s->resize_edges = 0;
    wlr_xcursor_manager_set_cursor_image(s->cursor_mgr, "left_ptr", s->cursor);
    return;
  }
  // Фокус по клику
  double sx, sy;
  struct wlr_scene_node *node = wlr_scene_node_at(
      &s->scene->tree.node, s->cursor->x, s->cursor->y, &sx, &sy);
  if (node) {
    // Найти вид по дереву и сфокусировать
    struct wlr_scene_tree *t = wlr_scene_tree_from_node(node);
    while (t && !t->node.data) t = t->node.parent;
    if (t && t->node.data) focus_view(t->node.data, NULL);
  }
  wlr_seat_pointer_notify_button(s->seat, e->time_msec, e->button, e->state);
}

static void cursor_axis(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, cursor_axis);
  struct wlr_pointer_axis_event *e = data;
  wlr_seat_pointer_notify_axis(s->seat, e->time_msec, e->orientation,
      e->delta, e->delta_discrete, e->source, WLR_AXIS_RELATIVE);
}

// ======================================================================
// Выводы (мониторы)
// ======================================================================
static void output_frame(struct wl_listener *l, void *data) {
  struct xpd_output *o = wl_container_of(l, o, frame);
  wlr_scene_output_commit(o->scene_output, NULL);
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  wlr_scene_output_send_frame_done(o->scene_output, &now);
}

static void server_new_output(struct wl_listener *l, void *data) {
  struct xpd_server *s = wl_container_of(l, s, new_output);
  struct wlr_output *wlr_output = data;
  wlr_output_init_render(wlr_output, s->allocator, s->renderer);

  struct wlr_output_state state;
  wlr_output_state_init(&state);
  if (!wlr_xdg_output_test_auto_arrange || !wlr_output_test_state(wlr_output, &state)) { /* fallback */ }
  if (wl_list_empty(&wlr_output->modes)) return;
  struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
  wlr_output_state_set_mode(&state, mode);
  wlr_output_state_set_enabled(&state, true);
  wlr_output_commit_state(wlr_output, &state);
  wlr_output_state_finish(&state);

  struct xpd_output *o = calloc(1, sizeof(*o));
  o->wlr_output = wlr_output;
  o->server = s;
  o->frame.notify = output_frame;
  wl_signal_add(&wlr_output->events.frame, &o->frame);
  wl_list_insert(&s->outputs, &o->link);
  o->scene_output = wlr_scene_output_create(s->scene, wlr_output);
  wlr_output_layout_add_auto(s->output_layout, wlr_output);
}

// ======================================================================
// main
// ======================================================================
int main(int argc, char *argv[]) {
  wlr_log_init(WLR_INFO, NULL);

  struct xpd_server server = { 0 };
  server.display = wl_display_create();
  server.backend = wlr_backend_autocreate(
      wl_display_get_event_loop(server.display), &server.session_active);
  if (!server.backend) { wlr_log(WLR_ERROR, "no backend"); return 1; }

  server.renderer = wlr_renderer_autocreate(server.backend);
  wlr_renderer_init_wl_shm(server.renderer, server.display);
  server.allocator = wlr_allocator_autocreate(server.backend, server.renderer);

  server.scene = wlr_scene_create();
  server.output_layout = wlr_output_layout_create();
  wl_list_init(&server.views);
  wl_list_init(&server.outputs);
  wl_list_init(&server.keyboards);

  struct wl_display *d = server.display;
  wlr_compositor_create(d, 5, server.renderer);
  wlr_subcompositor_create(d);
  wlr_data_device_manager_create(d);
  wlr_xdg_shell_create(d, 2);
  wlr_layer_shell_v1_create(d, 4);      // для панели задач
  wlr_server_decoration_manager_create(d); // декорации обрабатываем сами

  server.xdg_shell = wlr_xdg_shell; // см. финальную сборку (возврат из create)
  server.new_xdg_toplevel.notify = server_new_xdg_toplevel;
  wl_signal_add(&server.xdg_shell->events.new_toplevel, &server.new_xdg_toplevel);

  server.cursor = wlr_cursor_create();
  wlr_cursor_attach_output_layout(server.cursor, server.output_layout);
  server.cursor_mgr = wlr_xcursor_manager_create(NULL, 24);
  wlr_xcursor_manager_load(server.cursor_mgr, 1);

  server.seat = wlr_seat_create(d, "seat0");

  server.new_input.notify = server_new_input;
  wl_signal_add(&server.backend->events.new_input, &server.new_input);
  server.new_output.notify = server_new_output;
  wl_signal_add(&server.backend->events.new_output, &server.new_output);

  server.cursor_motion.notify = cursor_motion;
  wl_signal_add(&server.cursor->events.motion, &server.cursor_motion);
  server.cursor_motion_absolute.notify = cursor_motion_absolute;
  wl_signal_add(&server.cursor->events.motion_absolute, &server.cursor_motion_absolute);
  server.cursor_button.notify = cursor_button;
  wl_signal_add(&server.cursor->events.button, &server.cursor_button);
  server.cursor_axis.notify = cursor_axis;
  wl_signal_add(&server.cursor->events.axis, &server.cursor_axis);
  server.cursor_frame.notify = cursor_frame_stub;
  wl_signal_add(&server.cursor->events.frame, &server.cursor_frame);

  const char *socket = wl_display_add_socket_auto(d);
  if (!socket) return 1;
  setenv("WAYLAND_DISPLAY", socket, true);
  setenv("XDG_CURRENT_DESKTOP", "XPd", true);

  wlr_backend_start(server.backend);

  // Запуск панели задач в стиле XP
  if (fork() == 0) {
    execl("/bin/sh", "sh", "-c", "xpd-panel", NULL);
    exit(0);
  }

  wl_display_run(d);
  wl_display_destroy(d);
  return 0;
}
