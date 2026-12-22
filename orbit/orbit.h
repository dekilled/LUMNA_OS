#ifndef ORBIT_H
#define ORBIT_H

#define _POSIX_C_SOURCE 200809L /* o strdup (clip.c) é de 2008: com 200112L ele ficava sem declaração */

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/config.h>
#include <wlr/version.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <xkbcommon/xkbcommon.h>
#include "nested.h"

/* Tecto das listas em stack. O tamanho é de compilação; o aviso é em runtime. */
#define ORBIT_MAX_VIEWS 64
#define ORBIT_GAP_DEFAULT 8
#define ORBIT_GAP_MAX 64
#define ORBIT_MASTER_DEFAULT 56
#define ORBIT_MASTER_MIN 40
#define ORBIT_MASTER_MAX 70
#define ORBIT_PHONE_SCALE_DEFAULT 2.0f
#define ORBIT_CMD_LEN 192
#define ORBIT_MAX_BINDS 48
#define ORBIT_BORDER_DEFAULT 1
#define ORBIT_BAR_DEFAULT 54 /* a barra de título que o Orbit desenha (px); como a dos apps do LUMNA */
#define ORBIT_BAR_MAX 120
#define ORBIT_BORDER_MAX 8
#define ORBIT_ANIM_DEFAULT 120
#define ORBIT_ANIM_MAX 400
#define ORBIT_TAGS 3 /* no máximo, os espaços numerados do Desktop; Gaming e Mídia têm um espaço cada logo depois */
#define ORBIT_MODES 3
enum { ORBIT_MODE_DESKTOP, ORBIT_MODE_GAMING, ORBIT_MODE_MEDIA };

/*
 * Registos do binário em português. O wlroots continua a escrever os dele
 * em inglês; os nossos wlr_log não misturam os dois.
 */

struct wlr_backend;
struct wlr_renderer;
struct wlr_allocator;
struct wlr_input_device;
struct wlr_surface;

struct orbit_view;
struct orbit_output;
struct orbit_server;
struct orbit_layer;
struct wlr_layer_shell_v1;
struct wlr_foreign_toplevel_manager_v1;
struct wlr_compositor;
struct wlr_xwayland;
struct wlr_xwayland_surface;
struct wlr_foreign_toplevel_handle_v1;
struct wlr_session_lock_manager_v1;
struct wlr_idle_inhibit_manager_v1;
struct wlr_idle_notifier_v1;
struct wlr_gamma_control_manager_v1;
struct wlr_output_manager_v1;
struct wlr_output_power_manager_v1;
struct wlr_output;

enum orbit_node_kind {
	ORBIT_NODE_VIEW = 0,
	ORBIT_NODE_LAYER = 1,
	ORBIT_NODE_XOR = 2, /* menu/dica de um app X11 (override-redirect): só aparece, sem foco nem arranjo */
};

/* Igual a zwlr_layer_shell_v1_layer. A ordem da cena segue estes índices. */
enum {
	ORBIT_LAYER_BACKGROUND = 0,
	ORBIT_LAYER_BOTTOM = 1,
	ORBIT_LAYER_TOP = 2,
	ORBIT_LAYER_OVERLAY = 3,
	ORBIT_LAYER_COUNT = 4,
};

enum orbit_cursor_mode {
	ORBIT_CURSOR_PASSTHROUGH,
	ORBIT_CURSOR_MOVE,
	ORBIT_CURSOR_RESIZE,
	ORBIT_CURSOR_GESTURE,
};

enum orbit_layout {
	ORBIT_LAYOUT_FREE, /* o desktop de janelas livres (o de fábrica); o telemóvel fica em mosaico */
	ORBIT_LAYOUT_MASTER,
	ORBIT_LAYOUT_MONOCLE,
	ORBIT_LAYOUT_SPIRAL,
	ORBIT_LAYOUT_DWINDLE,
};

enum orbit_action {
	ORBIT_QUIT,
	ORBIT_TERMINAL,
	ORBIT_CLOSE,
	ORBIT_FLOAT,
	ORBIT_FULLSCREEN,
	ORBIT_SPLIT,
	ORBIT_FOCUS_NEXT,
	ORBIT_FOCUS_PREV,
	ORBIT_MASTER_SHRINK,
	ORBIT_MASTER_GROW,
	ORBIT_OUTPUT_LEFT,
	ORBIT_OUTPUT_RIGHT,
	ORBIT_TAG,
	ORBIT_MOVE_TAG,
	ORBIT_TAG_PREV, /* Ctrl+Alt+setas: o espaço do lado (só no Desktop) */
	ORBIT_TAG_NEXT,
	ORBIT_SCREENSHOT,
	ORBIT_SCREENSHOT_FULL, /* a tela inteira, direto para a prévia (Shift+Print) */
	ORBIT_RECORD,          /* escolher e gravar a tela (Ctrl+Print) */
	ORBIT_VOLUME_UP,
	ORBIT_VOLUME_DOWN,
	ORBIT_BRIGHTNESS_UP,
	ORBIT_BRIGHTNESS_DOWN,
	ORBIT_CYCLE,      /* Alt+Tab: a janela usada antes (segurando o Alt, as outras) */
	ORBIT_CYCLE_BACK, /* Alt+Shift+Tab: ao contrário */
	ORBIT_MINIMIZE,
	ORBIT_TOGGLE_BAR, /* põe ou tira a barra de título do Orbit na janela em foco (para o app que abre sem barra) */
	ORBIT_SNAP_LEFT,  /* Super+setas: encaixar, maximizar, desfazer */
	ORBIT_SNAP_RIGHT,
	ORBIT_SNAP_UP,
	ORBIT_SNAP_DOWN,
	ORBIT_LAUNCHER,   /* abrir ou fechar o lançador (o Super sozinho) */
	ORBIT_MEDIA_MENU, /* Super+M: o seletor de serviços, só no modo Mídia */
	ORBIT_EMMA,       /* Super+A: o painel da Emma (de novo, fecha) */
	ORBIT_EMMA_MIC,   /* Super+Shift+A: ligar (ou encerrar) o microfone da Emma */
	ORBIT_TASKS,      /* Ctrl+Shift+Esc: o gerenciador de processos, por cima de tudo (nenhum app engole este atalho) */
	ORBIT_POWER_BUTTON, /* o botão de ligar (XF86PowerOff): o que o Painel (Energia) escolheu */
	ORBIT_SWAP_OUTPUTS, /* trocar os espaços de trabalho entre as telas */
	ORBIT_MODE,       /* o modo seguinte do desktop (Desktop, Gaming, Mídia) */
	ORBIT_MODE_PREV,
	ORBIT_HOST_FULLSCREEN, /* aninhado: a janela do Orbit em tela cheia (ou de volta) */
};

struct orbit_bind {
	uint32_t mods;
	xkb_keysym_t sym;
	enum orbit_action action;
	int arg;
};

/* entrada.ini (~/.config/lumna): o que o Painel mexe em Teclado e Mouse. -1 em um número: não mexer */
struct orbit_input_config {
	char layout[128], variant[128], options[256], model[64];
	int repeat_rate, repeat_delay;
	int numlock; /* o NumLock começa ligado (padrão 1; entrada.ini [teclado] numlock=0 desliga) */
	struct {
		int left_handed;       /* botão primário no direito */
		double speed;          /* -1 a 1 */
		int profile;           /* 0 adaptativo, 1 plano */
		int natural_scroll;
	} mouse;
	struct {
		int tap, natural_scroll, left_handed, disable_while_typing;
		double speed;
		int profile;
	} touchpad;
};

/* como os monitores se arranjam (disposicao.ini; orbit-msg disposicao): a ordem é a do arquivo */
enum orbit_disposicao { ORBIT_DISP_ESTENDER, ORBIT_DISP_ESPELHAR, ORBIT_DISP_ESQUERDA, ORBIT_DISP_DIREITA, ORBIT_DISP_COUNT };

#define ORBIT_MAX_SCREEN_CFG 16
/* telas.ini: uma seção por saída ([DP-1]) */
struct orbit_screen_config {
	char name[64];
	int enabled;                   /* -1 não mexer, 0 desligada, 1 ligada */
	int width, height, hz;         /* 0: o modo preferido */
	double scale;                  /* 0: o padrão */
	int rotation;                  /* 0, 90, 180, 270 */
	bool has_pos;
	int x, y;
	bool primary;                  /* a tela principal que a pessoa marcou no Painel (principal=1) */
};

struct orbit_pointer {
	struct wl_list link;
	struct orbit_server *server;
	struct wlr_input_device *device;
	struct wl_listener destroy;
	bool touchpad;
};

/* De onde veio a última entrada de uma pessoa (não conta o teclado virtual, que pode ser o teclado na tela). */
enum { ORBIT_INPUT_TECLADO, ORBIT_INPUT_MOUSE, ORBIT_INPUT_TOQUE };

struct orbit_server {
	struct wl_display *display;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_output_layout *layout;
	struct wlr_scene_output_layout *scene_layout;
	struct wl_listener new_output;
	struct wl_list outputs;

	struct wlr_xdg_shell *xdg_shell;
	struct wl_listener new_xdg_toplevel;
	struct wlr_xwayland *xwayland; /* o servidor X11 (sob demanda); NULL sem XWayland */
	struct wl_listener xwl_new_surface;
	struct wl_listener xwl_ready;
	struct wlr_xdg_decoration_manager_v1 *deco_mgr; /* a barra de título que o Orbit desenha (deco.c) */
	struct wl_listener new_deco;
	char bar_list[256]; /* orbit.ini [geral] com_barra: app_ids (separados por vírgula) que ganham a barra do Orbit mesmo sem falar o xdg-decoration */
	int bar_h;                 /* a altura da barra de título, em px (0: o Orbit não desenha barras) */
	uint32_t bar_click_time;   /* o último aperto numa barra (o duplo clique maximiza) */
	struct orbit_view *bar_click_view;
	struct orbit_view *bar_pending; /* apertou a barra de uma janela maximizada/encaixada: só começa a arrastar (e a soltá-la) quando o mouse andar */
	double bar_pending_x, bar_pending_y;
	struct wl_listener new_xdg_popup;
	struct wl_list views;

	struct wlr_layer_shell_v1 *layer_shell;
	struct wl_listener new_layer_surface;
	struct wl_list layers;
	struct orbit_layer *exclusive_layer;
	struct wlr_scene_tree *layer_tree[ORBIT_LAYER_COUNT];
	struct wlr_scene_tree *tile_tree;
	struct wlr_scene_tree *full_tree; /* janelas em ecrã inteiro: por cima da barra e da dock, por baixo do overlay */
	struct wlr_scene_tree *cortina_tree; /* a cortina preta do login (cortina.c): por cima de tudo, até a abertura de cada tela aparecer */
	struct wl_event_source *cortina_timer;
	bool cortina_ativa;
	struct wlr_scene_tree *lock_tree;

	struct wlr_foreign_toplevel_manager_v1 *foreign_manager;
	struct wlr_session_lock_manager_v1 *session_manager;
	struct wl_listener new_lock;
	void *session_lock;
	bool session_locked;
	int last_input; /* ORBIT_INPUT_*: de onde veio a última entrada real (o teclado na tela decide se abre por aí) */
	struct wlr_idle_inhibit_manager_v1 *idle_inhibit;
	struct wlr_idle_notifier_v1 *idle_notifier;
	struct wl_listener new_inhibitor;
	struct wl_list inhibitors;
	struct wlr_gamma_control_manager_v1 *gamma_manager;
	struct wl_listener gamma_set;
	struct wlr_output_manager_v1 *output_manager;
	struct wl_listener output_apply;
	struct wlr_output_power_manager_v1 *output_power; /* ligar e desligar a tela (DPMS): o lumna-ocioso apaga o monitor parado */
	struct wl_listener output_power_set_mode;
	struct wl_listener output_test;

	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *cursor_mgr;
	struct wl_listener cursor_motion;
	struct wl_listener cursor_motion_absolute;
	struct wl_listener cursor_button;
	struct wl_listener cursor_axis;
	struct wl_listener cursor_frame;
	struct wl_listener touch_down;
	struct wl_listener touch_motion;
	struct wl_listener touch_up;
	struct wl_listener touch_cancel;
	struct wl_listener touch_frame;

	struct wlr_seat *seat;
	struct wl_listener new_input;
	struct wl_listener request_cursor;
	struct wl_listener request_set_selection;
	struct wl_listener request_start_drag;  /* arrastar e soltar (arraste.c) */
	struct wl_listener start_drag;
	struct wlr_scene_tree *drag_tree;       /* o ícone do arraste: por cima de tudo */
	double touch_x, touch_y;                /* onde o último dedo mexido está (para o ícone do arraste) */
	struct wlr_surface *ptr_surface;        /* a superfície onde o ponteiro entrou por último, e onde ela começa no layout: com um botão */
	double ptr_ox, ptr_oy;                  /* apertado o foco fica nela até soltar (o "grab implícito"), mesmo com o ponteiro fora */
	struct wl_list keyboards;
	struct wl_list touches;
	struct wl_list pointers;       /* os mouses e touchpads (entrada.c) */
	struct orbit_input_config input;
	struct orbit_screen_config screens[ORBIT_MAX_SCREEN_CFG];
	int nscreens;
	int disposicao;                /* enum orbit_disposicao */
	struct wl_list off_outputs;    /* as saídas desligadas pelo Painel (telas.c): fora do layout e das contas */

	enum orbit_cursor_mode cursor_mode;
	struct orbit_view *grabbed;
	struct orbit_view *focused;
	struct orbit_view *split_top;
	struct orbit_view *split_bottom;
	double grab_x, grab_y;
	int grab_gx, grab_gy;
	int grab_w, grab_h;     /* o tamanho ao começar a mudá-lo */
	uint32_t resize_edges;
	int snap_pending;       /* a arrastar, perto da borda: um ORBIT_SNAP_* (a janela vai para esse encaixe ao soltar) ou ORBIT_SNAP_MAXIMIZAR */
	bool snap_resizing;     /* mudando o tamanho de janelas encaixadas: arrastar a divisa entre elas mexe nas proporções da tela */
	uint32_t snap_resize_edges; /* a(s) borda(s) da divisa que se arrasta (WLR_EDGE_*) */
	struct wlr_scene_rect *snap_rects[10]; /* a prévia do encaixe: as duas metades (a do alvo cheia, a outra só no contorno) */
	int master_pct;
	int gap;
	float phone_scale;
	enum orbit_layout arrangement;
	float background[4];
	char terminal[ORBIT_CMD_LEN];
	char screenshot[ORBIT_CMD_LEN];
	char screenshot_full[ORBIT_CMD_LEN];
	char record[ORBIT_CMD_LEN];
	char volume_up[ORBIT_CMD_LEN];
	char volume_down[ORBIT_CMD_LEN];
	char brightness_up[ORBIT_CMD_LEN];
	char brightness_down[ORBIT_CMD_LEN];
	char mode_osd[ORBIT_CMD_LEN]; /* o seletor que aparece ao trocar de modo */
	char alttab_cmd[ORBIT_CMD_LEN];   /* o painel do Alt+Tab (orbit.ini [geral] alttab = ...): abre no primeiro Alt+Tab com duas janelas ou mais */
	char mode_carousel[ORBIT_CMD_LEN]; /* o carrossel de modos (troca = carrossel no modos.ini): aparece enquanto o Super está apertado */
	bool carousel_open;               /* o carrossel está aberto: o Super+Tab move o alvo e soltar o Super confirma */
	char carousel_output[32];         /* ...na saída com este nome... */
	int carousel_target;              /* ...com este modo em destaque */
	int carousel_end;                 /* como acabou o último: 0 aberto/nunca, 1 confirmado, 2 cancelado (o carrossel precisa saber para crescer ou esmaecer) */
	bool anim_windows;                /* animacoes.ini [geral] janelas = sim|nao: abrir e fechar janelas animados */
	int wanim_opens, wanim_closes;    /* quantas janelas animaram ao abrir e ao fechar (para os testes) */
	struct wl_event_source *win_timer;
	struct orbit_ghost *ghosts[8];    /* as imagens de janelas que acabaram de fechar e estão esmaecendo */
	int nghosts;
	bool anim_off;                    /* animacoes.ini [geral] deslize = nao: nada desliza (o Painel > Animações grava) */
	int slide_dir;                    /* o lado do último deslize (+1 conteúdo para a esquerda, -1 para a direita; para os testes) */
	int slide_count;                  /* quantas trocas de espaço/modo deslizaram (para os testes; o carrossel troca sem deslizar) */
	bool mode_instant;                /* a troca de modo em curso vem do carrossel: sem deslizar e sem o seletor antigo (o carrossel já fez o efeito) */
	struct orbit_output *mode_osd_output; /* o seletor está aberto nesta saída... */
	uint32_t mode_osd_until;              /* ...até este instante (ms): um Super+Tab dentro disso vai para o próximo modo */
	int areas;                    /* quantos espaços do Desktop estão ligados (1 a ORBIT_TAGS) */
	int mode_boot;                /* o modo da primeira saída ao ligar */
	bool mode_booted;
	char launcher[ORBIT_CMD_LEN];
	char media_menu[ORBIT_CMD_LEN]; /* o seletor de serviços da Mídia */
	char emma[ORBIT_CMD_LEN];       /* abre ou fecha o painel da Emma */
	char emma_mic[ORBIT_CMD_LEN];   /* liga o microfone da Emma (lumna-emma ouvir) */
	char tasks[ORBIT_CMD_LEN];      /* abre ou fecha o gerenciador de processos (lumna-processos) */
	char power_button[ORBIT_CMD_LEN]; /* o que fazer com o botão de ligar (lumna-botao-ligar) */
	struct wlr_output *nested_output; /* aninhado: a saída que é uma janela do compositor de fora */
	bool host_fullscreen, host_fullscreen_cfg; /* a janela dele em tela cheia (agora, e [geral] tela_cheia = sim) */
	int host_telas_cfg;             /* [geral] telas_de_fora: 0 = automático (uma janela por monitor de fora), N = N janelas */
	char host_principal[64];        /* [geral] tela_principal: pedaço do nome, fabricante ou modelo do monitor de fora que leva a saída principal */
	struct orbit_monitor_fora host_mon[ORBIT_MONITORES_FORA]; /* os monitores de fora, a principal primeiro */
	int host_mon_n;
	bool host_mon_lidos;
	int host_usadas;                /* quantas saídas-janela já ganharam o seu monitor */
	bool inhibit_host_shortcuts;    /* aninhado: pede ao Wayland de fora que deixe os atalhos (o Super) com o Orbit */
	bool super_tap;          /* o Super foi carregado sozinho (soltar abre o lançador) */
	uint32_t binds_paused_until; /* o Painel está a gravar um atalho: as teclas vão para ele (ms) */
	/* o Alt+Tab em curso: a lista pela ordem de uso, fixa até soltar o modificador */
	bool cycling;
	uint32_t cycle_mods;
	int cycle_n, cycle_i;
	uint32_t cycle_ids[64];
	uint32_t cycle_orig;     /* a janela com foco quando o Alt+Tab começou (o Esc volta para ela) */
	bool cycle_ui;           /* o painel do Alt+Tab está aberto */
	int cycle_end;           /* como acabou o último: 0 aberto/nunca, 1 soltou o Alt, 2 Esc */
	int cycle_tag;           /* o espaço (0...) da lista */
	char cycle_output[32];   /* a saída onde o painel aparece */
	uint32_t focus_seq;
	int config_watch;
	struct orbit_bind binds[ORBIT_MAX_BINDS];
	int nbinds;
	bool phone_split;
	int border_px;
	float border_color[4];
	int anim_ms;
	struct wl_event_source *slide_timer;
	int gesture;
	bool gesture_done;
	double gesture_x, gesture_y;
	struct orbit_output *gesture_output;
	uint32_t next_view_id;
	bool virtual_touch;
};

/* Os encaixes de uma janela livre: as metades (altura inteira) e os quatro cantos (um quarto da tela). */
enum {
	ORBIT_SNAP_NONE = 0,
	ORBIT_SNAP_E = 1,  /* metade da esquerda */
	ORBIT_SNAP_D = 2,  /* metade da direita */
	ORBIT_SNAP_NE = 3, /* canto de cima, à esquerda */
	ORBIT_SNAP_SE = 4, /* canto de baixo, à esquerda */
	ORBIT_SNAP_ND = 5, /* canto de cima, à direita */
	ORBIT_SNAP_SD = 6, /* canto de baixo, à direita */
	ORBIT_SNAP_MAXIMIZAR = 7, /* só no arrasto: soltar aqui maximiza */
};

struct orbit_output {
	struct wl_list link;
	/* onde ficam as divisas dos encaixes desta tela (fração da área útil; 0: o meio). Voltam ao meio quando não há janela encaixada */
	float snap_x;  /* a divisa vertical entre a coluna da esquerda e a da direita */
	float snap_yl; /* a divisa horizontal da coluna da esquerda (o canto de cima e o de baixo) */
	float snap_yr; /* a mesma, na da direita */
	bool off; /* desligada pelo Painel: está em server->off_outputs */
	struct orbit_server *server;
	struct wlr_output *wlr;
	struct wlr_scene_rect *bg;
	struct wl_listener frame;
	struct wl_listener request_state;
	struct wl_listener destroy;
	int tag;
	int desktop_tag; /* o espaço numerado em que o Desktop estava */
	int shown_tag;   /* o espaço da última arrumação (a direção da troca vem da diferença) */
	int mode;        /* acompanha o espaço (mode.c) */
	bool warned_near;
	bool warned_cap;
	bool soft_off;                         /* aninhado: apagada (tela preta, sem janelas) em vez de desligada: uma janela de fora não se desliga */
	struct wlr_scene_rect *blank;          /* o preto que cobre a saída apagada */
	struct wlr_scene_rect *cortina;        /* o preto do login que cobre esta saída até a abertura aparecer (cortina.c) */
	int nat_x, nat_y;                      /* onde a saída fica quando estendida (o espelhado e o "só um lado" mexem na posição) */
	const struct orbit_monitor_fora *host; /* aninhado: o monitor de fora que esta janela cobre */
	bool host_fs;                          /* esta janela está em tela cheia lá fora */
};

struct orbit_winanim; /* winanim.c */
struct orbit_ghost;

struct orbit_view {
	enum orbit_node_kind kind;
	uint32_t id; /* o do orbit-msg, nunca reaproveitado */
	struct wl_list link;
	struct orbit_server *server;
	struct orbit_output *output;
	struct wlr_xdg_toplevel *toplevel; /* NULL numa janela X11 */
	struct wlr_xwayland_surface *xsurface; /* só numa janela X11 (xwl.c) */
	bool xwl_assoc;
	bool game; /* a janela é de um jogo (jogo.c): no Gaming ela manda na tela, e a Steam não a tira da frente */
	struct wl_listener xwl_associate, xwl_dissociate, xwl_set_title, xwl_set_class, request_configure_x, request_activate_x;
	struct wlr_scene_tree *scene_tree;
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	int x, y, w, h;
	int tag;
	bool floating;
	bool fullscreen;
	uint32_t focus_seq; /* quando teve o foco por último (o Alt+Tab vai por esta ordem) */
	int snap;        /* encaixada (ORBIT_SNAP_*), 0: livre */
	int fx, fy, fw, fh; /* onde e de que tamanho estava livre (para voltar ao soltar o encaixe) */
	struct wl_listener request_move;
	struct wl_listener request_resize;
	bool minimized;  /* escondida até a dock (ou o foco) a trazer de volta */
	bool maximized;  /* ocupa a área útil da saída (sem a barra e a dock); as outras ficam por baixo */
	bool mapped;
	struct wlr_scene_rect *border;
	/* a barra de título do lado do servidor (deco.c): só nas janelas que usam o xdg-decoration e aceitam que o Orbit a desenhe */
	struct wlr_xdg_toplevel_decoration_v1 *xdg_deco;
	struct wl_listener deco_request_mode;
	struct wl_listener deco_destroy;
	bool ssd;                     /* o modo é "servidor desenha" */
	struct wl_listener xwl_set_decorations; /* X11: o app mudou o que quer da moldura (_MOTIF_WM_HINTS) */
	struct wl_listener xwl_commit;          /* X11: a superfície deu um quadro novo (o tamanho pode ter mudado: a barra acompanha) */
	struct wlr_scene_buffer *bar; /* a barra: filha da árvore da janela, acima da superfície */
	int bar_w;                    /* a largura (px lógicos) com que foi desenhada */
	float bar_scale;
	bool bar_focus, bar_max;
	int bar_hover;                /* qual botão está sob o cursor (enum orbit_deco_zone) */
	char bar_title[256];
	struct wlr_foreign_toplevel_handle_v1 *foreign;
	struct wlr_output *foreign_output;
	struct wl_listener foreign_activate;
	struct wl_listener foreign_close;
	struct wl_listener foreign_maximize;
	struct wl_listener foreign_fullscreen;
	struct wl_listener foreign_minimize;
	struct wl_listener request_maximize;
	struct wl_listener request_fullscreen;
	struct wl_listener request_minimize;
	struct orbit_winanim *wanim; /* a animação de abrir em curso (winanim.c) */
	uint32_t wanim_pending;      /* quer abrir animada mas as imagens ainda não chegaram: a hora em que pediu (ms) */
	bool placed;
	bool sliding;
	int slide_x, slide_y;
	int slide_from_x, slide_from_y;
	int slide_to_x, slide_to_y;
	uint32_t slide_start;
	uint32_t slide_span; /* duração do movimento atual (ms) */
	bool leaving;        /* saindo de cena na troca de espaço: some quando chegar */
	bool clipped;        /* a troca de espaço corta a janela na borda da sua saída (senão ela aparece no monitor do lado) */
	int enter_dx;        /* entrando na troca de espaço: começa deslocado, na horizontal */
	/* o último configure mandado por place(): só se manda outro quando algo muda (cada configure
	 * faz o app redesenhar e responder; mandá-los sem mudança era um ciclo sem fim) */
	bool cfg_valid;
	int cfg_w, cfg_h;
	bool cfg_full, cfg_max;
	uint32_t cfg_tiled;
};

struct wlr_layer_surface_v1;
struct wlr_scene_layer_surface_v1;

struct orbit_layer {
	enum orbit_node_kind kind;
	struct wl_list link;
	struct orbit_server *server;
	struct wlr_layer_surface_v1 *surface;
	struct wlr_scene_layer_surface_v1 *scene;
	struct wl_listener map;
	struct wl_listener unmap;
	struct wl_listener commit;
	struct wl_listener destroy;
	struct wl_listener new_popup;
	struct wl_listener scene_destroy; /* a cena pode ir antes da camada: esquecê-la */
	struct wlr_scene_tree *holder;    /* a caixa da cena da camada: desligá-la esconde a camada sem brigar com o wlroots, que liga e desliga a cena ao mapear */
};

struct orbit_keyboard {
	struct wl_list link;
	struct orbit_server *server;
	struct wlr_keyboard *wlr_keyboard;
	bool numlock_mexeu; /* o usuário apertou NumLock neste teclado: a partir daí o estado é dele */
	bool numlock_done; /* o NumLock já foi ligado neste teclado (não brigo com quem o desliga depois) */
	bool shared; /* usa o mapa do Orbit (o Painel muda); o teclado virtual traz o dele */
	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
};

struct orbit_touch {
	struct wl_list link;
	struct orbit_server *server;
	struct wlr_input_device *device;
	struct wl_listener destroy;
};

struct orbit_popup {
	struct orbit_server *server;
	struct orbit_view *parent_view;
	struct wlr_xdg_popup *xdg_popup;
	struct wl_listener commit;
	struct wl_listener destroy;
};

bool output_is_phone(struct wlr_output *output);
struct orbit_output *output_from_wlr(struct orbit_server *server, struct wlr_output *wlr);
struct orbit_output *output_at(struct orbit_server *server, double lx, double ly);
struct orbit_output *cursor_output(struct orbit_server *server);
/* a tela ao lado (dir -1 esquerda, 1 direita); saltar_ilhas ignora as que estão em Gaming ou Mídia */
struct orbit_output *adjacent_output(struct orbit_server *server, struct orbit_output *from, int dir, bool saltar_ilhas);
void orbit_outputs_bind(struct orbit_server *server);

void orbit_views_bind(struct orbit_server *server);
void orbit_view_set_maximized(struct orbit_view *view, bool on);
void orbit_view_set_minimized(struct orbit_view *view, bool on);
void orbit_view_set_fullscreen(struct orbit_view *view, bool on);
/* o que muda entre uma janela Wayland (xdg) e uma X11 (XWayland): o resto do Orbit só usa estas */
const char *orbit_view_app_id(const struct orbit_view *view);   /* o app_id (X11: a classe); nunca NULL */
const char *orbit_view_title(const struct orbit_view *view);    /* nunca NULL */
struct wlr_surface *orbit_view_surface(const struct orbit_view *view);
bool orbit_view_ready(const struct orbit_view *view);           /* já pode receber configure */
void orbit_view_close(struct orbit_view *view);
void orbit_view_set_activated(struct orbit_view *view, bool on);
void orbit_view_set_size(struct orbit_view *view, int w, int h);
void orbit_view_set_state(struct orbit_view *view, bool fullscreen, bool maximized, uint32_t tiled);
void orbit_view_set_resizing(struct orbit_view *view, bool on);
void orbit_view_reconfigure(struct orbit_view *view);           /* manda de novo o estado de agora */
struct wlr_box orbit_view_client_box(struct orbit_view *view);  /* a geometria da janela dentro da superfície */
bool orbit_xwl_steam_game(const struct orbit_view *view); /* a janela X11 é de um jogo (o mesmo que view->game, calculado ao mapear) */
/* jogo.c: a janela é de um jogo (marca da Steam ou do LUMNA no ambiente do processo, ou aberto pelo Lutris/Heroic) */
bool orbit_view_detect_game(const struct orbit_view *view);
bool orbit_pid_is_game(pid_t pid);
void orbit_xwl_sync_pos(struct orbit_view *view, int x, int y); /* a posição da janela X11 na tela (só com XWayland) */
void orbit_view_map(struct orbit_view *view);
void orbit_view_unmap(struct orbit_view *view);
void orbit_view_release(struct orbit_view *view);               /* o fim do destroy (Wayland e X11) */
bool orbit_xwayland_bind(struct orbit_server *server, struct wlr_compositor *compositor);
void orbit_xwayland_finish(struct orbit_server *server);
void orbit_focus(struct orbit_view *view);
void orbit_unfocus(struct orbit_server *server);
void focus_top(struct orbit_server *server, struct orbit_output *output);
struct orbit_view *view_at(struct orbit_server *server, double lx, double ly,
	struct wlr_surface **surface, double *sx, double *sy);

void orbit_arrange(struct orbit_server *server);
void orbit_focus_step(struct orbit_server *server, int dir);
void orbit_split_release(struct orbit_server *server, struct orbit_view *view);
void phone_on_map(struct orbit_server *server, struct orbit_view *view, struct orbit_view *prev);

void orbit_input_bind(struct orbit_server *server);
void orbit_seat_capabilities(struct orbit_server *server);
void orbit_keyboard_add(struct orbit_server *server, struct wlr_keyboard *keyboard, bool shared);
bool orbit_gesture_begin(struct orbit_server *server, double lx, double ly);
void orbit_gesture_motion(struct orbit_server *server, double lx, double ly);
void orbit_gesture_end(struct orbit_server *server);

void orbit_touch_bind(struct orbit_server *server);
void orbit_touch_down(struct orbit_server *server, uint32_t time, int32_t id, double lx, double ly);
void orbit_touch_motion(struct orbit_server *server, uint32_t time, int32_t id, double lx, double ly);
/* arraste.c */
void orbit_dnd_bind(struct orbit_server *server);
void orbit_dnd_move(struct orbit_server *server);
bool orbit_dnd_touch_motion(struct orbit_server *server, uint32_t time, int32_t id, double lx, double ly, double *ox, double *oy);
/* para os testes (orbit-msg mouse): o ponteiro vai para lá e o botão desce ou sobe como se viessem de um mouse */
void orbit_pointer_warp(struct orbit_server *server, double x, double y);
void orbit_pointer_button(struct orbit_server *server, uint32_t time, uint32_t button, enum wl_pointer_button_state state);
void orbit_pointer_scroll(struct orbit_server *server, uint32_t time, double delta);
void orbit_touch_up(struct orbit_server *server, uint32_t time, int32_t id);
void orbit_touch_frame(struct orbit_server *server);

bool orbit_im_bind(struct orbit_server *server);
/* protocolos.c: primary-selection, data-control, cursor-shape, xdg-activation, relative-pointer e pointer-constraints */
struct wlr_pointer_motion_event;
bool orbit_protocols_bind(struct orbit_server *server);
bool orbit_pointer_motion(struct orbit_server *server, struct wlr_pointer_motion_event *event);
void orbit_pointer_confine(struct orbit_server *server);
bool orbit_im_forward_key(struct orbit_server *server, struct wlr_keyboard *keyboard,
	struct wlr_keyboard_key_event *event);
bool orbit_im_forward_modifiers(struct orbit_server *server, struct wlr_keyboard *keyboard);

bool orbit_ipc_bind(struct orbit_server *server, const char *wayland_display);
void orbit_ipc_finish(void);
void orbit_ipc_sync(struct orbit_server *server);
void orbit_ipc_view_event(struct orbit_view *view, const char *event);
void orbit_xkb_prepare(struct orbit_server *server);
/* entrada.c: lê entrada.ini, refaz o mapa do teclado e reaplica a repetição e os ajustes do ponteiro */
void orbit_input_config_load(struct orbit_server *server);
void orbit_input_apply(struct orbit_server *server);
void orbit_input_fake_keyboards(struct orbit_server *server, int n);
void orbit_numlock_guarda(struct orbit_keyboard *k, const xkb_keysym_t *syms, int n);
void orbit_input_test_zerar(struct orbit_server *server, int idx);
void orbit_pointer_add(struct orbit_server *server, struct wlr_input_device *device);
const char *orbit_input_layout_name(struct orbit_server *server);
int orbit_input_describe(struct orbit_server *server, void (*cb)(void *ctx, const char *name, const char *kind, bool configurable), void *ctx);
/* o ~/.config/lumna (XDG_CONFIG_HOME/lumna), de onde o Painel manda entrada.ini, telas.ini e modos.ini */
bool orbit_lumna_dir(char *dest, size_t n);
/* telas.c: telas.ini; aplica o modo, a escala, a rotação, a posição e liga ou desliga */
void orbit_output_release(struct orbit_server *server, struct orbit_output *output, bool close_layers);
void orbit_screens_config_load(struct orbit_server *server);
void orbit_disposicao_config_load(struct orbit_server *server);
void orbit_disposicao_apply(struct orbit_server *server);
int orbit_disposicao_parse(const char *text);
const char *orbit_disposicao_nome(int d);
struct orbit_output *orbit_output_primary(struct orbit_server *server);
bool orbit_output_is_primary(struct orbit_server *server, const struct orbit_output *output); /* a tela principal (a do monitor principal; sem isso, a mais à esquerda) */
void orbit_soft_off_refresh(struct orbit_server *server);
void orbit_screens_apply(struct orbit_server *server);
void orbit_screen_apply_one(struct orbit_server *server, struct orbit_output *output);
struct orbit_output *orbit_output_find_any(struct orbit_server *server, const char *name);
void orbit_xkb_finish(void);

/* Ao encerrar, o wlroots 0.19+ CONFERE (assert) que ninguém mais ouve os sinais dos objetos que ele destrói em wl_display_destroy: um ouvinte esquecido
 * derruba o Orbit com SIGABRT na saída (uma queda por login/logout, com core dump e atraso). Tira um ouvinte (uma vez só: seguro se nunca foi ligado). */
static inline void orbit_listener_off(struct wl_listener *l) {
	if (l->link.prev && l->link.next) {
		wl_list_remove(&l->link);
		l->link.prev = l->link.next = NULL;
	}
}
void orbit_foreign_finish(void);
void orbit_protocols_finish(void);
void orbit_im_finish(void);
void orbit_copiados_finish(void);
void orbit_clip_finish(void);

bool orbit_layers_bind(struct orbit_server *server);
struct wlr_box orbit_layer_usable(struct orbit_output *output, const struct wlr_box *full);
void orbit_layers_close_output(struct orbit_output *output);
/* numa tela de Gaming ou Mídia, as camadas do Desktop (papel de parede, widgets, barra, dock) não aparecem; o overlay (avisos, teclado, gerenciador) sim */
void orbit_layers_sync_hidden(struct orbit_server *server);
bool orbit_layer_is_keyboard_at(struct orbit_server *server, double lx, double ly);
void orbit_layer_offer_keyboard(struct wlr_surface *surface);

bool orbit_foreign_bind(struct orbit_server *server);
void orbit_foreign_map(struct orbit_view *view);
void orbit_foreign_sync(struct orbit_view *view);
void orbit_foreign_destroy(struct orbit_view *view);

bool orbit_session_bind(struct orbit_server *server);
void orbit_lock_configure(struct orbit_output *output);
void orbit_idle_activity(struct orbit_server *server);
void orbit_cursor_refocus(struct orbit_server *server);
void orbit_idle_describe(struct orbit_server *server, char *buf, size_t cap);
void orbit_idle_update(struct orbit_server *server);

bool orbit_manage_bind(struct orbit_server *server);
void orbit_outputs_publish(struct orbit_server *server);
void orbit_borders_sync(struct orbit_server *server);

/* ---- a barra de título (deco.c) ---- */
enum orbit_deco_zone { ORBIT_DECO_NONE = 0, ORBIT_DECO_BAR, ORBIT_DECO_MIN, ORBIT_DECO_MAX, ORBIT_DECO_CLOSE };
void orbit_deco_bind(struct orbit_server *server);
bool orbit_deco_quer_barra_x11(struct orbit_view *view); /* uma janela X11 quer a barra do Orbit? (pede a moldura inteira do gerenciador de janelas) */
bool orbit_deco_na_lista(struct orbit_view *view);       /* o app_id está em orbit.ini [geral] com_barra: o Orbit desenha a barra mesmo sem o protocolo */
void orbit_deco_forcar(struct orbit_view *view, int modo); /* -1 alterna, 0 tira, 1 põe a barra do Orbit nesta janela (orbit-msg barra) */
int orbit_deco_top(struct orbit_view *view); /* a altura que a barra ocupa em cima da janela (0: sem barra) */
void orbit_deco_update(struct orbit_view *view); /* redesenha o que mudou (título, foco, tamanho, botão sob o cursor) */
void orbit_deco_destroy(struct orbit_view *view);
void orbit_deco_pending_motion(struct orbit_server *server);
void orbit_deco_send_mode(struct orbit_view *view); /* manda ao cliente o modo (barra do Orbit ou do cliente) quando a superfície já pode receber */
struct orbit_view *orbit_deco_at(struct orbit_server *server, double lx, double ly, enum orbit_deco_zone *zone);
void orbit_deco_hover(struct orbit_server *server, struct orbit_view *view, enum orbit_deco_zone zone);
/* o aperto do botão esquerdo na barra: fecha, minimiza, maximiza, ou começa a arrastar */
void orbit_deco_press(struct orbit_server *server, struct orbit_view *view, enum orbit_deco_zone zone, uint32_t time);
void orbit_slide(struct orbit_view *view, int x, int y);
void orbit_view_move_now(struct orbit_view *view, int x, int y); /* no lugar, sem deslizar, e a janela X11 fica sabendo onde está */
void orbit_slide_stop(struct orbit_view *view);
void orbit_slide_unclip(struct orbit_view *view); /* tira o recorte de uma animação (a janela inteira volta a aparecer) */
void orbit_slide_leave(struct orbit_view *view, int dx);
void orbit_slide_enter(struct orbit_view *view, int dx);
void orbit_areas_set(struct orbit_server *server, int count);

bool orbit_keybinding(struct orbit_server *server, xkb_keysym_t sym, uint32_t mods);
bool orbit_action_named(struct orbit_server *server, const char *name);
void orbit_binds_reset(struct orbit_server *server);
bool orbit_bind_set(struct orbit_server *server, const char *action, const char *chord);

void orbit_config_load(struct orbit_server *server);
/* mode.c: Desktop, Gaming e Mídia */
const char *orbit_mode_name(int mode);
int orbit_mode_parse(const char *text);
void orbit_mode_follow(struct orbit_server *server);
void orbit_mode_sync_output(struct orbit_output *output);
/* uma saída em Gaming ou Mídia é uma ilha: as janelas dela não aparecem no Alt+Tab nem na dock, não saem
 * dela e nenhuma janela de outra saída entra nela. A ponte é só orbit_outputs_swap (trocar as telas). */
bool orbit_output_isolated(const struct orbit_output *output);
bool orbit_view_isolated(const struct orbit_view *view);
void orbit_view_adopt(struct orbit_server *server, struct orbit_view *view, struct orbit_output *to);
void orbit_mode_output_leaving(struct orbit_server *server, struct orbit_output *leaving, struct orbit_output *to);
bool orbit_activation_may_switch(const struct orbit_view *view);
void orbit_focus_visible(struct orbit_server *server);
/* onde abre uma janela nova: as da Mídia e dos jogos vão para a tela do modo delas; as outras não entram numa tela
 * em Gaming ou Mídia (vão para a de Desktop mais à mão), a não ser que seja a única */
struct orbit_output *orbit_output_for_new_view(struct orbit_server *server, const char *app_id);
bool orbit_app_is_gaming_shell(const char *app_id);
/*
 * Quem fica na frente numa tela de Gaming ou Mídia (só uma janela aparece por vez). No Gaming: a janela com o foco, se for desta tela; senão o jogo
 * (o último que teve o foco), senão a biblioteca, senão a última usada. Assim um clique no outro monitor ou uma janela da Steam que abre não tira o jogo da tela.
 */
struct orbit_view *orbit_kiosk_pick(struct orbit_server *server, struct orbit_output *output);
/* o jogo da tela de Gaming (o último que teve o foco), ou NULL */
struct orbit_view *orbit_output_game(struct orbit_server *server, struct orbit_output *output);
/* a janela pode pegar o foco sozinha (ao abrir, por pedido do app)? Não, se for de uma tela de Gaming com um jogo rodando e ela não for um jogo */
bool orbit_view_may_take_focus(struct orbit_view *view);
/* a tela de Gaming ficou sem janela nenhuma: a biblioteca volta (como a tela inicial de um console), no máximo uma vez a cada poucos segundos */
void orbit_mode_ensure_shell(struct orbit_server *server, struct orbit_output *output);
bool orbit_app_is_mode_shell(const char *app_id);
/* troca os espaços de trabalho (e as janelas deles) entre duas telas */
bool orbit_outputs_swap(struct orbit_server *server, struct orbit_output *a, struct orbit_output *b);
/* "trocar as telas" a partir de uma (a do cursor): com a vizinha, ou a única outra */
bool orbit_outputs_swap_from(struct orbit_server *server, struct orbit_output *from);
void orbit_mode_set(struct orbit_server *server, struct orbit_output *from, int mode);
void orbit_mode_step(struct orbit_server *server, int dir);
bool orbit_carousel_key(struct orbit_server *server, const xkb_keysym_t *syms, int n, bool pressed);
void orbit_carousel_end(struct orbit_server *server, uint32_t mods);
void orbit_carousel_confirm(struct orbit_server *server, int mode); /* mode < 0: o alvo */
void orbit_carousel_cancel(struct orbit_server *server);
void orbit_animations_config_load(struct orbit_server *server);
void orbit_win_anim_open(struct orbit_view *view);
void orbit_win_anim_close(struct orbit_view *view);
void orbit_win_anim_forget(struct orbit_view *view);
void orbit_win_anim_commit(struct orbit_view *view);
int orbit_anim_ms(const struct orbit_server *server); /* a duração dos deslizes: 0 quando desligados */
void orbit_ipc_emit(const char *json);
struct orbit_output *orbit_output_for_layer(struct orbit_server *server, const char *app_id);
void orbit_mode_cycle(struct orbit_server *server, struct orbit_output *from, int dir);
void orbit_mode_config_load(struct orbit_server *server);
void orbit_mode_init_output(struct orbit_server *server, struct orbit_output *output);
/* float.c: as janelas livres do desktop */
bool orbit_free_desktop(struct orbit_server *server, struct orbit_output *output);
void orbit_float_save(struct orbit_view *view);
void orbit_float_place_new(struct orbit_view *view);
void orbit_float_show(struct orbit_view *view);
void orbit_float_fit(struct orbit_server *server);
void orbit_view_set_output(struct orbit_view *view, struct orbit_output *dest, bool carry);
struct wlr_box orbit_snap_box(struct orbit_view *view, int snap);
struct wlr_box orbit_snap_box_output(struct orbit_output *output, int snap);
uint32_t orbit_snap_inner_edges(int snap);
void orbit_view_snap(struct orbit_view *view, int snap);
void orbit_snap_key(struct orbit_server *server, int dir);
void orbit_move_begin(struct orbit_server *server, struct orbit_view *view);
void orbit_move_motion(struct orbit_server *server);
void orbit_move_end(struct orbit_server *server);
void orbit_resize_begin(struct orbit_server *server, struct orbit_view *view, uint32_t edges);
void orbit_resize_motion(struct orbit_server *server);
void orbit_resize_end(struct orbit_server *server);
int orbit_float_edge_margin(struct orbit_view *view);
uint32_t orbit_float_edges_at(struct orbit_view *view, double lx, double ly);
const char *orbit_edges_cursor(uint32_t edges);
/* relê o orbit.ini e o atalhos.ini quando mudam (o Painel grava os atalhos) */
void orbit_config_watch(struct orbit_server *server);
/* o Super sozinho: chamado em cada tecla (carregar e soltar) */
bool orbit_keybinding_tap(struct orbit_server *server, xkb_keysym_t sym, bool pressed, uint32_t mods);
/* o Painel grava um atalho: os atalhos param uns segundos (ou até retomar) */
void orbit_binds_pause(struct orbit_server *server, bool on);
/* o modificador do Alt+Tab foi solto: acaba a volta */
void orbit_cycle_end(struct orbit_server *server, uint32_t mods);
bool orbit_cycle_key(struct orbit_server *server, const xkb_keysym_t *syms, int n, bool pressed); /* Esc cancela o Alt+Tab (true: ficou com a tecla) */
struct orbit_view *orbit_cycle_view(struct orbit_server *server, int i); /* a janela i da lista do Alt+Tab, ou NULL */

/* clip.c: Orbit aninhado: copiar e colar (texto) entre o compositor de fora e este */
void orbit_clip_ponte_iniciar(struct orbit_server *server, struct wl_display *remote);

/* copiados.c: o histórico dos últimos textos copiados (20) */
void orbit_copiados_iniciar(struct orbit_server *server);
char *orbit_copiados_lista(void); /* JSON; free() */
bool orbit_copiados_usar(int n);
void orbit_copiados_limpar(void);

/* aninhado: pôr a janela do Orbit em tela cheia no compositor de fora. modo: 0 sai, 1 entra, 2 alterna; false se não é aninhado ou não deu */
bool orbit_host_fullscreen(struct orbit_server *server, int modo);
bool orbit_host_fullscreen_one(struct orbit_server *server, struct orbit_output *output, bool ligar);
void orbit_host_prepare(struct orbit_server *server); /* antes do backend: uma janela por monitor de fora */


/* cortina.c: a cortina preta do login. Com ORBIT_CORTINA=1 (a sessão põe, se a abertura está ligada) cada saída nasce coberta de preto, por cima de tudo, e
 * a cortina de uma saída sai quando a camada "lumna-abertura" dela aparece (o primeiro quadro da abertura também é preto: sem emenda) ou, no mais tardar,
 * em ORBIT_CORTINA_MS (3000 por omissão): o desktop nunca aparece antes da animação. */
void orbit_cortina_iniciar(struct orbit_server *server);
void orbit_cortina_saida(struct orbit_server *server, struct orbit_output *output);
void orbit_cortina_tirar(struct orbit_server *server, struct orbit_output *output); /* output NULL: todas, e a cortina desliga */
bool orbit_cortina_ligada(struct orbit_server *server); /* alguma saída ainda está coberta */

#endif
