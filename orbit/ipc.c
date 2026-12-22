#include "orbit.h"
#include <wlr/backend/wayland.h>

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wlr/util/log.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_layer_shell_v1.h>

/*
 * orbit-msg: o Orbit atende num socket Unix ($ORBIT_SOCK, por omissão
 * $XDG_RUNTIME_DIR/orbit.$WAYLAND_DISPLAY.sock). Cada pedido é uma linha de texto e cada
 * resposta uma linha de JSON: {"ok":true,...} ou {"ok":false,"erro":"..."}.
 *
 *   saidas | get_outputs        as saídas
 *   entrada                     o teclado aplicado (layout, repetição) e os dispositivos ligados
 *   janelas | get_tree          as janelas (com id; "jogo": a janela é de um jogo, e no Gaming fica na frente)
 *   cortina [tirar]             a cortina preta do login (cortina.c): se está ligada; tirar descobre todas as telas
 *   camadas                     as camadas (barra, dock, papel de parede...): a tela, o nível e se aparecem
 *   espacos | get_workspaces    o espaço activo e os ocupados de cada saída
 *   foco ID                     foca a janela (e mostra o espaço dela)
 *   fechar [ID]                 fecha a janela (sem ID, a focada)
 *   espaco N [SAIDA]            mostra o espaço N (1 até `areas`) na saída (sem ela, a do ponteiro)
 *   areas [N]                   quantos espaços o Desktop usa (1-3); o dos desligados vai para o último
 *   mover ID N                  leva a janela para o espaço N
 *   trocar_telas [A B]          os espaços de trabalho (com as janelas) de duas telas trocam de lugar; sem nomes,
 *                               a do cursor com a vizinha. As telas em Gaming ou Mídia só se abrem assim
 *   ecra [ID] | flutuar [ID]    ecrã inteiro / flutuante, alterna
 *   barra [ID] [sim|nao]        põe ou tira a barra de título do Orbit numa janela (sem argumento: alterna)
 *   maximizar [ID]              maximizada (a área útil, sem a barra e a dock), alterna
 *   dividir                     liga ou desliga o par no telemóvel
 *   acao NOME                   uma acção dos atalhos (terminal, captura, mestre_mais...)
 *   exec COMANDO                corre um comando
 *   toque baixo|move|cima DEDO X Y   um toque de mentira, em coordenadas do layout (testes)
 *   subscrever                  fica ligado e recebe os eventos, um JSON por linha:
 *                               janela_aberta, janela_fechada, foco, espaco, areas, modo, titulo
 */

#define IPC_MAX_LINE 1024
#define IPC_MAX_CLIENTS 32

struct ipc_client {
	int fd;
	struct wl_event_source *source;
	char buf[IPC_MAX_LINE];
	size_t len;
	bool subscribed;
};

struct ipc_buf {
	char *data;
	size_t len, cap;
};

static struct {
	struct orbit_server *server;
	int fd;
	char path[108];
	struct ipc_client *clients[IPC_MAX_CLIENTS];
	/* o último estado anunciado, para os eventos de foco e espaço */
	uint32_t focused_id;
	int tags[16];
	int modes[16];
	char tag_names[16][32];
	int ntags;
	int areas;
} ipc = { .fd = -1 };

static void put(struct ipc_buf *b, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	int need = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	if (need < 0) {
		return;
	}
	if (b->len + need + 1 > b->cap) {
		size_t cap = b->cap ? b->cap * 2 : 512;
		while (cap < b->len + need + 1) {
			cap *= 2;
		}
		char *data = realloc(b->data, cap);
		if (!data) {
			return;
		}
		b->data = data;
		b->cap = cap;
	}
	va_start(ap, fmt);
	vsnprintf(b->data + b->len, b->cap - b->len, fmt, ap);
	va_end(ap);
	b->len += need;
}

static void put_str(struct ipc_buf *b, const char *s) {
	put(b, "\"");
	for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
		if (*p == '"' || *p == '\\') {
			put(b, "\\%c", *p);
		} else if (*p == '\n') {
			put(b, "\\n");
		} else if (*p < 0x20) {
			put(b, "\\u%04x", *p);
		} else {
			put(b, "%c", *p);
		}
	}
	put(b, "\"");
}

struct ipc_dev_ctx {
	struct ipc_buf *b;
	bool first;
};

static void ipc_dev_cb(void *ctx_, const char *name, const char *kind, bool configurable) {
	struct ipc_dev_ctx *ctx = ctx_;
	put(ctx->b, "%s{\"nome\":", ctx->first ? "" : ",");
	put_str(ctx->b, name);
	put(ctx->b, ",\"tipo\":\"%s\",\"configuravel\":%s}", kind, configurable ? "true" : "false");
	ctx->first = false;
}

static void client_close(struct ipc_client *client) {
	for (int i = 0; i < IPC_MAX_CLIENTS; i++) {
		if (ipc.clients[i] == client) {
			ipc.clients[i] = NULL;
		}
	}
	wl_event_source_remove(client->source);
	close(client->fd);
	free(client);
}

static bool client_send(struct ipc_client *client, struct ipc_buf *b) {
	put(b, "\n");
	size_t off = 0;
	while (off < b->len) {
		ssize_t n = write(client->fd, b->data + off, b->len - off);
		if (n < 0 && errno == EINTR) {
			continue;
		}
		if (n <= 0) {
			return false;
		}
		off += n;
	}
	return true;
}

static void put_view(struct ipc_buf *b, struct orbit_view *view) {
	struct orbit_server *server = view->server;
	put(b, "{\"id\":%u,\"app_id\":", view->id);
	put_str(b, orbit_view_app_id(view));
	put(b, ",\"titulo\":");
	put_str(b, orbit_view_title(view));
	put(b, ",\"saida\":");
	put_str(b, view->output ? view->output->wlr->name : "");
	put(b, ",\"espaco\":%d,\"foco\":%s,\"flutuante\":%s,\"ecra\":%s,\"maximizada\":%s,\"minimizada\":%s,\"na_dock\":%s,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"visivel\":%s,\"recortada\":%s,\"jogo\":%s,\"barra\":%s,\"barra_l\":%d}",
		view->tag + 1, server->focused == view ? "true" : "false", view->floating ? "true" : "false",
		view->fullscreen ? "true" : "false", view->maximized ? "true" : "false", view->minimized ? "true" : "false",
		view->foreign ? "true" : "false", view->x, view->y, view->w, view->h,
		view->scene_tree->node.enabled ? "true" : "false", view->clipped ? "true" : "false", view->game ? "true" : "false", orbit_deco_top(view) > 0 ? "true" : "false", orbit_deco_top(view) > 0 ? view->bar_w : 0);
	/* visivel: o nó está ligado (a janela pode constar como ativa e estar escondida); recortada: uma animação a está recortando (só enquanto desliza) */
}

static struct orbit_view *view_by_id(uint32_t id) {
	struct orbit_view *view;
	wl_list_for_each(view, &ipc.server->views, link) {
		if (view->mapped && view->id == id) {
			return view;
		}
	}
	return NULL;
}

static struct orbit_output *output_by_name(const char *name) {
	struct orbit_output *output;
	wl_list_for_each(output, &ipc.server->outputs, link) {
		if (strcmp(output->wlr->name, name) == 0) {
			return output;
		}
	}
	return NULL;
}

/* A janela pedida (ID) ou, sem ele, a focada. */
static struct orbit_view *target(const char *arg) {
	if (arg && *arg) {
		return view_by_id((uint32_t)strtoul(arg, NULL, 10));
	}
	struct orbit_view *focused = ipc.server->focused;
	return focused && focused->mapped ? focused : NULL;
}

static uint32_t now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void fail(struct ipc_buf *b, const char *why) {
	b->len = 0;
	put(b, "{\"ok\":false,\"erro\":");
	put_str(b, why);
	put(b, "}");
}

static void handle(struct ipc_client *client, char *line, struct ipc_buf *b) {
	struct orbit_server *server = ipc.server;
	char *rest = NULL;
	char *cmd = strtok_r(line, " \t", &rest);
	if (!cmd) {
		fail(b, "pedido vazio");
		return;
	}
	/* orbit-msg -t TIPO manda "-t TIPO": o -t não conta */
	if (strcmp(cmd, "-t") == 0) {
		cmd = strtok_r(NULL, " \t", &rest);
		if (!cmd) {
			fail(b, "falta o tipo depois de -t");
			return;
		}
	}
	while (rest && (*rest == ' ' || *rest == '\t')) {
		rest++;
	}
	char *arg1 = NULL, *arg2 = NULL;
	char args[IPC_MAX_LINE];
	snprintf(args, sizeof(args), "%s", rest ? rest : "");
	char *save = NULL;
	arg1 = strtok_r(args, " \t", &save);
	arg2 = arg1 ? strtok_r(NULL, " \t", &save) : NULL;

	if (!strcmp(cmd, "camadas") || !strcmp(cmd, "get_layers")) {
		/* as camadas (barra, dock, papel de parede, avisos...): onde estão e se aparecem (numa tela de Gaming ou Mídia as do Desktop somem) */
		put(b, "{\"ok\":true,\"camadas\":[");
		struct orbit_layer *layer;
		bool first = true;
		static const char *const niveis[] = { "fundo", "baixo", "cima", "overlay" };
		wl_list_for_each(layer, &server->layers, link) {
			if (!layer->surface) {
				continue;
			}
			int nivel = layer->surface->current.layer;
			bool mapeada = layer->surface->surface && layer->surface->surface->mapped;
			bool visivel = mapeada && layer->holder && layer->holder->node.enabled && layer->scene && layer->scene->tree->node.enabled;
			put(b, "%s{\"nome\":", first ? "" : ",");
			put_str(b, layer->surface->namespace ? layer->surface->namespace : "");
			put(b, ",\"saida\":");
			put_str(b, layer->surface->output ? layer->surface->output->name : "");
			put(b, ",\"nivel\":\"%s\",\"mapeada\":%s,\"visivel\":%s,\"largura\":%d,\"altura\":%d}", nivel >= 0 && nivel < 4 ? niveis[nivel] : "?", mapeada ? "true" : "false",
				visivel ? "true" : "false", layer->surface->surface ? layer->surface->surface->current.width : 0, layer->surface->surface ? layer->surface->surface->current.height : 0);
			first = false;
		}
		put(b, "]}");
	} else if (!strcmp(cmd, "saidas") || !strcmp(cmd, "get_outputs")) {
		put(b, "{\"ok\":true,\"saidas\":[");
		struct orbit_output *output;
		bool first = true;
		struct orbit_output *under = cursor_output(server);
		/* as ligadas, depois as que o Painel desligou */
		for (int pass = 0; pass < 2; pass++) {
		struct wl_list *lista = pass ? &server->off_outputs : &server->outputs;
		wl_list_for_each_reverse(output, lista, link) {
			struct wlr_box box = { 0 };
			if (!output->off || output->soft_off) {
				wlr_output_layout_get_box(server->layout, output->wlr, &box);
			}
			int hz = output->wlr->refresh > 0 ? (output->wlr->refresh + 500) / 1000 : 0;
			/* a área útil: o que sobra depois da barra e da dock (relativa à saída) */
			struct wlr_box util = output->off ? box : orbit_layer_usable(output, &box);
			int rotation = 0;
			switch (output->wlr->transform) {
			case WL_OUTPUT_TRANSFORM_90: rotation = 90; break;
			case WL_OUTPUT_TRANSFORM_180: rotation = 180; break;
			case WL_OUTPUT_TRANSFORM_270: rotation = 270; break;
			default: break;
			}
			put(b, "%s{\"nome\":", first ? "" : ",");
			put_str(b, output->wlr->name);
			put(b, ",\"largura\":%d,\"altura\":%d,\"escala\":%.2f,\"hz\":%d,\"x\":%d,\"y\":%d,"
				"\"espaco\":%d,\"telemovel\":%s,\"ponteiro\":%s,\"ligada\":%s,\"desligavel\":%s,\"rotacao\":%d,"
				"\"util\":{\"x\":%d,\"y\":%d,\"largura\":%d,\"altura\":%d},\"mm\":[%d,%d]",
				output->wlr->width, output->wlr->height, output->wlr->scale, hz, box.x, box.y,
				output->tag + 1, output_is_phone(output->wlr) ? "true" : "false",
				output == under ? "true" : "false", output->off ? "false" : "true", wlr_output_is_wl(output->wlr) ? "false" : "true", rotation,
				util.x - box.x, util.y - box.y, util.width, util.height, output->wlr->phys_width, output->wlr->phys_height);
			put(b, ",\"apagada\":%s", !output->off && !output->wlr->enabled ? "true" : "false"); /* DPMS: apagada pelo lumna-ocioso, ainda no desktop */
			put(b, ",\"principal\":%s,\"fabricante\":", orbit_output_is_primary(server, output) ? "true" : "false");
			put_str(b, output->host && output->host->fabricante[0] ? output->host->fabricante : output->wlr->make ? output->wlr->make : "");
			put(b, ",\"modelo\":");
			put_str(b, output->host && output->host->modelo[0] ? output->host->modelo : output->wlr->model ? output->wlr->model : "");
			put(b, ",\"monitor_fora\":");
			put_str(b, output->host ? output->host->nome : "");
			/* os modos da tela (sem repetir tamanho e taxa) */
			put(b, ",\"modos\":[");
			struct wlr_output_mode *mode;
			bool mfirst = true;
			wl_list_for_each(mode, &output->wlr->modes, link) {
				int mhz = (mode->refresh + 500) / 1000;
				bool seen = false;
				struct wlr_output_mode *prev;
				wl_list_for_each(prev, &output->wlr->modes, link) {
					if (prev == mode) {
						break;
					}
					if (prev->width == mode->width && prev->height == mode->height && (prev->refresh + 500) / 1000 == mhz) {
						seen = true;
					}
				}
				if (seen) {
					continue;
				}
				put(b, "%s{\"l\":%d,\"a\":%d,\"hz\":%d,\"atual\":%s,\"preferido\":%s}", mfirst ? "" : ",", mode->width, mode->height, mhz,
					mode == output->wlr->current_mode ? "true" : "false", mode->preferred ? "true" : "false");
				mfirst = false;
			}
			put(b, "]}");
			first = false;
		}
		}
		put(b, "],\"disposicao\":");
		put_str(b, orbit_disposicao_nome(server->disposicao));
		put(b, "}");
	} else if (!strcmp(cmd, "disposicao")) {
		if (arg1) {
			int d = orbit_disposicao_parse(arg1);
			if (d < 0) {
				fail(b, "disposição desconhecida (estender, espelhar, esquerda, direita)");
				return;
			}
			server->disposicao = d;
			orbit_disposicao_apply(server);
		}
		put(b, "{\"ok\":true,\"disposicao\":");
		put_str(b, orbit_disposicao_nome(server->disposicao));
		put(b, "}");
	} else if (!strcmp(cmd, "zerar_teclado")) {
		int idx = rest ? atoi(rest) : 0;
		orbit_input_test_zerar(server, idx);
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "tecla_falsa")) {
		/* só para os testes: aperta e solta uma tecla (código evdev) no N-ésimo teclado falso, pelo mesmo caminho do libinput */
		int idx = 0, codigo = 0;
		if (!rest || sscanf(rest, " %d %d", &idx, &codigo) != 2) {
			put(b, "{\"ok\":false,\"erro\":\"uso: tecla_falsa <teclado> <codigo>\"}");
		} else {
			int i = 0;
			bool achou = false;
			struct orbit_keyboard *kb;
			wl_list_for_each(kb, &server->keyboards, link) {
				if (kb->shared && i++ == idx) {
					/* "baixo" só aperta, "cima" só solta (para segurar o Super); sem isso, aperta e solta */
					char ac[16] = "";
					sscanf(rest, " %*d %*d %15s", ac);
					for (int est = !strcmp(ac, "cima") ? 0 : 1; est >= (!strcmp(ac, "baixo") ? 1 : 0); est--) {
						struct wlr_keyboard_key_event ev = { .time_msec = 1, .keycode = codigo,
							.update_state = true, .state = est ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED };
						wlr_keyboard_notify_key(kb->wlr_keyboard, &ev);
					}
					achou = true;
					break;
				}
			}
			put(b, "{\"ok\":%s}", achou ? "true" : "false");
		}
	} else if (!strcmp(cmd, "entrada")) {
		/* o que há ligado e o que o Orbit aplicou (o Painel só mostra o que existe) */
		put(b, "{\"ok\":true,\"layout\":");
		put_str(b, server->input.layout);
		put(b, ",\"variante\":");
		put_str(b, server->input.variant);
		put(b, ",\"opcoes\":");
		put_str(b, server->input.options);
		put(b, ",\"nome_do_mapa\":");
		put_str(b, orbit_input_layout_name(server) ? orbit_input_layout_name(server) : "");
		int teclados = 0;
		struct orbit_keyboard *kb;
		wl_list_for_each(kb, &server->keyboards, link) {
			teclados += kb->shared;
		}
		put(b, ",\"numlock\":[");
		bool primeiro_nl = true;
		wl_list_for_each(kb, &server->keyboards, link) {
			if (kb->shared && kb->wlr_keyboard->xkb_state) {
				put(b, "%s%s", primeiro_nl ? "" : ",", xkb_state_mod_name_is_active(kb->wlr_keyboard->xkb_state, XKB_MOD_NAME_NUM, XKB_STATE_MODS_LOCKED) > 0 ? "true" : "false");
				primeiro_nl = false;
			}
		}
		put(b, "]");
		put(b, ",\"teclado_fisico\":%s,\"ultima_entrada\":\"%s\"", teclados ? "true" : "false",
			server->last_input == ORBIT_INPUT_TOQUE ? "toque" : server->last_input == ORBIT_INPUT_MOUSE ? "mouse" : "teclado");
		put(b, ",\"repeticao\":[%d,%d],\"dispositivos\":[", server->input.repeat_rate, server->input.repeat_delay);
		struct ipc_dev_ctx ctx = { b, true };
		orbit_input_describe(server, ipc_dev_cb, &ctx);
		put(b, "]}");
	} else if (!strcmp(cmd, "janelas") || !strcmp(cmd, "get_tree") || !strcmp(cmd, "get_views")) {
		put(b, "{\"ok\":true,\"janelas\":[");
		struct orbit_view *view;
		bool first = true;
		wl_list_for_each(view, &server->views, link) {
			if (!view->mapped) {
				continue;
			}
			put(b, first ? "" : ",");
			put_view(b, view);
			first = false;
		}
		put(b, "]}");
	} else if (!strcmp(cmd, "espacos") || !strcmp(cmd, "get_workspaces")) {
		put(b, "{\"ok\":true,\"areas\":%d,\"espacos\":[", server->areas);
		struct orbit_output *output;
		bool first = true;
		wl_list_for_each_reverse(output, &server->outputs, link) {
			bool used[ORBIT_TAGS] = { false };
			struct orbit_view *view;
			wl_list_for_each(view, &server->views, link) {
				if (view->mapped && view->output == output && view->tag >= 0 && view->tag < ORBIT_TAGS) {
					used[view->tag] = true;
				}
			}
			put(b, "%s{\"saida\":", first ? "" : ",");
			put_str(b, output->wlr->name);
			put(b, ",\"activo\":%d,\"ocupados\":[", output->tag + 1);
			bool f = true;
			for (int t = 0; t < ORBIT_TAGS; t++) {
				if (used[t]) {
					put(b, "%s%d", f ? "" : ",", t + 1);
					f = false;
				}
			}
			put(b, "]}");
			first = false;
		}
		put(b, "]}");
	} else if (!strcmp(cmd, "foco")) {
		struct orbit_view *view = target(arg1);
		if (!view || !arg1) {
			fail(b, "janela não encontrada");
			return;
		}
		if (view->output) {
			view->output->tag = view->tag;
		}
		orbit_arrange(server);
		orbit_focus(view);
		orbit_arrange(server);
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "fechar")) {
		struct orbit_view *view = target(arg1);
		if (!view) {
			fail(b, "janela não encontrada");
			return;
		}
		orbit_view_close(view);
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "modo")) {
		/* modo [seguinte|anterior|desktop|gaming|midia [saida]] */
		if (arg1) {
			struct orbit_output *output = arg2 ? output_by_name(arg2) : cursor_output(server);
			if (!output) {
				fail(b, "saída não encontrada");
				return;
			}
			if (!strcmp(arg1, "seguinte") || !strcmp(arg1, "anterior")) {
				orbit_mode_cycle(server, output, arg1[0] == 's' ? 1 : -1);
			} else {
				int m = orbit_mode_parse(arg1);
				if (m < 0) {
					fail(b, "uso: modo [seguinte|anterior|desktop|gaming|midia [saida]]");
					return;
				}
				orbit_mode_set(server, output, m);
			}
		}
		struct orbit_output *output;
		put(b, "{\"ok\":true,\"areas\":%d,\"saidas\":[", server->areas);
		bool first = true;
		struct orbit_output *under = cursor_output(server);
		wl_list_for_each_reverse(output, &server->outputs, link) {
			put(b, "%s{\"saida\":", first ? "" : ",");
			put_str(b, output->wlr->name);
			put(b, ",\"modo\":\"%s\",\"espaco\":%d,\"ponteiro\":%s}", orbit_mode_name(output->mode), output->desktop_tag + 1,
				output == under ? "true" : "false");
			first = false;
		}
		put(b, "]}");
	} else if (!strcmp(cmd, "cortina")) {
		/* cortina [tirar]: sem argumento, se está ligada; "tirar" descobre todas as telas */
		if (arg1 && !strcmp(arg1, "tirar")) {
			orbit_cortina_tirar(server, NULL);
		}
		put(b, "{\"ok\":true,\"cortina\":%s}", orbit_cortina_ligada(server) ? "true" : "false");
	} else if (!strcmp(cmd, "carrossel")) {
		/* carrossel [confirmar [modo] | cancelar]: sem argumento, o estado (o carrossel pergunta isto a cada aviso) */
		if (arg1 && !strcmp(arg1, "confirmar")) {
			int m = arg2 ? orbit_mode_parse(arg2) : -1;
			if (arg2 && m < 0) {
				fail(b, "uso: carrossel confirmar [desktop|gaming|midia]");
				return;
			}
			orbit_carousel_confirm(server, m);
		} else if (arg1 && !strcmp(arg1, "cancelar")) {
			orbit_carousel_cancel(server);
		} else if (arg1) {
			fail(b, "uso: carrossel [confirmar [modo] | cancelar]");
			return;
		}
		put(b, "{\"ok\":true,\"aberto\":%s,\"saida\":", server->carousel_open ? "true" : "false");
		put_str(b, server->carousel_output);
		put(b, ",\"alvo\":\"%s\",\"fim\":\"%s\",\"deslizes\":%d,\"dir_deslize\":%d}", orbit_mode_name(server->carousel_target),
			server->carousel_end == 1 ? "confirmado" : server->carousel_end == 2 ? "cancelado" : "", server->slide_count, server->slide_dir); /* deslizes: só para os testes */
	} else if (!strcmp(cmd, "alttab")) {
		/* alttab: o estado do painel do Alt+Tab ({"aberto","i","n","saida","espaco","fim","itens":[{"app","titulo"}]}); o evento "alttab" avisa */
		put(b, "{\"ok\":true,\"aberto\":%s,\"i\":%d,\"n\":%d,\"espaco\":%d,\"fim\":\"%s\",\"saida\":", server->cycle_ui ? "true" : "false", server->cycle_i,
			server->cycle_n, server->cycle_tag + 1, server->cycle_end == 1 ? "confirmado" : server->cycle_end == 2 ? "cancelado" : "");
		put_str(b, server->cycle_output);
		put(b, ",\"itens\":[");
		for (int i = 0; server->cycle_ui && i < server->cycle_n; i++) {
			struct orbit_view *v = orbit_cycle_view(server, i);
			put(b, "%s{\"app\":", i ? "," : "");
			put_str(b, v ? orbit_view_app_id(v) : "");
			put(b, ",\"titulo\":");
			put_str(b, v ? orbit_view_title(v) : "");
			put(b, "}");
		}
		put(b, "]}");
	} else if (!strcmp(cmd, "animacoes")) {
		/* os contadores das animações (para os testes): deslizes, o lado do último e as janelas que animaram ao abrir e ao fechar */
		put(b, "{\"ok\":true,\"deslizes\":%d,\"dir_deslize\":%d,\"janelas_abertas\":%d,\"janelas_fechadas\":%d,\"fantasmas\":%d}", server->slide_count, server->slide_dir,
			server->wanim_opens, server->wanim_closes, server->nghosts);
	} else if (!strcmp(cmd, "ocioso")) {
		/* quem segura o idle (vídeo tocando pelo idle-inhibit do Wayland); o D-Bus (Firefox, VLC) é do lumna-ocioso */
		char lista[1024];
		orbit_idle_describe(server, lista, sizeof(lista));
		put(b, "{\"ok\":true,\"inibidores\":[%s]}", lista);
	} else if (!strcmp(cmd, "areas")) {
		/* areas [1-3]: quantos espaços o Desktop usa; o que estava nos desligados passa para o último */
		if (arg1) {
			int n = atoi(arg1);
			if (n < 1 || n > ORBIT_TAGS) {
				fail(b, "uso: areas [1-3]");
				return;
			}
			orbit_areas_set(server, n);
		}
		put(b, "{\"ok\":true,\"areas\":%d,\"maximo\":%d}", server->areas, ORBIT_TAGS);
	} else if (!strcmp(cmd, "espaco")) {
		int n = arg1 ? atoi(arg1) : 0;
		struct orbit_output *output = arg2 ? output_by_name(arg2) : cursor_output(server);
		if (n < 1 || n > server->areas || !output) {
			fail(b, "uso: espaco 1-N [saida] (N = espaços ligados, ver `areas`)");
			return;
		}
		if (output->tag >= ORBIT_TAGS) {
			/* como o Alt+número: Gaming e Mídia têm um espaço só; sair deles é pelo modo (que guarda o espaço do Desktop) */
			fail(b, "a tela está em Gaming ou Mídia: use `modo desktop` para voltar ao Desktop");
			return;
		}
		output->tag = n - 1;
		orbit_arrange(server);
		focus_top(server, output);
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "trocar_telas")) {
		/* trocar_telas [A B]: os espaços de trabalho (e as janelas) de duas telas trocam de lugar */
		struct orbit_output *a = arg1 ? output_by_name(arg1) : cursor_output(server);
		bool ok = arg2 ? orbit_outputs_swap(server, a, output_by_name(arg2)) : orbit_outputs_swap_from(server, a);
		if (!ok) {
			fail(b, "sem outra tela para trocar");
			return;
		}
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "mover")) {
		struct orbit_view *view = arg1 ? view_by_id((uint32_t)strtoul(arg1, NULL, 10)) : NULL;
		int n = arg2 ? atoi(arg2) : 0;
		if (!view || n < 1 || n > server->areas) {
			fail(b, "uso: mover ID 1-N");
			return;
		}
		if (orbit_view_isolated(view)) {
			fail(b, "a janela é de uma tela em Gaming ou Mídia: fica nela");
			return;
		}
		orbit_split_release(server, view);
		view->tag = n - 1;
		view->fullscreen = false;
		orbit_arrange(server);
		if (view->output) {
			focus_top(server, view->output);
		}
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "maximizar")) {
		struct orbit_view *view = target(arg1);
		if (!view) {
			fail(b, "janela não encontrada");
			return;
		}
		orbit_view_set_maximized(view, !view->maximized);
		put(b, "{\"ok\":true,\"maximizada\":%s}", view->maximized ? "true" : "false");
	} else if (!strcmp(cmd, "ecra") || !strcmp(cmd, "flutuar")) {
		struct orbit_view *view = target(arg1);
		if (!view) {
			fail(b, "janela não encontrada");
			return;
		}
		if (!strcmp(cmd, "ecra")) {
			view->fullscreen = !view->fullscreen;
			if (view->fullscreen) {
				view->floating = false;
			}
		} else {
			orbit_split_release(server, view);
			view->floating = !view->floating;
			view->fullscreen = false;
		}
		orbit_arrange(server);
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "barra")) {
		/* barra [ID] [sim|nao]: põe ou tira a barra de título do Orbit numa janela (sem o argumento: alterna). Para o app que abre sem barra e sem poder mover, minimizar ou fechar */
		struct orbit_view *view = target(arg1 && (!strcmp(arg1, "sim") || !strcmp(arg1, "nao")) ? NULL : arg1);
		const char *quer = arg1 && (!strcmp(arg1, "sim") || !strcmp(arg1, "nao")) ? arg1 : arg2;
		if (!view) {
			fail(b, "janela não encontrada");
			return;
		}
		orbit_deco_forcar(view, !quer ? -1 : !strcmp(quer, "sim") ? 1 : 0);
		put(b, "{\"ok\":true,\"barra\":%s}", view->ssd ? "true" : "false");
	} else if (!strcmp(cmd, "dividir")) {
		orbit_action_named(server, "dividir");
		put(b, "{\"ok\":true,\"dividido\":%s}", server->phone_split ? "true" : "false");
	} else if (!strcmp(cmd, "atalhos")) {
		/* atalhos pausar|retomar: o Painel grava um atalho novo (Alt+Tab tem de chegar a ele) */
		if (!arg1 || (strcmp(arg1, "pausar") && strcmp(arg1, "retomar"))) {
			fail(b, "atalhos pausar|retomar");
			return;
		}
		orbit_binds_pause(server, !strcmp(arg1, "pausar"));
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "acao")) {
		if (!arg1 || !orbit_action_named(server, arg1)) {
			fail(b, "acção desconhecida");
			return;
		}
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "tela_cheia") && arg1 && !strcmp(arg1, "estado")) {
		/* só pergunta: aninhado (numa janela de outro Wayland) e se está em tela cheia lá fora; a barra mostra o botão só se aninhado */
		put(b, "{\"ok\":true,\"aninhado\":%s,\"tela_cheia\":%s}", server->nested_output ? "true" : "false", server->host_fullscreen ? "true" : "false");
	} else if (!strcmp(cmd, "tela_cheia")) {
		int modo = !arg1 || !strcmp(arg1, "alternar") ? 2 : (!strcmp(arg1, "nao") || !strcmp(arg1, "não") || !strcmp(arg1, "0")) ? 0 : 1;
		if (!orbit_host_fullscreen(server, modo)) {
			fail(b, "só no Orbit aninhado (rodando numa janela de outro Wayland), e o compositor de fora tem de aceitar");
			return;
		}
		put(b, "{\"ok\":true,\"tela_cheia\":%s}", server->host_fullscreen ? "true" : "false");
	} else if (!strcmp(cmd, "copiados")) {
		char *lista = orbit_copiados_lista();
		put(b, "{\"ok\":true,\"itens\":%s}", lista ? lista : "[]");
		free(lista);
	} else if (!strcmp(cmd, "copiar")) {
		if (!arg1 || !orbit_copiados_usar(atoi(arg1))) {
			fail(b, "uso: copiar N (um número da lista de copiados)");
			return;
		}
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "limpar_copiados")) {
		orbit_copiados_limpar();
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "exec")) {
		if (!rest || !*rest) {
			fail(b, "falta o comando");
			return;
		}
		if (fork() == 0) {
			setsid();
			execl("/bin/sh", "/bin/sh", "-c", rest, (char *)NULL);
			_exit(1);
		}
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "mouse")) {
		/* mouse mover X Y | mouse rolar DELTA | mouse botao baixo|cima (o mesmo caminho de um mouse de verdade: serve para testar arrastos) */
		char *kind = arg1;
		char *a = arg2;
		char *b2 = strtok_r(NULL, " \t", &save);
		if (kind && !strcmp(kind, "mover") && a && b2) {
			orbit_pointer_warp(server, atof(a), atof(b2));
		} else if (kind && !strcmp(kind, "rolar") && a) {
			orbit_pointer_scroll(server, now_ms(), atof(a));
		} else if (kind && !strcmp(kind, "botao") && a && (!strcmp(a, "baixo") || !strcmp(a, "cima"))) {
			orbit_pointer_button(server, now_ms(), b2 && !strcmp(b2, "direito") ? 0x111 /* BTN_RIGHT */ : 0x110 /* BTN_LEFT */, !strcmp(a, "baixo") ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
		} else {
			fail(b, "uso: mouse mover X Y | mouse botao baixo|cima [direito]");
			return;
		}
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "cursor")) {
		/* onde o ponteiro está (coordenadas do layout): quem move o ponteiro por um controle parte daqui */
		put(b, "{\"ok\":true,\"x\":%.1f,\"y\":%.1f}", server->cursor->x, server->cursor->y);
	} else if (!strcmp(cmd, "toque")) {
		/* toque baixo|move|cima DEDO X Y */
		char *kind = arg1;
		char *id = arg2;
		char *x = strtok_r(NULL, " \t", &save);
		char *y = strtok_r(NULL, " \t", &save);
		if (!kind || !id || (strcmp(kind, "cima") && (!x || !y))) {
			fail(b, "uso: toque baixo|move|cima DEDO X Y");
			return;
		}
		int32_t finger = atoi(id);
		uint32_t t = now_ms();
		if (!server->virtual_touch) {
			server->virtual_touch = true;
			orbit_seat_capabilities(server);
		}
		if (!strcmp(kind, "baixo")) {
			orbit_touch_down(server, t, finger, atof(x), atof(y));
		} else if (!strcmp(kind, "move")) {
			orbit_touch_motion(server, t, finger, atof(x), atof(y));
		} else if (!strcmp(kind, "cima")) {
			orbit_touch_up(server, t, finger);
		} else {
			fail(b, "uso: toque baixo|move|cima DEDO X Y");
			return;
		}
		orbit_touch_frame(server);
		put(b, "{\"ok\":true}");
	} else if (!strcmp(cmd, "subscrever") || !strcmp(cmd, "subscribe")) {
		client->subscribed = true;
		put(b, "{\"ok\":true}");
	} else {
		fail(b, "pedido desconhecido (saidas, janelas, espacos, foco, fechar, espaco, mover, "
			"ecra, maximizar, flutuar, dividir, acao, exec, toque, subscrever)");
	}
}

static int client_readable(int fd, uint32_t mask, void *data) {
	struct ipc_client *client = data;
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		client_close(client);
		return 0;
	}
	ssize_t n = read(fd, client->buf + client->len, sizeof(client->buf) - client->len - 1);
	if (n <= 0) {
		if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
			return 0;
		}
		client_close(client);
		return 0;
	}
	client->len += n;
	client->buf[client->len] = '\0';
	char *start = client->buf;
	char *nl;
	while ((nl = strchr(start, '\n'))) {
		*nl = '\0';
		struct ipc_buf b = { 0 };
		handle(client, start, &b);
		bool ok = client_send(client, &b);
		free(b.data);
		start = nl + 1;
		if (!ok) {
			client_close(client);
			return 0;
		}
	}
	size_t left = client->len - (start - client->buf);
	if (left >= sizeof(client->buf) - 1) {
		wlr_log(WLR_ERROR, "orbit-msg: pedido longo demais, ligação fechada");
		client_close(client);
		return 0;
	}
	memmove(client->buf, start, left);
	client->len = left;
	return 0;
}

static int listener_readable(int fd, uint32_t mask, void *data) {
	int cfd = accept(fd, NULL, NULL);
	if (cfd < 0) {
		return 0;
	}
	fcntl(cfd, F_SETFD, FD_CLOEXEC);
	int slot = -1;
	for (int i = 0; i < IPC_MAX_CLIENTS; i++) {
		if (!ipc.clients[i]) {
			slot = i;
			break;
		}
	}
	struct ipc_client *client = slot >= 0 ? calloc(1, sizeof(*client)) : NULL;
	if (!client) {
		close(cfd);
		return 0;
	}
	client->fd = cfd;
	client->source = wl_event_loop_add_fd(wl_display_get_event_loop(ipc.server->display), cfd,
		WL_EVENT_READABLE, client_readable, client);
	if (!client->source) {
		close(cfd);
		free(client);
		return 0;
	}
	ipc.clients[slot] = client;
	return 0;
}

static void broadcast(struct ipc_buf *b) {
	put(b, "\n");
	for (int i = 0; i < IPC_MAX_CLIENTS; i++) {
		struct ipc_client *client = ipc.clients[i];
		if (!client || !client->subscribed) {
			continue;
		}
		/* send() com MSG_DONTWAIT: um assinante lento perde o evento, não pára o Orbit */
		if (send(client->fd, b->data, b->len, MSG_DONTWAIT | MSG_NOSIGNAL) < 0 && errno != EAGAIN) {
			client_close(client);
		}
	}
}

static bool any_subscriber(void);

/* um evento solto, já em JSON (sem a quebra de linha): quem assina o recebe */
void orbit_ipc_emit(const char *json) {
	if (ipc.fd < 0 || !any_subscriber()) {
		return;
	}
	struct ipc_buf b = { 0 };
	put(&b, "%s", json);
	broadcast(&b);
	free(b.data);
}

static bool any_subscriber(void) {
	for (int i = 0; i < IPC_MAX_CLIENTS; i++) {
		if (ipc.clients[i] && ipc.clients[i]->subscribed) {
			return true;
		}
	}
	return false;
}

void orbit_ipc_view_event(struct orbit_view *view, const char *event) {
	if (ipc.fd < 0 || !any_subscriber()) {
		return;
	}
	struct ipc_buf b = { 0 };
	put(&b, "{\"evento\":");
	put_str(&b, event);
	put(&b, ",\"janela\":");
	put_view(&b, view);
	put(&b, "}");
	broadcast(&b);
	free(b.data);
}

/* Depois de cada arranjo: avisa o que mudou no foco e nos espaços. */
void orbit_ipc_sync(struct orbit_server *server) {
	if (ipc.fd < 0) {
		return;
	}
	bool listening = any_subscriber();
	if (ipc.areas != server->areas) {
		ipc.areas = server->areas;
		if (listening) {
			struct ipc_buf b = { 0 };
			put(&b, "{\"evento\":\"areas\",\"areas\":%d}", server->areas);
			broadcast(&b);
			free(b.data);
		}
	}
	uint32_t focused = server->focused && server->focused->mapped ? server->focused->id : 0;
	if (focused != ipc.focused_id) {
		ipc.focused_id = focused;
		if (listening) {
			struct ipc_buf b = { 0 };
			if (focused) {
				put(&b, "{\"evento\":\"foco\",\"janela\":");
				put_view(&b, server->focused);
				put(&b, "}");
			} else {
				put(&b, "{\"evento\":\"foco\",\"janela\":null}");
			}
			broadcast(&b);
			free(b.data);
		}
	}
	orbit_mode_follow(server);
	struct orbit_output *output;
	wl_list_for_each(output, &server->outputs, link) {
		int i;
		for (i = 0; i < ipc.ntags; i++) {
			if (!strcmp(ipc.tag_names[i], output->wlr->name)) {
				break;
			}
		}
		if (i == ipc.ntags) {
			if (ipc.ntags >= 16) {
				continue;
			}
			snprintf(ipc.tag_names[i], sizeof(ipc.tag_names[i]), "%s", output->wlr->name);
			ipc.tags[i] = -1;
			ipc.modes[i] = -1;
			ipc.ntags++;
		}
		if (ipc.modes[i] != output->mode) {
			ipc.modes[i] = output->mode;
			if (listening) {
				struct ipc_buf b = { 0 };
				put(&b, "{\"evento\":\"modo\",\"saida\":");
				put_str(&b, output->wlr->name);
				put(&b, ",\"modo\":\"%s\"}", orbit_mode_name(output->mode));
				broadcast(&b);
				free(b.data);
			}
		}
		if (ipc.tags[i] == output->tag) {
			continue;
		}
		ipc.tags[i] = output->tag;
		if (listening) {
			struct ipc_buf b = { 0 };
			put(&b, "{\"evento\":\"espaco\",\"saida\":");
			put_str(&b, output->wlr->name);
			put(&b, ",\"espaco\":%d}", output->tag + 1);
			broadcast(&b);
			free(b.data);
		}
	}
}

bool orbit_ipc_bind(struct orbit_server *server, const char *wayland_display) {
	ipc.server = server;
	const char *path = getenv("ORBIT_SOCK");
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	if (path && *path) {
		snprintf(ipc.path, sizeof(ipc.path), "%s", path);
	} else if (runtime) {
		snprintf(ipc.path, sizeof(ipc.path), "%s/orbit.%s.sock", runtime, wayland_display);
	} else {
		wlr_log(WLR_ERROR, "orbit-msg: sem XDG_RUNTIME_DIR, o socket fica desligado");
		return false;
	}
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd < 0) {
		wlr_log(WLR_ERROR, "orbit-msg: socket falhou");
		return false;
	}
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", ipc.path);
	unlink(ipc.path);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 8) < 0) {
		wlr_log(WLR_ERROR, "orbit-msg: não deu para abrir %s", ipc.path);
		close(fd);
		return false;
	}
	if (!wl_event_loop_add_fd(wl_display_get_event_loop(server->display), fd, WL_EVENT_READABLE,
			listener_readable, NULL)) {
		close(fd);
		return false;
	}
	ipc.fd = fd;
	setenv("ORBIT_SOCK", ipc.path, 1);
	wlr_log(WLR_INFO, "orbit-msg em %s", ipc.path);
	return true;
}

void orbit_ipc_finish(void) {
	if (ipc.fd >= 0) {
		close(ipc.fd);
		unlink(ipc.path);
		ipc.fd = -1;
	}
}
