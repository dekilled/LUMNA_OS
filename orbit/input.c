#include "orbit.h"

#include <time.h>
#include <wlr/backend.h>

#include <linux/input-event-codes.h>
#include <stdlib.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_switch.h>
#include <wlr/util/log.h>

/*
 * Gestos da borda do telemóvel, com o rato ou com o dedo: começam numa faixa de 28 px da
 * borda. Da esquerda para a direita recua um espaço, da direita para a esquerda avança, e de
 * baixo para cima liga ou desliga o par. O gesto não chega à aplicação.
 */
#define ORBIT_EDGE 28
#define ORBIT_GESTURE_DIST 72

bool orbit_gesture_begin(struct orbit_server *server, double lx, double ly) {
	if (server->session_locked) {
		return false;
	}
	struct orbit_output *phone = output_at(server, lx, ly);
	if (!phone || !output_is_phone(phone->wlr)) {
		return false;
	}
	if (orbit_layer_is_keyboard_at(server, lx, ly)) {
		return false; /* o teclado na tela fica por cima dos gestos: a primeira coluna e a linha de baixo são teclas */
	}
	struct wlr_box box;
	wlr_output_layout_get_box(server->layout, phone->wlr, &box);
	double x = lx - box.x;
	double y = ly - box.y;
	int edge = 0;
	if (x >= 0 && x < ORBIT_EDGE) {
		edge = 1;
	} else if (box.width > ORBIT_EDGE && x > box.width - ORBIT_EDGE) {
		edge = 2;
	} else if (box.height > ORBIT_EDGE && y > box.height - ORBIT_EDGE) {
		edge = 3;
	}
	if (!edge) {
		return false;
	}
	server->gesture = edge;
	server->gesture_done = false;
	server->gesture_x = lx;
	server->gesture_y = ly;
	server->gesture_output = phone;
	return true;
}

void orbit_gesture_motion(struct orbit_server *server, double lx, double ly) {
	struct orbit_output *output = server->gesture_output;
	if (!output || server->gesture_done) {
		return;
	}
	double dx = lx - server->gesture_x;
	double dy = ly - server->gesture_y;
	if (server->gesture == 1 && dx > ORBIT_GESTURE_DIST) {
		server->gesture_done = true;
		if (output->tag > 0) {
			output->tag -= 1;
			orbit_arrange(server);
			focus_top(server, output);
		}
	} else if (server->gesture == 2 && dx < -ORBIT_GESTURE_DIST) {
		server->gesture_done = true;
		if (output->tag + 1 < ORBIT_TAGS) {
			output->tag += 1;
			orbit_arrange(server);
			focus_top(server, output);
		}
	} else if (server->gesture == 3 && dy < -ORBIT_GESTURE_DIST) {
		server->gesture_done = true;
		server->phone_split = !server->phone_split;
		server->split_top = NULL;
		server->split_bottom = NULL;
		orbit_arrange(server);
	}
}

void orbit_gesture_end(struct orbit_server *server) {
	server->gesture = 0;
	server->gesture_output = NULL;
}

/* a superfície sob o cursor é um menu/lista (popup) da janela: ele vale mais que a borda de mudar o tamanho, mesmo fora da janela */
static bool surface_is_popup(struct wlr_surface *surface) {
	struct wlr_surface *root = surface ? wlr_surface_get_root_surface(surface) : NULL;
	return root && wlr_xdg_popup_try_from_wlr_surface(root) != NULL;
}

static void process_cursor_motion(struct orbit_server *server, uint32_t time) {
	orbit_idle_activity(server); /* mexer o rato conta mesmo fora das janelas */
	orbit_dnd_move(server); /* o ícone de um arraste anda com o ponteiro */
	orbit_deco_pending_motion(server);
	if (server->cursor_mode == ORBIT_CURSOR_GESTURE) {
		orbit_gesture_motion(server, server->cursor->x, server->cursor->y);
		return;
	}
	if (server->cursor_mode == ORBIT_CURSOR_MOVE && server->grabbed && server->grabbed->mapped) {
		orbit_move_motion(server);
		return;
	}
	if (server->cursor_mode == ORBIT_CURSOR_RESIZE && server->grabbed && server->grabbed->mapped) {
		orbit_resize_motion(server);
		return;
	}
	/* com um botão apertado o foco fica na superfície que o recebeu até soltar (o grab implícito do Wayland): quem arrasta um ícone, uma
	 * barra de rolagem ou uma seleção para fora do app ainda vê o movimento e, principalmente, o soltar. Um arraste de verdade (wl_data_device)
	 * tem o grab dele. */
	struct wlr_seat *seat = server->seat;
	if (seat->pointer_state.button_count > 0 && seat->pointer_state.focused_surface && seat->pointer_state.focused_surface == server->ptr_surface &&
			seat->pointer_state.grab == seat->pointer_state.default_grab && !seat->drag) {
		wlr_seat_pointer_notify_motion(seat, time, server->cursor->x - server->ptr_ox, server->cursor->y - server->ptr_oy);
		return;
	}
	double sx, sy;
	struct wlr_surface *surface = NULL;
	struct orbit_view *under = view_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
	if (!surface) {
		/* a barra de título que o Orbit desenha: o botão sob o cursor acende, e nas bordas dela a seta de mudar o tamanho */
		enum orbit_deco_zone zone;
		struct orbit_view *bar = orbit_deco_at(server, server->cursor->x, server->cursor->y, &zone);
		orbit_deco_hover(server, bar, zone);
		const char *cursor = "left_ptr";
		if (bar && zone == ORBIT_DECO_BAR) {
			uint32_t edges = orbit_float_edges_at(bar, server->cursor->x, server->cursor->y);
			if (edges) {
				cursor = orbit_edges_cursor(edges);
			}
		}
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, cursor);
		wlr_seat_pointer_clear_focus(server->seat);
		return;
	}
	orbit_deco_hover(server, NULL, ORBIT_DECO_NONE);
	uint32_t edges = surface_is_popup(surface) ? 0 : orbit_float_edges_at(under, server->cursor->x, server->cursor->y);
	if (edges) {
		/* na borda de uma janela livre: a seta de mudar o tamanho (a janela não vê o cursor aqui) */
		wlr_seat_pointer_clear_focus(server->seat);
		wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, orbit_edges_cursor(edges));
		return;
	}
	server->ptr_surface = surface;
	server->ptr_ox = server->cursor->x - sx;
	server->ptr_oy = server->cursor->y - sy;
	wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
	wlr_seat_pointer_notify_motion(server->seat, time, sx, sy);
}

/* o que está debaixo do cursor mudou sem o cursor mexer (uma superfície de bloqueio apareceu ou sumiu): refaz o foco do ponteiro */
void orbit_cursor_refocus(struct orbit_server *server) {
	if (server->cursor_mode != ORBIT_CURSOR_PASSTHROUGH) {
		return;
	}
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	process_cursor_motion(server, (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000));
}

static void on_cursor_motion(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, cursor_motion);
	struct wlr_pointer_motion_event *event = data;
	/* aninhado: o mouse está mapeado para a saída da janela de fora onde ele está (no movimento absoluto, abaixo), e esse mapeamento também
	 * segurava o movimento relativo dentro dela: durante um arrasto o relativo puxava o cursor de volta para a borda do monitor, em cabo
	 * de guerra com o absoluto. Sem dispositivo, o movimento vale no layout todo. */
	struct wlr_input_device *dev = event->pointer->output_name ? NULL : &event->pointer->base;
	server->last_input = ORBIT_INPUT_MOUSE;
	if (orbit_pointer_motion(server, event)) {
		/* o ponteiro está travado numa janela (um jogo, o Blender): o cursor não anda, o app só recebe o movimento relativo */
		orbit_idle_activity(server);
		return;
	}
	wlr_cursor_move(server->cursor, dev, event->delta_x, event->delta_y);
	orbit_pointer_confine(server);
	process_cursor_motion(server, event->time_msec);
}

static void on_cursor_motion_absolute(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, cursor_motion_absolute);
	struct wlr_pointer_motion_absolute_event *event = data;
	/* aninhado com vários monitores: x e y vão de 0 a 1 dentro da JANELA em que o mouse está (o backend diz qual em output_name);
	 * sem mapear, o wlroots os espalha pelo layout inteiro e o cursor fica longe do mouse */
	if (event->pointer->output_name) {
		struct orbit_output *output;
		wl_list_for_each(output, &server->outputs, link) {
			if (output->wlr->name && !strcmp(output->wlr->name, event->pointer->output_name)) {
				if (event->x < 0 || event->x > 1 || event->y < 0 || event->y > 1) {
					/* o compositor de fora segura o mouse na janela em que o clique começou (um arrasto de janela): as
					 * coordenadas passam das bordas. Elas valem como posição no layout, a partir desta saída, e o cursor
					 * atravessa para o monitor do lado; presas ao mapeamento, ele parava na borda e a janela não passava. */
					struct wlr_box box;
					wlr_output_layout_get_box(server->layout, output->wlr, &box);
					wlr_cursor_warp_closest(server->cursor, NULL, box.x + event->x * box.width, box.y + event->y * box.height);
					process_cursor_motion(server, event->time_msec);
					return;
				}
				wlr_cursor_map_input_to_output(server->cursor, &event->pointer->base, output->wlr);
				break;
			}
		}
	}
	wlr_cursor_warp_absolute(server->cursor, &event->pointer->base, event->x, event->y);
	process_cursor_motion(server, event->time_msec);
}

struct orbit_button_event {
	uint32_t time_msec, button;
	enum wl_pointer_button_state state;
};

static void cursor_button(struct orbit_server *server, const struct orbit_button_event *event);

static void on_cursor_button(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, cursor_button);
	struct wlr_pointer_button_event *e = data;
	struct orbit_button_event event = { e->time_msec, e->button, e->state };
	cursor_button(server, &event);
}

/* o ponteiro vai para lá e o botão desce ou sobe como se viessem de um mouse (orbit-msg mouse, para os testes) */
void orbit_pointer_warp(struct orbit_server *server, double x, double y) {
	wlr_cursor_warp(server->cursor, NULL, x, y);
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	server->last_input = ORBIT_INPUT_MOUSE;
	process_cursor_motion(server, (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000));
	wlr_seat_pointer_notify_frame(server->seat);
}

void orbit_pointer_button(struct orbit_server *server, uint32_t time, uint32_t button, enum wl_pointer_button_state state) {
	struct orbit_button_event event = { time, button, state };
	cursor_button(server, &event);
	wlr_seat_pointer_notify_frame(server->seat);
}

/* a roda do mouse (para os testes e o orbit-msg): delta em unidades de rolagem, positivo desce */
void orbit_pointer_scroll(struct orbit_server *server, uint32_t time, double delta) {
	wlr_seat_pointer_notify_axis(server->seat, time, WL_POINTER_AXIS_VERTICAL_SCROLL, delta, (int32_t)(delta / 15), WL_POINTER_AXIS_SOURCE_WHEEL,
		WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
	wlr_seat_pointer_notify_frame(server->seat);
}

static void cursor_button(struct orbit_server *server, const struct orbit_button_event *event) {
	server->last_input = ORBIT_INPUT_MOUSE;
	orbit_idle_activity(server);
	server->super_tap = false; /* Super+clique não é o Super sozinho */
	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		server->bar_pending = NULL; /* soltou a barra sem arrastar: era um clique */
	}

	if (server->cursor_mode == ORBIT_CURSOR_MOVE && event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		struct orbit_view *view = server->grabbed;
		if (view && view->mapped && !view->floating) {
			/* uma janela do mosaico arrastada com Alt: só muda de tela */
			server->cursor_mode = ORBIT_CURSOR_PASSTHROUGH;
			server->grabbed = NULL;
			struct orbit_output *dest = output_at(server, server->cursor->x, server->cursor->y);
			if (dest && dest != view->output && !orbit_output_isolated(dest) && !orbit_view_isolated(view)) {
				orbit_split_release(server, view);
				orbit_view_set_output(view, dest, false);
				view->tag = dest->tag;
				view->fullscreen = false;
			}
			orbit_arrange(server);
			orbit_focus(view);
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "left_ptr");
		} else {
			orbit_move_end(server);
		}
		/* o cliente viu o aperto (a barra de título): também tem de ver o soltar */
		wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
		return;
	}
	if (server->cursor_mode == ORBIT_CURSOR_RESIZE && event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		orbit_resize_end(server);
		wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
		return;
	}

	if (server->cursor_mode == ORBIT_CURSOR_GESTURE && event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		server->cursor_mode = ORBIT_CURSOR_PASSTHROUGH;
		orbit_gesture_end(server);
		return;
	}

	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		double sx, sy;
		struct wlr_surface *surface = NULL;
		struct orbit_view *view = view_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy);
		struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(server->seat);
		uint32_t mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;
		if (!(mods & WLR_MODIFIER_ALT) && orbit_gesture_begin(server, server->cursor->x, server->cursor->y)) {
			server->cursor_mode = ORBIT_CURSOR_GESTURE;
			return;
		}
		if (!view && event->button == BTN_LEFT && !(mods & WLR_MODIFIER_ALT)) {
			/* o aperto na barra de título do Orbit: um botão, as bordas dela (mudar o tamanho) ou o corpo (arrastar) */
			enum orbit_deco_zone zone;
			struct orbit_view *bar = orbit_deco_at(server, server->cursor->x, server->cursor->y, &zone);
			if (bar) {
				uint32_t bar_edges = zone == ORBIT_DECO_BAR ? orbit_float_edges_at(bar, server->cursor->x, server->cursor->y) : 0;
				if (bar_edges) {
					orbit_resize_begin(server, bar, bar_edges);
				} else {
					orbit_deco_press(server, bar, zone, event->time_msec);
				}
				return;
			}
		}
		uint32_t edges = event->button == BTN_LEFT && !surface_is_popup(surface) ? orbit_float_edges_at(view, server->cursor->x, server->cursor->y) : 0;
		if (view && edges) {
			orbit_resize_begin(server, view, edges);
			return;
		}
		if (view && (mods & WLR_MODIFIER_ALT) && event->button == BTN_RIGHT && view->floating) {
			orbit_resize_begin(server, view, 0);
			return;
		}
		if (view && (mods & WLR_MODIFIER_ALT) && view->floating) {
			orbit_move_begin(server, view);
			return;
		}
		if (view && (mods & WLR_MODIFIER_ALT)) {
			server->cursor_mode = ORBIT_CURSOR_MOVE;
			server->grabbed = view;
			server->grab_x = server->cursor->x;
			server->grab_y = server->cursor->y;
			server->grab_gx = view->x;
			server->grab_gy = view->y;
			wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, "fleur");
			orbit_focus(view);
			return;
		}
		if (view) {
			orbit_focus(view);
		} else if (surface) {
			orbit_layer_offer_keyboard(surface);
		}
	}
	wlr_seat_pointer_notify_button(server->seat, event->time_msec, event->button, event->state);
	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED && server->seat->pointer_state.button_count == 0) {
		/* soltou o último botão: o foco vai para o que está debaixo do cursor (se saiu do app, ele vê a saída agora) */
		process_cursor_motion(server, event->time_msec);
	}
}

static void on_cursor_axis(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, cursor_axis);
	struct wlr_pointer_axis_event *event = data;
	server->last_input = ORBIT_INPUT_MOUSE;
	orbit_idle_activity(server);
	wlr_seat_pointer_notify_axis(server->seat, event->time_msec, event->orientation,
		event->delta, event->delta_discrete, event->source, event->relative_direction);
}

static void on_cursor_frame(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, cursor_frame);
	wlr_seat_pointer_notify_frame(server->seat);
}

static void keyboard_key(struct wl_listener *listener, void *data) {
	struct orbit_keyboard *keyboard = wl_container_of(listener, keyboard, key);
	struct orbit_server *server = keyboard->server;
	struct wlr_keyboard_key_event *event = data;
	uint32_t keycode = event->keycode + 8;
	const xkb_keysym_t *syms = NULL;
	int count = 0;
	if (keyboard->wlr_keyboard->keymap) {
		count = xkb_keymap_key_get_syms_by_level(keyboard->wlr_keyboard->keymap, keycode, 0, 0, &syms);
	}
	orbit_numlock_guarda(keyboard, syms, count);
	bool handled = false;
	if (orbit_carousel_key(server, syms, count, event->state == WL_KEYBOARD_KEY_STATE_PRESSED)) {
		return; /* o carrossel aberto ficou com a tecla (Esc, Enter, setas) */
	}
	if (orbit_cycle_key(server, syms, count, event->state == WL_KEYBOARD_KEY_STATE_PRESSED)) {
		return; /* o painel do Alt+Tab aberto ficou com o Esc */
	}
	uint32_t mods = wlr_keyboard_get_modifiers(keyboard->wlr_keyboard);
	if (keyboard->shared) {
		server->last_input = ORBIT_INPUT_TECLADO; /* o teclado virtual (shared=false) não conta: pode ser o teclado na tela */
	}
	orbit_idle_activity(server);
	for (int i = 0; i < count; i++) {
		handled = orbit_keybinding_tap(server, syms[i], event->state == WL_KEYBOARD_KEY_STATE_PRESSED, mods) || handled;
	}
	if (event->state == WL_KEYBOARD_KEY_STATE_PRESSED && count > 0) {
		for (int i = 0; i < count; i++) {
			handled = orbit_keybinding(server, syms[i], mods) || handled;
		}
	}
	/* ORBIT_TECLAS=1: cada tecla que chega, com o atraso em relação à hora que o sistema de fora a mandou */
	static int diagnostico = -1;
	if (diagnostico < 0) {
		const char *e = getenv("ORBIT_TECLAS");
		diagnostico = e && *e && strcmp(e, "0") != 0;
	}
	if (diagnostico) {
		struct timespec agora;
		clock_gettime(CLOCK_MONOTONIC, &agora);
		long ms = (long)(agora.tv_sec * 1000 + agora.tv_nsec / 1000000);
		char nome[64] = "?";
		if (count > 0) {
			xkb_keysym_get_name(syms[0], nome, sizeof(nome));
		}
		wlr_log(WLR_INFO, "tecla %s %s (código %u) modificadores 0x%x atraso %ld ms%s", nome,
			event->state == WL_KEYBOARD_KEY_STATE_PRESSED ? "apertada" : "solta", event->keycode, mods,
			ms - (long)event->time_msec, handled ? " -> atalho do Orbit" : "");
	}
	if (!handled && orbit_im_forward_key(server, keyboard->wlr_keyboard, event)) {
		return;
	}
	if (!handled) {
		struct orbit_view *focused = server->focused;
		if (focused && focused->mapped && focused->output && focused->tag != focused->output->tag) {
			orbit_unfocus(server);
			return;
		}
		wlr_seat_set_keyboard(server->seat, keyboard->wlr_keyboard);
		wlr_seat_keyboard_notify_key(server->seat, event->time_msec, event->keycode, event->state);
	}
}

static void keyboard_modifiers(struct wl_listener *listener, void *data) {
	struct orbit_keyboard *keyboard = wl_container_of(listener, keyboard, modifiers);
	orbit_carousel_end(keyboard->server, wlr_keyboard_get_modifiers(keyboard->wlr_keyboard)); /* soltar o Super confirma (antes do método de entrada: ele pode ficar com o evento) */
	if (orbit_im_forward_modifiers(keyboard->server, keyboard->wlr_keyboard)) {
		return;
	}
	orbit_cycle_end(keyboard->server, wlr_keyboard_get_modifiers(keyboard->wlr_keyboard));
	wlr_seat_set_keyboard(keyboard->server->seat, keyboard->wlr_keyboard);
	wlr_seat_keyboard_notify_modifiers(keyboard->server->seat, &keyboard->wlr_keyboard->modifiers);
}

static void keyboard_destroy(struct wl_listener *listener, void *data) {
	struct orbit_keyboard *keyboard = wl_container_of(listener, keyboard, destroy);
	wl_list_remove(&keyboard->modifiers.link);
	wl_list_remove(&keyboard->key.link);
	wl_list_remove(&keyboard->destroy.link);
	wl_list_remove(&keyboard->link);
	free(keyboard);
}

/* wl_touch só com um ecrã táctil (ou o toque de teste do orbit-msg, ver ipc.c). */
void orbit_seat_capabilities(struct orbit_server *server) {
	uint32_t caps = WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD;
	if (!wl_list_empty(&server->touches) || server->virtual_touch) {
		caps |= WL_SEAT_CAPABILITY_TOUCH;
	}
	wlr_seat_set_capabilities(server->seat, caps);
}

static void touch_destroy(struct wl_listener *listener, void *data) {
	struct orbit_touch *touch = wl_container_of(listener, touch, destroy);
	struct orbit_server *server = touch->server;
	wl_list_remove(&touch->destroy.link);
	wl_list_remove(&touch->link);
	free(touch);
	orbit_seat_capabilities(server);
}

struct orbit_switch {
	struct wl_listener toggle;
	struct wl_listener destroy;
};

static void switch_toggle(struct wl_listener *listener, void *data) {
	struct wlr_switch_toggle_event *event = data;
	const char *state = event->switch_state == WLR_SWITCH_STATE_ON ? "ligado" : "desligado";
	if (event->switch_type == WLR_SWITCH_TYPE_LID) {
		wlr_log(WLR_INFO, "tampa %s", event->switch_state == WLR_SWITCH_STATE_ON ? "fechada" : "aberta");
	} else {
		wlr_log(WLR_INFO, "modo tablet %s", state);
	}
	(void)listener;
}

static void switch_destroy(struct wl_listener *listener, void *data) {
	struct orbit_switch *sw = wl_container_of(listener, sw, destroy);
	wl_list_remove(&sw->toggle.link);
	wl_list_remove(&sw->destroy.link);
	free(sw);
}

/*
 * Um teclado no seat. Os físicos usam o mapa partilhado; um teclado virtual (wtype, o teclado
 * no ecrã) traz o mapa dele e fica com esse.
 */
void orbit_keyboard_add(struct orbit_server *server, struct wlr_keyboard *wlr_keyboard, bool shared) {
	struct orbit_keyboard *keyboard = calloc(1, sizeof(*keyboard));
	if (!keyboard) {
		wlr_log(WLR_ERROR, "sem memória para o teclado");
		return;
	}
	keyboard->server = server;
	keyboard->wlr_keyboard = wlr_keyboard;
	keyboard->shared = shared;
	wl_list_insert(&server->keyboards, &keyboard->link);
	if (shared) {
		orbit_input_apply(server);
	}
	keyboard->modifiers.notify = keyboard_modifiers;
	wl_signal_add(&wlr_keyboard->events.modifiers, &keyboard->modifiers);
	keyboard->key.notify = keyboard_key;
	wl_signal_add(&wlr_keyboard->events.key, &keyboard->key);
	keyboard->destroy.notify = keyboard_destroy;
	wl_signal_add(&wlr_keyboard->base.events.destroy, &keyboard->destroy);
	wlr_seat_set_keyboard(server->seat, wlr_keyboard);
	orbit_seat_capabilities(server);
}

static void server_new_input(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, new_input);
	struct wlr_input_device *device = data;
	if (device->type == WLR_INPUT_DEVICE_KEYBOARD) {
		orbit_keyboard_add(server, wlr_keyboard_from_input_device(device), true);
	} else if (device->type == WLR_INPUT_DEVICE_POINTER || device->type == WLR_INPUT_DEVICE_TOUCH ||
		device->type == WLR_INPUT_DEVICE_TABLET) {
		wlr_cursor_attach_input_device(server->cursor, device);
		if (device->type == WLR_INPUT_DEVICE_POINTER) {
			orbit_pointer_add(server, device);
		}
		if (device->type == WLR_INPUT_DEVICE_TOUCH) {
			struct orbit_touch *touch = calloc(1, sizeof(*touch));
			if (!touch) {
				wlr_log(WLR_ERROR, "sem memória para o toque");
			} else {
				touch->server = server;
				touch->device = device;
				touch->destroy.notify = touch_destroy;
				wl_signal_add(&device->events.destroy, &touch->destroy);
				wl_list_insert(&server->touches, &touch->link);
				struct orbit_output *output;
				wl_list_for_each(output, &server->outputs, link) {
					if (output_is_phone(output->wlr)) {
						wlr_cursor_map_input_to_output(server->cursor, device, output->wlr);
						break;
					}
				}
			}
		}
	} else if (device->type == WLR_INPUT_DEVICE_TABLET_PAD) {
		wlr_log(WLR_INFO, "mesa digitalizadora sem botões próprios; o traço segue o cursor");
	} else if (device->type == WLR_INPUT_DEVICE_SWITCH) {
		struct orbit_switch *sw = calloc(1, sizeof(*sw));
		if (!sw) {
			wlr_log(WLR_ERROR, "sem memória para o interruptor");
		} else {
			struct wlr_switch *dev = wlr_switch_from_input_device(device);
			sw->toggle.notify = switch_toggle;
			wl_signal_add(&dev->events.toggle, &sw->toggle);
			sw->destroy.notify = switch_destroy;
			wl_signal_add(&device->events.destroy, &sw->destroy);
		}
	}
	orbit_seat_capabilities(server);
}

static void seat_request_cursor(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, request_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	if (server->seat->pointer_state.focused_client == event->seat_client) {
		wlr_cursor_set_surface(server->cursor, event->surface, event->hotspot_x, event->hotspot_y);
	}
}

static void seat_request_set_selection(struct wl_listener *listener, void *data) {
	struct orbit_server *server = wl_container_of(listener, server, request_set_selection);
	struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(server->seat, event->source, event->serial);
}

void orbit_input_bind(struct orbit_server *server) {
	server->cursor_motion.notify = on_cursor_motion;
	wl_signal_add(&server->cursor->events.motion, &server->cursor_motion);
	server->cursor_motion_absolute.notify = on_cursor_motion_absolute;
	wl_signal_add(&server->cursor->events.motion_absolute, &server->cursor_motion_absolute);
	server->cursor_button.notify = on_cursor_button;
	wl_signal_add(&server->cursor->events.button, &server->cursor_button);
	server->cursor_axis.notify = on_cursor_axis;
	wl_signal_add(&server->cursor->events.axis, &server->cursor_axis);
	server->cursor_frame.notify = on_cursor_frame;
	wl_signal_add(&server->cursor->events.frame, &server->cursor_frame);

	server->new_input.notify = server_new_input;
	wl_signal_add(&server->backend->events.new_input, &server->new_input);
	server->request_cursor.notify = seat_request_cursor;
	wl_signal_add(&server->seat->events.request_set_cursor, &server->request_cursor);
	server->request_set_selection.notify = seat_request_set_selection;
	wl_signal_add(&server->seat->events.request_set_selection, &server->request_set_selection);
	orbit_copiados_iniciar(server);
}
