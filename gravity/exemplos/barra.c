/*
 * A topbar do desktop novo, em Gravity: o LUMNA e o modo à esquerda, as áreas de trabalho ao
 * meio, e à direita Wi-Fi, som, Bluetooth, o sino dos avisos e o relógio. Cada um abre o seu menu num
 * popup que desce da barra (uma camada de 40 px; o menu sai dela): redes (com senha ali mesmo), volume
 * e saídas, aparelhos Bluetooth e o calendário do mês. Tudo de verdade: a rede (NetworkManager), o
 * Bluetooth (BlueZ) e o som (PipeWire) são os mesmos serviços do Painel de controle. Aqui fica o
 * rápido; o fino vai para o Painel ("Configurações de ...").
 * O sino abre a central dos avisos (lumna-avisos --centro).
 *   ./barra
 */
#include <glib.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <sys/inotify.h>
#include <sys/prctl.h>
#include <time.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bandeja.h"
#include "mpris.h"
#include "bateria.h"
#include "bluetooth.h"
#include <xkbcommon/xkbcommon-keysyms.h>
#include "emmac.h"
#include "emma_ativa.h"
#include "json.h"
#include "gravity.h"
#include "hora.h"
#include "modos.h"
#include "rede.h"
#include "som.h"

/* os menus do sistema (Wi-Fi, som, Bluetooth, calendário) abrem todos no mesmo lugar: presos ao canto
 * direito da barra (o grupo "dir"), com o mesmo vão para a borda e para a barra; os da bandeja ficam
 * junto do ícone de cada app */
#define POPUP_GAP 8
/* a largura é a mesma em todos os menus do sistema; só a altura muda com o conteúdo */
#define POPUP_LARGURA 440
/* a altura nunca passa da área útil: do vão debaixo da barra até a linha de cima da dock, com a margem das notificações */
#define POPUP_MARGEM_BAIXO 12

static float popup_altura_max = 560; /* até saber a da tela */

static void popup_medir(void) {
	int h;
	if (orbit_area_util(NULL, NULL, NULL, NULL, &h) && h > 0) {
		popup_altura_max = (float)(h - POPUP_GAP - POPUP_MARGEM_BAIXO);
	}
}

/* abre um menu do sistema e fecha os outros (um só de cada vez); tocar no que está aberto fecha-o */
static void menu_alternar(Clay_ElementId id) {
	bool estava = gv_popup_aberto(id);
	popup_medir(); /* a dock pode ter mudado de altura ou sumido */
	gv_popup_fechar(CLAY_ID("menu-modo"));
	gv_popup_fechar(CLAY_ID("menu-wifi"));
	gv_popup_fechar(CLAY_ID("menu-som"));
	gv_popup_fechar(CLAY_ID("menu-bt"));
	gv_popup_fechar(CLAY_ID("menu-cal"));
	gv_popup_fechar(CLAY_ID("menu-tray"));
	gv_popup_fechar(CLAY_ID("menu-emma"));
	gv_popup_fechar(CLAY_ID("menu-copiados"));
	gv_popup_fechar(CLAY_ID("menu-musica"));
	if (!estava) {
		gv_popup_abrir(id);
	}
}
/* o que a barra mostra (~/.config/lumna/barra.ini, gravado pelo Painel; vigiado) */
static bool segundos, com_data, areas = true, bateria_pct = true;
/* em que telas a barra aparece: "principal" (a primeira), "todas", "nenhuma", ou uma lista de nomes (HDMI-A-1,DP-1) */
static char telas_cfg[256] = "principal";
static bool telas_reler = true;     /* o arquivo mudou ou uma tela entrou ou saiu: rever as telas */
static const char *minha_saida;     /* ./barra --saida NOME: a barra de uma tela que não é a principal (NULL: a principal, que abre as outras) */
/* aninhado (o Orbit numa janela de outro desktop): o botão que liga e desliga a tela cheia dele */
static bool tf_aninhado, tf_cheia;

static char *barra_ini(void) {
	const char *config = getenv("XDG_CONFIG_HOME");
	return config && *config ? g_build_filename(config, "lumna", "barra.ini", NULL)
				 : g_build_filename(g_get_home_dir(), ".config", "lumna", "barra.ini", NULL);
}

static void ler_ajustes(void) {
	segundos = com_data = false;
	areas = true;
	snprintf(telas_cfg, sizeof(telas_cfg), "principal");
	char *caminho = barra_ini();
	FILE *f = fopen(caminho, "r");
	g_free(caminho);
	if (!f) {
		return;
	}
	char linha[256];
	while (fgets(linha, sizeof(linha), f)) {
		char chave[64], valor[64];
		if (sscanf(linha, " %63[^= ] = %63s", chave, valor) == 2) {
			bool sim = !strcmp(valor, "sim");
			if (!strcmp(chave, "segundos")) {
				segundos = sim;
			} else if (!strcmp(chave, "data")) {
				com_data = sim;
			} else if (!strcmp(chave, "areas")) {
				areas = sim;
			} else if (!strcmp(chave, "bateria")) {
				bateria_pct = sim;
			} else if (!strcmp(chave, "telas")) {
				snprintf(telas_cfg, sizeof(telas_cfg), "%s", valor);
			}
		}
	}
	fclose(f);
}

static void modos_atualizar(void);

static void ajustes_mudaram(gv_app *app, int fd, void *dados) {
	char buf[4096];
	while (read(fd, buf, sizeof(buf)) > 0) {
	}
	ler_ajustes();
	telas_reler = true;
	gv_app_redesenhar(app);
}

/* um serviço mexeu (rede, Bluetooth, som): desenha de novo */
static void servico_mudou(gv_app *app, int fd, void *dados) {
	uint64_t v;
	if (read(fd, &v, sizeof(v)) < 0) {
	}
	gv_app_redesenhar(app);
}

/* o que toca (MPRIS): a barra mostra o ícone de música e, tocando nele, o painel */
static struct mpris_estado musica;

static void musica_mudou(gv_app *app, int fd, void *dados) {
	mpris_ler(&musica);
	gv_app_redesenhar(app);
}

/* o Orbit trocou um modo (de qualquer jeito: Super+Tab, este menu, o Painel) */
static void modo_mudou(gv_app *app, int fd, void *dados) {
	modos_assinar_ler(fd);
	modos_atualizar();
	popup_medir();
	gv_app_redesenhar(app);
}
/* ---- os modos (Orbit) ---- */

static struct modos_estado modos_est;
static int modos_fd = -1;

static void modos_atualizar(void) {
	modos_ler(&modos_est);
}

/* a tela desta barra (a das outras vem de --saida; a principal é a primeira de gv_saidas): o modo, o menu e os espaços são DELA, não da tela onde o cursor está */
static char saida_propria[32];
static struct bateria_info bat; /* a bateria de agora (relida de 30 em 30 s) */
static double bat_lida = -100;

static void saida_propria_ler(gv_app *app) {
	if (minha_saida) {
		snprintf(saida_propria, sizeof(saida_propria), "%s", minha_saida);
		return;
	}
	const char *s[8];
	if (gv_saidas(app, s, 8) > 0) {
		snprintf(saida_propria, sizeof(saida_propria), "%s", s[0]);
	}
}

/* o modo da tela desta barra (o do cursor só se ainda não sei qual é a minha) */
static int modo_proprio(void) {
	int m = saida_propria[0] ? modos_da_saida(&modos_est, saida_propria) : -1;
	return m >= 0 ? m : modos_em_foco(&modos_est);
}

/* corre sem esperar (o filho do filho fica com o init: sem zumbis na barra) */
static void executar(const char *programa, const char *arg, const char *arg2);

static void titulo_secao(Clay_ElementId id, const char *texto) {
	CLAY(id, { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 12, 12, 10, 6 } } }) {
		gv_texto(gv_str(texto), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
	}
}

static void aparelho(Clay_ElementId id, const char *icone, const char *nome, const char *estado) {
	CLAY(id, { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(56) }, .padding = { 12, 6, 6, 6 }, .childGap = 16,
		.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		gv_icone(icone, 24, gv_t.icone);
		CLAY_AUTO_ID({ .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .childGap = 3 } }) {
			gv_texto(gv_str(nome), gv_t.tamanho_corpo + 1, gv_t.texto, GV_PESO_NORMAL);
			if (estado && estado[0]) {
				gv_texto(gv_str(estado), gv_t.tamanho_corpo - 1, gv_t.texto_secundario, GV_PESO_NORMAL);
			}
		}
	}
}

/* o topo de um menu: ícone, título e (se ligado != NULL) o interruptor */
static bool topo_menu(int base, const char *icone, const char *titulo, bool *ligado) {
	bool mudou = false;
	CLAY(CLAY_IDI("menu-topo", (uint32_t)base), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(60) }, .padding = { 12, 10, 0, 0 },
		.childGap = 14, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		gv_icone(icone, 24, gv_t.icone);
		CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
			gv_texto(gv_str(titulo), gv_t.tamanho_destaque + 1, gv_t.texto, GV_PESO_NORMAL);
		}
		if (ligado) {
			mudou = gv_interruptor(CLAY_IDI("menu-topo-i", (uint32_t)base), ligado);
		}
	}
	gv_separador(false, 0);
	return mudou;
}

static void mensagem(const char *texto) {
	CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 14, 16, 16 } } }) {
		gv_texto(gv_str(texto), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
	}
}

/* ---- Wi-Fi ---- */

static struct rede_estado rede;
static char wf_ap[96], wf_senha[128];

static const struct rede_disp *wifi_principal(void) {
	for (int i = 0; i < rede.ndisp; i++) {
		if (rede.disp[i].tipo == REDE_WIFI && rede.disp[i].gerenciado) {
			return &rede.disp[i];
		}
	}
	return NULL;
}

static void menu_wifi(void) {
	GV_POPUP(CLAY_ID("menu-wifi"), CLAY_ID("dir"), .alinhar = GV_ALINHAR_FIM, .largura = POPUP_LARGURA, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		bool ligado = rede.wifi_ligado;
		if (topo_menu(1, "wifi", "Wi-Fi", rede.nm ? &ligado : NULL)) {
			rede_wifi_ligar(ligado);
		}
		const struct rede_disp *w = wifi_principal();
		if (!rede.nm) {
			mensagem("O NetworkManager não está respondendo.");
		} else {
			for (int i = 0; i < rede.ndisp; i++) {
				if (rede.disp[i].tipo == REDE_CABO && rede.disp[i].estado >= REDE_LIGADO) {
					aparelho(CLAY_IDI("wf-cabo", i), "ethernet", "Cabo de rede", gv_fmt("Conectado%s%s", rede.disp[i].ip[0] ? " · " : "", rede.disp[i].ip).chars);
				}
			}
			if (!w) {
				mensagem("Nenhum adaptador Wi-Fi. Conecte uma antena USB e ela aparece aqui.");
			} else if (!rede.wifi_ligado) {
				mensagem("O Wi-Fi está desligado.");
			} else {
				if (w->estado >= REDE_LIGADO && w->conexao[0]) {
					CLAY(CLAY_ID("wf-atual"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
						.backgroundColor = gv_alfa(gv_t.acento, 0.10f) }) {
						aparelho(CLAY_ID("wf-atual-ap"), "wifi", w->conexao, gv_fmt("Conectado%s", rede.internet ? "" : " · sem internet").chars);
						if (gv_botao(CLAY_ID("wf-desc"), NULL, "Desconectar", GV_BOTAO_SIMPLES)) {
							rede_desconectar(w->caminho);
						}
					}
					gv_separador(false, 0);
				}
				titulo_secao(CLAY_ID("wf-s1"), "Redes disponíveis");
				Clay_ElementId lista = CLAY_ID("wf-lista");
				CLAY(lista, gv_rolagem(lista, GV_ROLAGEM_VERTICAL, (Clay_ElementDeclaration){
					.layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0, 300) } } })) {
					int n = 0;
					for (int i = 0; i < rede.naps; i++) {
						const struct rede_ap *a = &rede.aps[i];
						if (strcmp(a->disp, w->caminho) || a->atual) {
							continue;
						}
						n++;
						bool aberto = !strcmp(wf_ap, a->caminho);
						CLAY(CLAY_IDI("wf-ap", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { .right = 8 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
							aparelho(CLAY_IDI("wf-ap-i", i), a->segura ? "lock" : "wifi", a->ssid,
								gv_fmt("%d%%%s", a->sinal, a->salva ? " · guardada" : "").chars);
							if (!aberto && gv_botao_ext(CLAY_IDI("wf-lig", i), &(gv_botao_opcoes){ .texto = "Conectar", .estilo = GV_BOTAO_ELEVADO, .altura = 38 })) {
								if (a->segura && !a->salva) {
									snprintf(wf_ap, sizeof(wf_ap), "%s", a->caminho);
									wf_senha[0] = '\0';
									gv_focar(CLAY_ID("wf-senha"));
								} else {
									rede_conectar(a->disp, a->caminho, "");
									gv_popup_fechar(CLAY_ID("menu-wifi"));
								}
							}
						}
						if (aberto) {
							CLAY(CLAY_IDI("wf-form", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 52, 12, 0, 10 }, .childGap = 8,
								.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
								CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
									if (gv_campo(CLAY_ID("wf-senha"), wf_senha, sizeof(wf_senha), "Senha", GV_CAMPO_SENHA) & GV_CAMPO_ENTER) {
										if (wf_senha[0]) {
											rede_conectar(a->disp, a->caminho, wf_senha);
											wf_ap[0] = '\0';
										}
									}
								}
								if (gv_botao_ext(CLAY_ID("wf-ok"), &(gv_botao_opcoes){ .texto = "Entrar", .estilo = GV_BOTAO_CHEIO, .altura = 38,
									    .desativado = !wf_senha[0] })) {
									rede_conectar(a->disp, a->caminho, wf_senha);
									wf_ap[0] = '\0';
									memset(wf_senha, 0, sizeof(wf_senha));
								}
							}
						}
					}
					if (!n) {
						mensagem("Nenhuma outra rede por perto.");
					}
				}
			}
			if (rede.erro[0]) {
				CLAY(CLAY_ID("wf-erro"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 8, 8, 8 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
					char curto[160];
					snprintf(curto, sizeof(curto), "%s", rede.erro);
					gv_texto(gv_str(gv_fmt("%s", curto).chars), gv_t.tamanho_corpo - 1, gv_t.perigo, GV_PESO_NORMAL);
				}
			}
		}
		gv_separador(false, 0);
		if (gv_menu_item(CLAY_ID("wf-config"), "settings", "Configurações de rede", NULL)) {
			executar("lumna-painel", "--secao", "rede/wifi");
			gv_popup_fechar(CLAY_ID("menu-wifi"));
		}
	}
}

/* o ícone da barra segue a rede */
static const char *icone_rede(void) {
	if (!rede.nm) {
		return "offline";
	}
	for (int i = 0; i < rede.ndisp; i++) {
		if (rede.disp[i].estado >= REDE_LIGADO && rede.disp[i].gerenciado) {
			return rede.disp[i].tipo == REDE_CABO ? "ethernet" : "wifi";
		}
	}
	return rede.wifi_ligado && wifi_principal() ? "wifi" : "offline";
}

/* ---- som ---- */

static struct som_estado som;

/* uma linha de volume: o botão de mudo, o deslizante e a porcentagem */
static void linha_volume(int base, const struct som_no *no, bool entrada) {
	CLAY(CLAY_IDI("sm-vol", (uint32_t)base), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 16, 8, 12 }, .childGap = 14,
		.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		const char *icone = entrada ? (no->mudo ? "mic-off" : "mic") : (no->mudo ? "volume-off" : "volume");
		if (gv_botao_redondo(CLAY_IDI("sm-mudo", (uint32_t)base), icone, 40, no->mudo, false)) {
			if (entrada) {
				som_mudo_entrada(no->indice, !no->mudo);
			} else {
				som_mudo_saida(no->indice, !no->mudo);
			}
		}
		CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
			float v = no->volume > 1 ? 1 : no->volume;
			if (gv_deslizante(CLAY_IDI("sm-desl", (uint32_t)base), &v, 8, 22)) {
				if (entrada) {
					som_volume_entrada(no->indice, v);
				} else {
					som_volume_saida(no->indice, v);
				}
			}
		}
		gv_texto(gv_fmt("%d%%", (int)(no->volume * 100 + 0.5f)), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
	}
}

static void menu_som(void) {
	GV_POPUP(CLAY_ID("menu-som"), CLAY_ID("dir"), .alinhar = GV_ALINHAR_FIM, .largura = POPUP_LARGURA, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		const struct som_no *atual = som_saida_atual(&som);
		const struct som_no *mic = som_entrada_atual(&som);
		topo_menu(2, "volume", "Som", NULL);
		if (!som.ligado) {
			mensagem("O servidor de som não está respondendo.");
		}
		if (som.ligado) {
			titulo_secao(CLAY_ID("sm-s1"), "Saída");
			if (!atual) {
				mensagem("Nenhuma saída de som encontrada. Conecte um alto-falante ou fone.");
			} else {
				linha_volume(0, atual, false);
				if (som.nsaidas > 1) {
					for (int i = 0; i < som.nsaidas; i++) {
						const struct som_no *o = &som.saidas[i];
						if (gv_menu_item(CLAY_IDI("sm-saida", i), o->padrao ? "check" : NULL, o->descricao[0] ? o->descricao : o->nome, NULL)) {
							som_saida_padrao(o->nome);
						}
					}
				}
			}
			gv_separador(false, 0);
			titulo_secao(CLAY_ID("sm-e1"), "Entrada");
			if (!mic) {
				mensagem("Nenhum microfone encontrado. Conecte um microfone ou fone com microfone.");
			} else {
				linha_volume(1, mic, true);
				if (som.nentradas > 1) {
					for (int i = 0; i < som.nentradas; i++) {
						const struct som_no *o = &som.entradas[i];
						if (gv_menu_item(CLAY_IDI("sm-entrada", i), o->padrao ? "check" : NULL, o->descricao[0] ? o->descricao : o->nome, NULL)) {
							som_entrada_padrao(o->nome);
						}
					}
				}
			}
			if (som.napps > 0) {
				gv_separador(false, 0);
				titulo_secao(CLAY_ID("sm-s2"), "Tocando agora");
				for (int i = 0; i < som.napps && i < 4; i++) {
					const struct som_no *a = &som.apps[i];
					CLAY(CLAY_IDI("sm-app", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 16, 6, 6 }, .childGap = 12,
						.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
						CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_FIXED(120) } } }) {
							gv_texto(gv_str(a->descricao), gv_t.tamanho_corpo - 1, gv_t.texto, GV_PESO_NORMAL);
						}
						CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
							float v = a->volume > 1 ? 1 : a->volume;
							if (gv_deslizante(CLAY_IDI("sm-app-d", i), &v, 6, 16)) {
								som_volume_app(a->indice, v);
							}
						}
					}
				}
			}
		}
		gv_separador(false, 0);
		if (gv_menu_item(CLAY_ID("sm-config"), "settings", "Mixer de áudio", NULL)) {
			executar("lumna-mixer", NULL, NULL);
			gv_popup_fechar(CLAY_ID("menu-som"));
		}
	}
}

static const char *icone_som(void) {
	const struct som_no *a = som_saida_atual(&som);
	if (!a) {
		return "volume-off";
	}
	return a->mudo || a->volume <= 0.001f ? "volume-off" : "volume";
}

/* ---- Bluetooth ---- */

static struct bt_estado bt;

static const char *bt_icone(const char *icone) {
	if (!strncmp(icone, "audio", 5)) {
		return "headphones";
	}
	if (!strncmp(icone, "input-keyboard", 14)) {
		return "keyboard";
	}
	if (!strncmp(icone, "input-mouse", 11)) {
		return "mouse";
	}
	if (!strncmp(icone, "input-gaming", 12)) {
		return "gamepad";
	}
	if (!strncmp(icone, "phone", 5)) {
		return "phone";
	}
	return "bluetooth";
}

static void menu_bluetooth(void) {
	GV_POPUP(CLAY_ID("menu-bt"), CLAY_ID("dir"), .alinhar = GV_ALINHAR_FIM, .largura = POPUP_LARGURA, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		const struct bt_adapt *a = bt.nadapt ? &bt.adapt[0] : NULL;
		bool ligado = a && a->ligado;
		if (topo_menu(3, "bluetooth", "Bluetooth", a ? &ligado : NULL) && a) {
			bt_ligar(a->caminho, ligado);
		}
		if (!bt.bluez) {
			mensagem("O serviço de Bluetooth não está respondendo.");
		} else if (!a) {
			mensagem("Nenhum adaptador Bluetooth. Conecte um adaptador USB e ele aparece aqui.");
		} else if (!a->ligado) {
			mensagem("O Bluetooth está desligado.");
		} else {
			titulo_secao(CLAY_ID("bt-s1"), "Seus aparelhos");
			int n = 0;
			for (int i = 0; i < bt.ndisp; i++) {
				const struct bt_disp *d = &bt.disp[i];
				if (!d->pareado) {
					continue;
				}
				n++;
				CLAY(CLAY_IDI("bt-con", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { .right = 8 }, .childGap = 10,
					.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
					aparelho(CLAY_IDI("bt-con-ap", i), bt_icone(d->icone), d->nome[0] ? d->nome : d->endereco,
						gv_fmt("%s", d->conectado ? "Conectado" : "Pareado").chars);
					if (d->bateria >= 0) {
						gv_icone("battery", 20, gv_t.texto_secundario);
						gv_texto(gv_fmt("%d%%", d->bateria), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
					}
					if (gv_botao_ext(CLAY_IDI("bt-acao", i), &(gv_botao_opcoes){ .texto = d->conectado ? "Desconectar" : "Conectar",
						    .estilo = GV_BOTAO_ELEVADO, .altura = 38 })) {
						if (d->conectado) {
							bt_desconectar(d->caminho);
						} else {
							bt_conectar(d->caminho);
						}
					}
				}
			}
			if (!n) {
				mensagem("Nenhum aparelho pareado.");
			}
			gv_separador(false, 0);
			CLAY(CLAY_ID("bt-s2"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
				CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
					titulo_secao(CLAY_ID("bt-s2-titulo"), a->procurando ? "Por perto (procurando...)" : "Por perto");
				}
				if (gv_botao(CLAY_ID("bt-buscar"), a->procurando ? "close" : "refresh", a->procurando ? "Parar" : "Buscar", GV_BOTAO_SIMPLES)) {
					bt_procurar(a->caminho, !a->procurando);
				}
			}
			int perto = 0;
			for (int i = 0; i < bt.ndisp && perto < 5; i++) {
				const struct bt_disp *d = &bt.disp[i];
				if (d->pareado) {
					continue;
				}
				perto++;
				CLAY(CLAY_IDI("bt-disp", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { .right = 8 },
					.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
					aparelho(CLAY_IDI("bt-disp-ap", i), bt_icone(d->icone), d->nome[0] ? d->nome : d->endereco, bt_tipo_nome(d->icone));
					if (gv_botao_ext(CLAY_IDI("bt-parear", i), &(gv_botao_opcoes){ .texto = "Parear", .estilo = GV_BOTAO_ELEVADO, .altura = 38 })) {
						bt_parear(d->caminho);
					}
				}
			}
			if (!perto) {
				mensagem(a->procurando ? "Nada por perto ainda." : "Toque em Buscar para procurar aparelhos.");
			}
			if (bt.erro[0]) {
				CLAY(CLAY_ID("bt-erro"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 8, 8, 8 } } }) {
					char curto[160];
					snprintf(curto, sizeof(curto), "%s", bt.erro);
					gv_texto(gv_str(gv_fmt("%s", curto).chars), gv_t.tamanho_corpo - 1, gv_t.perigo, GV_PESO_NORMAL);
				}
			}
		}
		gv_separador(false, 0);
		if (gv_menu_item(CLAY_ID("bt-config"), "settings", "Configurações de Bluetooth", NULL)) {
			executar("lumna-painel", "--secao", "bluetooth/dispositivos");
			gv_popup_fechar(CLAY_ID("menu-bt"));
		}
	}
}

static const char *icone_bt(void) {
	return bt.nadapt && bt.adapt[0].ligado ? "bluetooth" : "bluetooth";
}

/* ---- os copiados: o histórico de textos que o Orbit guarda (até 20) ---- */

#define COPIADOS_MAX 20
#define COPIADOS_PREVIA 84
static struct {
	int n;
	char texto[COPIADOS_MAX][COPIADOS_PREVIA * 4 + 8];
} copiados;
static double copiados_lido = -10;

static void copiados_ler(void) {
	copiados_lido = gv_agora();
	copiados.n = 0;
	char resp[48 * 1024];
	if (!orbit_pedido("copiados", resp, sizeof(resp))) {
		return;
	}
	struct json *j = json_ler(resp);
	const struct json *its = json_chave(j, "itens");
	for (int i = 0; its && i < its->nfilhos && copiados.n < COPIADOS_MAX; i++) {
		const char *t = json_chave_texto(json_item(its, i), "texto");
		char *linha = g_strdup(t);
		for (char *p = linha; *p; p++) {
			if (*p == '\n' || *p == '\t' || *p == '\r') {
				*p = ' '; /* uma linha só na lista */
			}
		}
		g_strstrip(linha);
		if (g_utf8_strlen(linha, -1) > COPIADOS_PREVIA) {
			char *fim = g_utf8_offset_to_pointer(linha, COPIADOS_PREVIA);
			*fim = '\0';
			g_snprintf(copiados.texto[copiados.n++], sizeof(copiados.texto[0]), "%s…", linha);
		} else {
			g_strlcpy(copiados.texto[copiados.n++], linha, sizeof(copiados.texto[0]));
		}
		g_free(linha);
	}
	json_liberar(j);
}

static const char *tempo_texto(int64_t us) {
	int s = (int)(us / 1000000);
	return gv_fmt("%d:%02d", s / 60, s % 60).chars;
}

static void menu_musica(void) {
	GV_POPUP(CLAY_ID("menu-musica"), CLAY_ID("musica"), .alinhar = GV_ALINHAR_FIM, .largura = 380, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		if (musica.tem) {
			gv_acordar_em(0.5); /* aberto, a barra de tempo anda */
		}
		CLAY_AUTO_ID({ .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 16, 16, 14, 8 }, .childGap = 4 } }) {
			gv_texto(CLAY_STRING("Tocando agora"), gv_t.tamanho_corpo - 2, gv_t.texto_suave, GV_PESO_NORMAL);
			CLAY(CLAY_ID("mu-titulo"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) } }, .clip = { .horizontal = true } }) {
				gv_texto(gv_str(musica.titulo[0] ? musica.titulo : "(sem título)"), gv_t.tamanho_destaque, gv_t.texto, GV_PESO_MEDIO);
			}
			CLAY(CLAY_ID("mu-artista"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) } }, .clip = { .horizontal = true } }) {
				gv_texto(gv_str(musica.artista[0] ? musica.artista : musica.lumna_music ? "LUMNA Music" : musica.player), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
			}
		}
		int64_t pos = mpris_posicao(&musica);
		float frac = musica.duracao_us > 0 ? CLAMP((float)((double)pos / (double)musica.duracao_us), 0.0f, 1.0f) : 0.0f;
		CLAY(CLAY_ID("mu-tempo"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 16, 16, 4, 4 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
			gv_texto(gv_str(tempo_texto(pos)), gv_t.tamanho_corpo - 2, gv_t.texto_secundario, GV_PESO_NORMAL);
			CLAY(CLAY_ID("mu-trilho"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(4) } }, .backgroundColor = gv_t.borda_controle, .cornerRadius = CLAY_CORNER_RADIUS(2) }) {
				CLAY(CLAY_ID("mu-trilho-cheio"), { .layout = { .sizing = { CLAY_SIZING_PERCENT(frac), CLAY_SIZING_FIXED(4) } }, .backgroundColor = gv_t.acento, .cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
			}
			gv_texto(gv_str(musica.duracao_us > 0 ? tempo_texto(musica.duracao_us) : "--:--"), gv_t.tamanho_corpo - 2, gv_t.texto_secundario, GV_PESO_NORMAL);
		}
		CLAY(CLAY_ID("mu-botoes"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 16, 16, 6, 6 }, .childGap = 12, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } } }) {
			if (gv_botao_redondo(CLAY_ID("mu-ant"), "skip-back", 44, false, false) && musica.pode_anterior) {
				mpris_anterior();
			}
			if (gv_botao_redondo(CLAY_ID("mu-play"), musica.tocando ? "pause" : "play", 52, true, false)) {
				mpris_tocar_pausar();
			}
			if (gv_botao_redondo(CLAY_ID("mu-prox"), "skip-forward", 44, false, false) && musica.pode_proxima) {
				mpris_proxima();
			}
		}
		if (musica.lumna_music) {
			gv_separador(false, 0);
			if (gv_menu_item(CLAY_ID("mu-abrir"), "music", "Abrir o LUMNA Music", NULL)) {
				executar("lumna-music", NULL, NULL);
				gv_popup_fechar(CLAY_ID("menu-musica"));
			}
			if (gv_menu_item(CLAY_ID("mu-sair"), "power", "Fechar o LUMNA Music", "para a música e encerra o app")) {
				mpris_music_encerrar();
				gv_popup_fechar(CLAY_ID("menu-musica"));
			}
		}
	}
}

static void menu_copiados(void) {
	GV_POPUP(CLAY_ID("menu-copiados"), CLAY_ID("copiados"), .alinhar = GV_ALINHAR_FIM, .largura = 440, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		if (gv_agora() - copiados_lido > 1.0) {
			copiados_ler(); /* aberto, acompanha o que se copia */
		}
		gv_acordar_em(1.0);
		CLAY_AUTO_ID({ .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 14, 12, 6 }, .childGap = 2 } }) {
			gv_texto(CLAY_STRING("Área de transferência"), gv_t.tamanho_destaque, gv_t.texto, GV_PESO_MEDIO);
			gv_texto(CLAY_STRING("Os últimos textos copiados. Toque num para copiar de novo."), gv_t.tamanho_corpo - 2, gv_t.texto_suave, GV_PESO_NORMAL);
		}
		if (!copiados.n) {
			mensagem("Nada copiado ainda.");
		}
		for (int i = 0; i < copiados.n; i++) {
			if (gv_menu_item(CLAY_IDI("cp", (uint32_t)i), "copy", copiados.texto[i][0] ? copiados.texto[i] : "(espaços)", NULL)) {
				char r[256];
				orbit_pedido(gv_fmt("copiar %d", i).chars, r, sizeof(r));
				gv_popup_fechar(CLAY_ID("menu-copiados"));
			}
		}
		if (copiados.n) {
			gv_separador(false, 0);
			if (gv_menu_item(CLAY_ID("cp-limpar"), "trash", "Limpar o histórico", NULL)) {
				char r[256];
				orbit_pedido("limpar_copiados", r, sizeof(r));
				copiados.n = 0;
			}
		}
	}
}

static void menu_modo(void) {
	GV_POPUP(CLAY_ID("menu-modo"), CLAY_ID("modo"), .alinhar = GV_ALINHAR_INICIO, .largura = POPUP_LARGURA, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		int atual = modo_proprio();
		CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 14, 12, 6 } } }) {
			gv_texto(CLAY_STRING("Alternar modo"), gv_t.tamanho_destaque, gv_t.texto, GV_PESO_MEDIO);
		}
		if (!modos_est.orbit) {
			mensagem("O Orbit não respondeu.");
		}
		for (int m = 0; modos_est.orbit && m < MODO_N; m++) {
			Clay_ElementId id = CLAY_IDI("md", (uint32_t)m);
			bool tocado = gv_tocado(id);
			CLAY(id, { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 14, 10, 10 }, .childGap = 14, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
				.backgroundColor = m == atual ? gv_alfa(gv_t.acento, 0.12f) : gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 } }) {
				tocado |= gv_focavel(id, 0);
				gv_icone(modos_icone(m), 26, m == atual ? gv_t.acento : gv_t.icone);
				CLAY_AUTO_ID({ .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .childGap = 3 } }) {
					gv_texto(gv_str(modos_nome(m)), gv_t.tamanho_corpo + 1, gv_t.texto, GV_PESO_MEDIO);
					gv_texto(gv_str(modos_descricao(m)), gv_t.tamanho_corpo - 1, gv_t.texto_secundario, GV_PESO_NORMAL);
				}
				if (m == atual) {
					gv_icone("check", 20, gv_t.acento);
				}
			}
			if (tocado) {
				/* o modo que já está ativo também vai ao Orbit: ele não troca nada e o seletor avisa "este monitor já está no modo X" */
				modos_definir(m, saida_propria[0] ? saida_propria : NULL);
				gv_popup_fechar(CLAY_ID("menu-modo"));
			}
		}
		if (modos_est.orbit && modos_est.n > 1 && gv_menu_item(CLAY_ID("md-trocar"), "screens", "Trocar as telas de lugar", NULL)) {
			modos_trocar_telas();
			gv_popup_fechar(CLAY_ID("menu-modo"));
		}
		gv_separador(false, 0);
		if (gv_menu_item(CLAY_ID("md-config"), "settings", "Configurações de modos", NULL)) {
			executar("lumna-painel", "--secao", "telas/modos");
			gv_popup_fechar(CLAY_ID("menu-modo"));
		}
	}
}

/* ---- a bandeja: os apps em segundo plano (StatusNotifierItem) ---- */

static struct bandeja_estado tray;
static struct bandeja_menu tray_menu;
static unsigned tray_menu_visto;
static int tray_ancora = -1;

/* o ícone do item: arquivo (a imagem), ou o nome no tema */
static void icone_tray(Clay_ElementId id, const struct bandeja_item *it) {
	if (it->icone[0] == '/') {
		Clay_ElementId img = CLAY_IDI("tray-img", (uint32_t)(id.offset));
		CLAY(img, gv_imagem(img, it->icone, GV_AJUSTE_CONTER, (Clay_ElementDeclaration){
			.layout = { .sizing = { CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20) } } })) {}
	} else if (it->icone[0]) {
		/* o ícone do tema chega depois: o espaço fica reservado */
		CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20) } } }) {
			gv_icone_app(it->icone, 20);
		}
	} else {
		gv_icone("grid", 20, gv_t.icone);
	}
}

static void bandeja_na_barra(void) {
	for (int i = 0; i < tray.n; i++) {
		const struct bandeja_item *it = &tray.itens[i];
		if (it->estado == BANDEJA_PASSIVO) {
			continue; /* o app pediu para ficar escondido */
		}
		Clay_ElementId id = CLAY_IDI("tray", (uint32_t)i);
		bool menu_contexto = gv_menu_contexto(id);
		bool tocado = gv_tocado(id);
		CLAY(id, { .layout = { .sizing = { CLAY_SIZING_FIXED(34), CLAY_SIZING_FIXED(32) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
			.backgroundColor = gv_popup_aberto(CLAY_ID("menu-tray")) && tray_ancora == i ? gv_t.selecionado : gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 },
			.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
			tocado |= gv_focavel(id, gv_t.raio_pequeno);
			icone_tray(id, it);
			if (it->estado == BANDEJA_ATENCAO) {
				CLAY_AUTO_ID({ .floating = { .attachTo = CLAY_ATTACH_TO_PARENT, .attachPoints = { CLAY_ATTACH_POINT_RIGHT_TOP, CLAY_ATTACH_POINT_RIGHT_TOP },
						.offset = { -4, 4 }, .zIndex = 2 },
					.layout = { .sizing = { CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(8) } }, .backgroundColor = gv_t.perigo,
					.cornerRadius = CLAY_CORNER_RADIUS(4) }) {}
			}
		}
		Clay_BoundingBox c = gv_caixa(id);
		int x = (int)(c.x + c.width / 2), y = (int)(c.y + c.height);
		if (menu_contexto) {
			tray_ancora = i;
			bandeja_menu_pedir(it->chave, x, y);
		} else if (tocado) {
			tray_ancora = i;
			bandeja_ativar(it->chave, x, y);
		}
	}
}

static void menu_tray(void) {
	if (tray_ancora < 0 || tray_ancora >= tray.n) {
		return;
	}
	GV_POPUP(CLAY_ID("menu-tray"), CLAY_IDI("tray", (uint32_t)tray_ancora), .alinhar = GV_ALINHAR_FIM, .largura = 300, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		struct bandeja_menu *m = &tray_menu;
		if (strcmp(m->chave, tray.itens[tray_ancora].chave)) {
			mensagem("Abrindo...");
		} else if (m->n == 0) {
			mensagem("Este app não tem menu.");
		} else {
			for (int i = 0; i < m->n; i++) {
				const struct bandeja_entrada *e = &m->entradas[i];
				if (e->separador) {
					gv_separador(false, 0);
				} else if (e->submenu) {
					CLAY(CLAY_IDI("tray-sub", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { (uint16_t)(14 + e->nivel * 16), 12, 8, 4 } } }) {
						gv_texto(gv_str(e->texto), gv_t.tamanho_corpo - 1, gv_t.texto_secundario, GV_PESO_NORMAL);
					}
				} else if (e->habilitado) {
					if (gv_menu_item(CLAY_IDI("tray-it", i), e->marcavel && e->marcado ? "check" : NULL,
						    e->nivel ? gv_fmt("%*s%s", e->nivel * 2, "", e->texto).chars : e->texto, NULL)) {
						bandeja_menu_clicar(m->chave, e->id);
						gv_popup_fechar(CLAY_ID("menu-tray"));
					}
				} else {
					CLAY(CLAY_IDI("tray-off", i), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { (uint16_t)(14 + e->nivel * 16), 12, 10, 10 } } }) {
						gv_texto(gv_str(e->texto), gv_t.tamanho_corpo, gv_t.texto_suave, GV_PESO_NORMAL);
					}
				}
			}
		}
	}
}

/* ---- relógio e calendário ---- */

static int cal_mes_desloc; /* 0: o mês de hoje */

static void menu_calendario(const struct tm *hoje) {
	GV_POPUP(CLAY_ID("menu-cal"), CLAY_ID("dir"), .alinhar = GV_ALINHAR_FIM, .largura = POPUP_LARGURA, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		static const char *const meses[] = { "Janeiro", "Fevereiro", "Março", "Abril", "Maio", "Junho", "Julho", "Agosto", "Setembro",
			"Outubro", "Novembro", "Dezembro" };
		static const char *const dias_sem[] = { "Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sáb" };
		static const char *const dias_longos[] = { "Domingo", "Segunda", "Terça", "Quarta", "Quinta", "Sexta", "Sábado" };
		int mes = hoje->tm_mon + cal_mes_desloc, ano = hoje->tm_year + 1900;
		ano += mes >= 0 ? mes / 12 : -((11 - mes) / 12);
		mes = ((mes % 12) + 12) % 12;
		struct tm primeiro = { .tm_year = ano - 1900, .tm_mon = mes, .tm_mday = 1, .tm_hour = 12 };
		mktime(&primeiro);
		struct tm ultimo = { .tm_year = ano - 1900, .tm_mon = mes + 1, .tm_mday = 0, .tm_hour = 12 };
		mktime(&ultimo);
		int ndias = ultimo.tm_mday;
		CLAY(CLAY_ID("cal-hoje"), { .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 18, 18, 16, 8 }, .childGap = 2 } }) {
			char hora_cal[24];
			hora_texto(hoje, false, hora_cal, sizeof(hora_cal));
			gv_texto(gv_str(hora_cal), gv_t.tamanho_destaque + 10, gv_t.texto, GV_PESO_NORMAL);
			gv_texto(gv_str(gv_fmt("%s, %d de %s de %d", dias_longos[hoje->tm_wday], hoje->tm_mday, meses[hoje->tm_mon], hoje->tm_year + 1900).chars),
				gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
		}
		gv_separador(false, 0);
		CLAY(CLAY_ID("cal-cab"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 10, 10, 4 }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
			CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
				gv_texto(gv_str(gv_fmt("%s %d", meses[mes], ano).chars), gv_t.tamanho_destaque, gv_t.texto, GV_PESO_MEDIO);
			}
			if (cal_mes_desloc != 0 && gv_botao(CLAY_ID("cal-hoje-b"), NULL, "Hoje", GV_BOTAO_SIMPLES)) {
				cal_mes_desloc = 0;
			}
			if (gv_botao(CLAY_ID("cal-ant"), "chevron-up", NULL, GV_BOTAO_SIMPLES)) {
				cal_mes_desloc--;
			}
			if (gv_botao(CLAY_ID("cal-seg"), "chevron-down", NULL, GV_BOTAO_SIMPLES)) {
				cal_mes_desloc++;
			}
		}
		CLAY(CLAY_ID("cal-grade"), { .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 12, 12, 0, 14 }, .childGap = 4 } }) {
			CLAY(CLAY_ID("cal-semana"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
				for (int c = 0; c < 7; c++) {
					CLAY(CLAY_IDI("cal-ds", c), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(26) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } } }) {
						gv_texto(gv_str(dias_sem[c]), gv_t.tamanho_corpo - 2, gv_t.texto_suave, GV_PESO_NORMAL);
					}
				}
			}
			int dia = 1 - primeiro.tm_wday;
			for (int l = 0; l < 6 && dia <= ndias; l++) {
				CLAY(CLAY_IDI("cal-l", l), { .layout = { .sizing = { CLAY_SIZING_GROW(0) } } }) {
					for (int c = 0; c < 7; c++, dia++) {
						bool dentro = dia >= 1 && dia <= ndias;
						bool eh_hoje = dentro && cal_mes_desloc == 0 && dia == hoje->tm_mday;
						CLAY(CLAY_IDI("cal-d", l * 7 + c), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(38) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } } }) {
							if (dentro) {
								CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_FIXED(34), CLAY_SIZING_FIXED(34) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
									.backgroundColor = eh_hoje ? gv_t.acento : (Clay_Color){ 0 }, .cornerRadius = CLAY_CORNER_RADIUS(17) }) {
									gv_texto(gv_str(gv_fmt("%d", dia).chars), gv_t.tamanho_corpo, eh_hoje ? gv_t.sobre_acento : (c == 0 ? gv_t.texto_secundario : gv_t.texto),
										eh_hoje ? GV_PESO_MEDIO : GV_PESO_NORMAL);
								}
							}
						}
					}
				}
			}
		}
	}
}

/* corre sem esperar (o filho do filho fica com o init: sem zumbis na barra) */
static void executar(const char *programa, const char *arg, const char *arg2) {
	pid_t p = fork();
	if (p == 0) {
		if (fork() == 0) {
			setsid();
			execlp(programa, programa, arg, arg2, (char *)NULL);
			_exit(127);
		}
		_exit(0);
	}
	if (p > 0) {
		waitpid(p, NULL, 0);
	}
}

/* ---- a Emma (lumna-emma: o serviço que fica o tempo todo) ---- */

static int emma_fd = -1;
/* o emma-sistema.ini é lido de 2 em 2 s (a barra desenha a cada quadro) */
static bool emma_ativa_cache(void) {
	static double lido_em = -10;
	static bool ativa = true;
	if (gv_agora() - lido_em >= 2.0) {
		lido_em = gv_agora();
		ativa = emma_ativa();
	}
	return ativa;
}
static char emma_estado[16] = "offline";   /* offline | ocioso | ouvindo | transcrevendo | pensando | falando */
static bool emma_servidor;                 /* o backend da Emma (a conversa) responde; sem ele só valem os comandos curtos */
static double emma_tentar_em;
static gv_app *emma_app;

/* o perfil: SFW (seguro para outros verem a tela) ou NSFW; entrar no NSFW pede o PIN do bloqueio, voltar ao SFW é livre */
static bool perfil_nsfw;

static void perfil_resposta(const char *resp, void *dados) {
	(void)dados;
	struct json *j = resp ? json_ler(resp) : NULL;
	if (j && json_bool(json_chave(j, "ok"), false)) {
		perfil_nsfw = json_bool(json_chave(j, "nsfw"), false);
	}
	json_liberar(j);
	if (emma_app) {
		gv_app_redesenhar(emma_app);
	}
}

static void perfil_pedir(const char *arg) {
	char *p = g_strdup_printf("perfil %s", arg);
	emmac_pedido_async(p, perfil_resposta, NULL);
	g_free(p);
}

static void emma_evento(const struct json *j) {
	if (!strcmp(json_chave_texto(j, "evento"), "perfil")) {
		perfil_nsfw = json_bool(json_chave(j, "nsfw"), false);
	}
	if (!strcmp(json_chave_texto(j, "evento"), "estado")) {
		g_strlcpy(emma_estado, json_chave_texto(j, "estado"), sizeof(emma_estado));
		emma_servidor = json_bool(json_chave(j, "online"), false);
	}
}

static void emma_caiu(void) {
	if (emma_fd >= 0) {
		gv_app_desvigiar(emma_app, emma_fd);
		close(emma_fd);
	}
	emma_fd = -1;
	g_strlcpy(emma_estado, "offline", sizeof(emma_estado));
	emma_tentar_em = gv_agora() + 4;
}

static void emma_mudou(gv_app *app, int fd, void *dados) {
	bool caiu = false;
	char *linha;
	while ((linha = emmac_assinar_ler(fd, &caiu))) {
		struct json *j = json_ler(linha);
		if (j) {
			emma_evento(j);
			json_liberar(j);
		}
		g_free(linha);
	}
	if (caiu) {
		emma_caiu();
	}
	gv_app_redesenhar(app);
}

static void emma_ligar(gv_app *app) {
	emma_app = app;
	emma_fd = emmac_assinar();
	if (emma_fd >= 0) {
		gv_app_vigiar(app, emma_fd, emma_mudou, NULL);
		perfil_pedir(""); /* em que perfil o servidor está */
	} else {
		emma_tentar_em = gv_agora() + 4;
	}
}

static const char *icone_emma(void) {
	return !strcmp(emma_estado, "ouvindo") ? "mic" : !strcmp(emma_estado, "offline") ? "mic-off" : !strcmp(emma_estado, "falando") ? "waves" : "sparkle";
}

static Clay_Color cor_emma(void) {
	if (!strcmp(emma_estado, "ouvindo")) {
		return gv_t.perigo;
	}
	if (!strcmp(emma_estado, "pensando") || !strcmp(emma_estado, "transcrevendo")) {
		return gv_t.acento;
	}
	if (!strcmp(emma_estado, "falando")) {
		return gv_t.sucesso;
	}
	return !strcmp(emma_estado, "offline") || (!emma_servidor && !strcmp(emma_estado, "ocioso")) ? gv_t.texto_suave : gv_t.icone;
}


static void emma_pedir(const char *pedido) {
	char r[256];
	emmac_pedido(pedido, r, sizeof(r));
}

static const char *emma_frase_estado(void) {
	return !strcmp(emma_estado, "ouvindo") ? "Ouvindo…" : !strcmp(emma_estado, "transcrevendo") ? "Entendendo o que você disse…" : !strcmp(emma_estado, "pensando") ? "Pensando…" :
		!strcmp(emma_estado, "falando") ? "Falando…" : "Rodando";
}

/* o processo da Emma: mostra que ela está rodando e deixa abrir o app, configurar, reiniciar e fechar (chamá-la é com o botão da dock) */
static void menu_emma(void) {
	GV_POPUP(CLAY_ID("menu-emma"), CLAY_ID("dir"), .alinhar = GV_ALINHAR_FIM, .largura = POPUP_LARGURA, .distancia = POPUP_GAP, .altura_max = popup_altura_max) {
		bool parada = !strcmp(emma_estado, "offline");
		topo_menu(5, "sparkle", "Emma", NULL);
		CLAY(CLAY_ID("emma-estado"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .padding = { 14, 14, 10, 8 }, .childGap = 12, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
			CLAY(CLAY_ID("emma-ponto"), { .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) } },
				.backgroundColor = parada ? gv_t.texto_suave : cor_emma(), .cornerRadius = CLAY_CORNER_RADIUS(5) }) {}
			CLAY_AUTO_ID({ .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(0) }, .childGap = 3 } }) {
				gv_texto(gv_str(parada ? "Parada" : emma_frase_estado()), gv_t.tamanho_corpo + 1, gv_t.texto, GV_PESO_NORMAL);
				gv_texto(gv_str(parada ? "O serviço da Emma não está rodando" : emma_servidor ? "Servidor da Emma conectado" : "Servidor sem resposta: só comandos curtos"),
					gv_t.tamanho_corpo - 2, gv_t.texto_secundario, GV_PESO_NORMAL);
			}
		}
		gv_separador(false, 0);
		if (parada) {
			if (gv_menu_item(CLAY_ID("emma-iniciar"), "play", "Iniciar", NULL)) {
				executar("lumna-emma", NULL, NULL);
				gv_popup_fechar(CLAY_ID("menu-emma"));
			}
		} else {
			if (gv_menu_item(CLAY_ID("emma-abrir"), "external", "Abrir", NULL)) {
				executar("lumna-emma-app", NULL, NULL);
				gv_popup_fechar(CLAY_ID("menu-emma"));
			}
		}
		if (gv_menu_item(CLAY_ID("emma-config"), "settings", "Configurações", NULL)) {
			executar("lumna-painel", "--secao", "emma/voz");
			gv_popup_fechar(CLAY_ID("menu-emma"));
		}
		if (!parada) {
			if (gv_menu_item(CLAY_ID("emma-reiniciar"), "refresh", "Reiniciar", NULL)) {
				emma_pedir("reiniciar");
				gv_popup_fechar(CLAY_ID("menu-emma"));
			}
			if (gv_menu_item(CLAY_ID("emma-fechar"), "close", "Fechar", NULL)) {
				emma_pedir("encerrar");
				gv_popup_fechar(CLAY_ID("menu-emma"));
			}
		}
	}
}

/* o espaço entre os ícones do canto direito da barra: a largura de cada botão (o ícone tem 20) e o vão entre eles. Eram 40 e 6 (os ícones ficavam muito afastados). */
#define BARRA_ICONE_L 34
#define BARRA_ICONE_GAP 4

static bool icone_barra(Clay_ElementId id, const char *icone, bool aberto) {
	bool tocado = gv_tocado(id);
	CLAY(id, {
		.layout = { .sizing = { CLAY_SIZING_FIXED(BARRA_ICONE_L), CLAY_SIZING_FIXED(32) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = aberto ? gv_t.selecionado : gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 },
		.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno),
	}) {
		tocado |= gv_focavel(id, gv_t.raio_pequeno);
		gv_icone(icone, 20, gv_t.icone);
	}
	return tocado;
}

/* em teste (LUMNA_BARRA_DEBUG): onde estão o ícone da música e os botões do painel, e o estado do que toca */
static void depurar_musica(gv_app *app) {
	static int ligado = -1;
	if (ligado < 0) {
		ligado = getenv("LUMNA_BARRA_DEBUG") != NULL;
	}
	if (!ligado) {
		return;
	}
	static char antes[2048];
	char linha[2048];
	static const char *const nomes[] = { "musica", "mu-ant", "mu-play", "mu-prox", "mu-abrir", "mu-sair", "mu-trilho-cheio" };
	char *p = linha;
	p += snprintf(p, sizeof(linha), "estado mus_tem=%d mus_tocando=%d mus_player=%s mus_titulo=[%s] mus_lumna=%d mus_pop=%d", musica.tem, musica.tocando, musica.player, musica.titulo, musica.lumna_music,
		gv_popup_aberto(CLAY_ID("menu-musica")));
	for (size_t i = 0; i < G_N_ELEMENTS(nomes); i++) {
		Clay_BoundingBox b = gv_caixa(Clay__HashString((Clay_String){ .length = (int)strlen(nomes[i]), .chars = nomes[i] }, 0));
		p += snprintf(p, sizeof(linha) - (size_t)(p - linha), " %s=%.0f,%.0f,%.0f,%.0f", nomes[i], b.x, b.y, b.width, b.height);
	}
	static int extras;
	if (strcmp(linha, antes)) {
		printf("%s\n", linha);
		fflush(stdout);
		snprintf(antes, sizeof(antes), "%s", linha);
		extras = 3;   /* as caixas são as do quadro anterior: mais uns quadros e o log fica com o layout de agora */
	}
	if (extras > 0) {
		extras--;
		gv_app_redesenhar(app);
	}
}

static void desenhar_barra(gv_app *app, void *dados) {
	(void)dados;
	depurar_musica(app);
	saida_propria_ler(app);
	/* um popup que pede para digitar (o PIN do perfil, a senha do Wi-Fi) precisa do teclado: a barra, que não o usa, o pede enquanto ele está aberto
	 * (sai quando o popup fecha: tocar fora, Esc ou entrar) */
	{
		static bool teclado_pedido;
		bool quer = wf_ap[0] && gv_popup_aberto(CLAY_ID("menu-wifi"));
		if (quer && gv_tecla() == XKB_KEY_Escape) {
			wf_ap[0] = '\0';
			quer = false;
		}
		if (quer != teclado_pedido) {
			teclado_pedido = quer;
			gv_app_camada_ancoras(app, GV_ANCORA_CIMA | GV_ANCORA_ESQUERDA | GV_ANCORA_DIREITA, quer);
		}
	}
	rede_estado_copiar(&rede);
	bt_estado_copiar(&bt);
	som_ler(&som);
	bandeja_estado_copiar(&tray);
	bandeja_menu_copiar(&tray_menu);
	if (tray_menu.pronto && tray_menu.geracao != tray_menu_visto) {
		/* o menu de um item chegou: abre-o preso a ele */
		tray_menu_visto = tray_menu.geracao;
		for (int i = 0; i < tray.n; i++) {
			if (!strcmp(tray.itens[i].chave, tray_menu.chave)) {
				tray_ancora = i;
				gv_popup_fechar(CLAY_ID("menu-modo"));
				gv_popup_fechar(CLAY_ID("menu-wifi"));
				gv_popup_fechar(CLAY_ID("menu-som"));
				gv_popup_fechar(CLAY_ID("menu-bt"));
				gv_popup_fechar(CLAY_ID("menu-cal"));
				gv_popup_fechar(CLAY_ID("menu-emma"));
				gv_popup_abrir(CLAY_ID("menu-tray"));
			}
		}
	}
	CLAY(CLAY_ID("barra"), {
		.layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .padding = { 18, 14, 0, 0 },
			.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = gv_t.fundo,
		.border = { .color = gv_t.borda, .width = { .bottom = 1 } },
	}) {
		/* esquerda: o LUMNA e o modo */
		CLAY(CLAY_ID("esq"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .childGap = 12,
			.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
			gv_icone("lumna", 20, gv_t.acento);
			gv_texto(CLAY_STRING("L U M N A"), gv_t.tamanho_corpo, gv_t.texto, GV_PESO_MEDIO);
			gv_separador(true, 18);
			Clay_ElementId rotulo = CLAY_ID("modo");
			if (gv_tocado(rotulo)) {
				menu_alternar(CLAY_ID("menu-modo"));
			}
			CLAY(rotulo, { .layout = { .padding = { 10, 8, 0, 0 }, .sizing = { .height = CLAY_SIZING_FIXED(32) }, .childGap = 6,
					.childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
				.backgroundColor = gv_popup_aberto(CLAY_ID("menu-modo")) ? gv_t.selecionado : gv_por_cima(rotulo) ? gv_t.sob_cursor : (Clay_Color){ 0 },
				.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
				gv_focavel(rotulo, gv_t.raio_pequeno);
				gv_texto(gv_str(modos_nome(modo_proprio())), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
				gv_icone("chevron-down", 14, gv_t.texto_suave);
			}
		}
		/* meio: os espaços de trabalho (só no Desktop, e só se há mais de um) */
		CLAY(CLAY_ID("areas"), { .layout = { .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
			const struct modos_saida *foco = NULL; /* a tela desta barra */
			for (int i = 0; i < modos_est.n; i++) {
				if (saida_propria[0] && !strcmp(modos_est.saidas[i].nome, saida_propria)) {
					foco = &modos_est.saidas[i];
				}
			}
			for (int i = 0; !foco && i < modos_est.n; i++) {
				if (modos_est.saidas[i].ponteiro) {
					foco = &modos_est.saidas[i];
				}
			}
			if (!foco && modos_est.n) {
				foco = &modos_est.saidas[0];
			}
			bool ver = areas && foco && modos_est.orbit && foco->modo == MODO_DESKTOP && modos_est.areas > 1;
			for (int i = 0; ver && i < modos_est.areas; i++) {
				Clay_ElementId id = CLAY_IDI("area", i);
				bool ativa = foco->espaco == i + 1;
				if (gv_tocado(id) && !ativa) {
					modos_definir_espaco(i + 1, foco->nome);
				}
				float w = gv_anim(id.id, ativa ? 34 : 22, gv_t.duracao_normal);
				CLAY(id, { .layout = { .sizing = { CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(16) }, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
					CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(4) } },
						.backgroundColor = ativa ? gv_t.acento : gv_por_cima(id) ? gv_t.texto_suave : gv_t.borda_controle,
						.cornerRadius = CLAY_CORNER_RADIUS(2) }) {}
				}
			}
		}
		/* direita: o estado do sistema e o relógio */
		CLAY(CLAY_ID("dir"), { .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .childGap = BARRA_ICONE_GAP,
			.childAlignment = { CLAY_ALIGN_X_RIGHT, CLAY_ALIGN_Y_CENTER } } }) {
			bandeja_na_barra();
			/* só no Orbit aninhado (testando dentro de outro desktop): sair da tela cheia e voltar sem ir ao outro monitor */
			if (tf_aninhado && icone_barra(CLAY_ID("telacheia"), tf_cheia ? "minimize" : "maximize", false)) {
				char r[256];
				if (orbit_pedido("tela_cheia alternar", r, sizeof(r))) {
					tf_cheia = strstr(r, "\"tela_cheia\":true") != NULL;
				}
			}
			/* o processo da Emma: o ícone mostra que ela roda (e o que faz); tocar abre o menu dele */
			/* a Emma desligada no sistema (pré-setup ou Painel): nada dela na barra, nem tentativa de conexão */
			bool emma_no_sistema = emma_ativa_cache();
			if (emma_no_sistema && emma_fd < 0 && gv_agora() >= emma_tentar_em) {
				emma_ligar(app);
			}
			if (emma_no_sistema && emma_fd < 0) {
				gv_acordar_em(emma_tentar_em - gv_agora() + 0.05);
			}
			if (emma_no_sistema) {
				Clay_ElementId id = CLAY_ID("emma");
				bool tocado = gv_tocado(id);
				bool ativa = strcmp(emma_estado, "ocioso") && strcmp(emma_estado, "offline");
				CLAY(id, { .layout = { .sizing = { CLAY_SIZING_FIXED(BARRA_ICONE_L), CLAY_SIZING_FIXED(32) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
					.backgroundColor = gv_popup_aberto(CLAY_ID("menu-emma")) ? gv_t.selecionado : ativa ? gv_alfa(cor_emma(), 0.16f) : gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 },
					.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
					tocado |= gv_focavel(id, gv_t.raio_pequeno);
					gv_icone(icone_emma(), 20, cor_emma());
				}
				if (tocado) {
					menu_alternar(CLAY_ID("menu-emma"));
				}
			}
			if (emma_fd >= 0 && emma_servidor) { /* o perfil só existe com o servidor da Emma; vermelho = NSFW, para ninguém esquecer */
				Clay_ElementId id = CLAY_ID("perfil");
				bool tocado = gv_tocado(id);
				CLAY(id, { .layout = { .sizing = { CLAY_SIZING_FIXED(BARRA_ICONE_L), CLAY_SIZING_FIXED(32) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
					.backgroundColor = perfil_nsfw ? gv_alfa(gv_t.perigo, 0.16f) : gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 },
					.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
					tocado |= gv_focavel(id, gv_t.raio_pequeno);
					gv_icone(perfil_nsfw ? "eye" : "shield", 20, perfil_nsfw ? gv_t.perigo : gv_t.icone);
				}
				if (tocado) {
					if (perfil_nsfw) {
						perfil_pedir("sfw"); /* voltar ao SFW é livre */
					} else {
						executar("lumna-perfil", NULL, NULL); /* o PIN se digita numa janela própria, que fica com o teclado */
					}
				}
			}
			if (icone_barra(CLAY_ID("wifi"), icone_rede(), gv_popup_aberto(CLAY_ID("menu-wifi")))) {
				menu_alternar(CLAY_ID("menu-wifi"));
				rede_varrer("");
			}
			if (icone_barra(CLAY_ID("som"), icone_som(), gv_popup_aberto(CLAY_ID("menu-som")))) {
				menu_alternar(CLAY_ID("menu-som"));
			}
			if (icone_barra(CLAY_ID("bt"), icone_bt(), gv_popup_aberto(CLAY_ID("menu-bt")))) {
				menu_alternar(CLAY_ID("menu-bt"));
			}
			/* a bateria (só em quem tem): o ícone e, se o Painel deixar, a porcentagem; tocar abre Energia */
			if (gv_agora() - bat_lida > 30) {
				bat_lida = gv_agora();
				bateria_ler(&bat);
			}
			if (bat.existe) {
				Clay_ElementId id = CLAY_ID("bateria");
				bool tocado = gv_tocado(id);
				CLAY(id, { .layout = { .padding = { 8, 8, 0, 0 }, .sizing = { .height = CLAY_SIZING_FIXED(32) }, .childGap = 4, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
					.backgroundColor = gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 }, .cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
					tocado |= gv_focavel(id, gv_t.raio_pequeno);
					gv_icone(bat.carregando ? "zap" : "battery", 20, bat.pct <= 15 && !bat.na_tomada ? gv_t.perigo : gv_t.icone);
					if (bateria_pct) {
						gv_texto(gv_fmt("%d%%", bat.pct), gv_t.tamanho_corpo, gv_t.texto_secundario, GV_PESO_NORMAL);
					}
				}
				if (tocado) {
					executar("lumna-painel", "--secao", "energia/bateria");
				}
				gv_acordar_em(bat_lida + 30 - gv_agora() + 0.05);
			}
			if (musica.tem) {   /* um player no ar (o LUMNA Music, em segundo plano ou não): o ícone acende tocando */
				Clay_ElementId id = CLAY_ID("musica");
				bool tocado = gv_tocado(id);
				bool aberto = gv_popup_aberto(CLAY_ID("menu-musica"));
				CLAY(id, { .layout = { .sizing = { CLAY_SIZING_FIXED(BARRA_ICONE_L), CLAY_SIZING_FIXED(32) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
					.backgroundColor = aberto ? gv_t.selecionado : gv_por_cima(id) ? gv_t.sob_cursor : (Clay_Color){ 0 }, .cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
					tocado |= gv_focavel(id, gv_t.raio_pequeno);
					gv_icone("music", 20, musica.tocando ? gv_t.acento : gv_t.icone);
				}
				if (tocado) {
					menu_alternar(CLAY_ID("menu-musica"));
				}
			}
			if (modos_est.orbit && icone_barra(CLAY_ID("copiados"), "clipboard", gv_popup_aberto(CLAY_ID("menu-copiados")))) {
				copiados_ler();
				menu_alternar(CLAY_ID("menu-copiados"));
			}
			if (icone_barra(CLAY_ID("avisos"), "bell", false)) {
				executar("lumna-avisos", "--centro", NULL);
			}
			time_t agora = time(NULL);
			struct tm t;
			localtime_r(&agora, &t);
			Clay_ElementId rel = CLAY_ID("relogio");
			if (gv_tocado(rel)) {
				cal_mes_desloc = 0;
				menu_alternar(CLAY_ID("menu-cal"));
			}
			CLAY(rel, { .layout = { .padding = { 10, 10, 0, 0 }, .childGap = 10, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } },
				.backgroundColor = gv_popup_aberto(CLAY_ID("menu-cal")) ? gv_t.selecionado : gv_por_cima(rel) ? gv_t.sob_cursor : (Clay_Color){ 0 },
				.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_pequeno) }) {
				gv_focavel(rel, gv_t.raio_pequeno);
				if (com_data) {
					static const char *const dias[] = { "Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sáb" };
					static const char *const meses[] = { "jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez" };
					gv_texto(gv_fmt("%s, %d de %s", dias[t.tm_wday], t.tm_mday, meses[t.tm_mon]), gv_t.tamanho_corpo,
						gv_t.texto_secundario, GV_PESO_NORMAL);
				}
				char hora_txt[24];
				hora_texto(&t, segundos, hora_txt, sizeof(hora_txt));
				gv_texto(gv_str(hora_txt), gv_t.tamanho_corpo + 1, gv_t.texto, GV_PESO_MEDIO);
			}
			/* acorda na virada do segundo (com os segundos) ou do minuto */
			gv_acordar_em(segundos ? 1.0 - fmod(gv_agora(), 1.0) + 0.01 : 60 - t.tm_sec + 0.05);
		}
	}
	/* o botão direito no fundo da barra (os ícones e a bandeja, que pedem antes, ficam com o deles) */
	gv_menu_no_ponteiro(CLAY_ID("barra"), CLAY_ID("menu-barra"));
	GV_MENU_PONTEIRO(CLAY_ID("menu-barra")) {
		if (gv_menu_item(CLAY_ID("mb-config"), "settings", "Configurações do sistema", NULL)) {
			executar("lumna-painel", NULL, NULL);
			gv_popup_fechar(CLAY_ID("menu-barra"));
		}
		if (modos_est.orbit && gv_menu_item(CLAY_ID("mb-copiados"), "clipboard", "Área de transferência", NULL)) {
			gv_popup_fechar(CLAY_ID("menu-barra"));
			copiados_ler();
			menu_alternar(CLAY_ID("menu-copiados"));
		}
		if (gv_menu_item(CLAY_ID("mb-telas"), "screens", "Telas e modos", NULL)) {
			executar("lumna-painel", "--secao", "telas/modos");
			gv_popup_fechar(CLAY_ID("menu-barra"));
		}
		if (gv_menu_item(CLAY_ID("mb-emma"), "emma", "Configurar a Emma", NULL)) {
			executar("lumna-painel", "--secao", "emma/provedores");
			gv_popup_fechar(CLAY_ID("menu-barra"));
		}
	}
	menu_modo();
	menu_wifi();
	menu_som();
	menu_bluetooth();
	menu_tray();
	menu_emma();
	menu_copiados();
	menu_musica();
	struct tm hoje;
	time_t agora2 = time(NULL);
	localtime_r(&agora2, &hoje);
	menu_calendario(&hoje);
	fflush(stdout);
}

/* ---- em que telas a barra aparece ---- */

#define MAX_FILHAS 8
static struct {
	char saida[64];
	pid_t pid;
} filhas[MAX_FILHAS];
static int nfilhas;
static bool escondida; /* a tela principal não quer barra: a camada fica com 1 px e nada desenhado */

static bool tela_quer(const char *nome, bool principal, const char *const *saidas, int n) {
	if (!strcmp(telas_cfg, "nenhuma")) {
		return false;
	}
	if (!strcmp(telas_cfg, "todas")) {
		return true;
	}
	if (!strcmp(telas_cfg, "principal")) {
		return principal;
	}
	/* uma lista de nomes; se nenhuma delas existe agora (um monitor desligado), cai na principal: sem barra ninguém desfaz nada */
	bool alguma = false;
	char copia[256];
	snprintf(copia, sizeof(copia), "%s", telas_cfg);
	char *resto = NULL;
	for (char *t = strtok_r(copia, ",", &resto); t; t = strtok_r(NULL, ",", &resto)) {
		for (int i = 0; i < n; i++) {
			if (!strcmp(t, saidas[i])) {
				alguma = true;
				if (!strcmp(t, nome)) {
					return true;
				}
			}
		}
	}
	return !alguma && principal;
}

static void filha_abrir(const char *saida) {
	pid_t p = fork();
	if (p == 0) {
		prctl(PR_SET_PDEATHSIG, SIGTERM); /* a principal fechou: esta também */
		execl("/proc/self/exe", "barra", "--saida", saida, (char *)NULL);
		_exit(127);
	}
	if (p > 0 && nfilhas < MAX_FILHAS) {
		snprintf(filhas[nfilhas].saida, sizeof(filhas[0].saida), "%s", saida);
		filhas[nfilhas++].pid = p;
		printf("barra na tela %s (pid %d)\n", saida, (int)p);
	}
}

/* a barra da tela principal abre e fecha as das outras, conforme "telas" no barra.ini, e esconde a sua se a principal não quer */
static void telas_rever(gv_app *app) {
	if (minha_saida || (!telas_reler && !gv_saidas_mudaram(app))) {
		return;
	}
	telas_reler = false;
	const char *saidas[8];
	int n = gv_saidas(app, saidas, 8);
	if (n < 1) {
		return;
	}
	for (int i = 0; i < nfilhas; i++) {
		bool existe = false;
		for (int k = 1; k < n; k++) {
			existe |= !strcmp(saidas[k], filhas[i].saida);
		}
		int estado;
		bool morreu = waitpid(filhas[i].pid, &estado, WNOHANG) == filhas[i].pid;
		if (!morreu && (!existe || !tela_quer(filhas[i].saida, false, saidas, n))) {
			kill(filhas[i].pid, SIGTERM);
			waitpid(filhas[i].pid, NULL, 0);
			morreu = true;
		}
		if (morreu) {
			printf("barra da tela %s fechada\n", filhas[i].saida);
			filhas[i--] = filhas[--nfilhas];
		}
	}
	for (int k = 1; k < n; k++) {
		bool tem = false;
		for (int i = 0; i < nfilhas; i++) {
			tem |= !strcmp(filhas[i].saida, saidas[k]);
		}
		if (!tem && tela_quer(saidas[k], false, saidas, n)) {
			filha_abrir(saidas[k]);
		}
	}
	bool quer = tela_quer(saidas[0], true, saidas, n);
	if (quer == escondida) {
		escondida = !quer;
		gv_app_camada(app, 0, quer ? 40 : 1, quer ? 40 : 0);
	}
	fflush(stdout);
}

static void desenhar(gv_app *app, void *dados) {
	telas_rever(app);
	if (escondida) {
		CLAY(CLAY_ID("barra-vazia"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } } }) {}
		return;
	}
	desenhar_barra(app, dados);
}

static void tela_cheia_ler(void) {
	char r[256];
	if (orbit_pedido("tela_cheia estado", r, sizeof(r))) {
		tf_aninhado = strstr(r, "\"aninhado\":true") != NULL;
		tf_cheia = strstr(r, "\"tela_cheia\":true") != NULL;
	}
}

int main(int argc, char **argv) {
	if (argc >= 3 && !strcmp(argv[1], "--saida")) {
		minha_saida = argv[2];
	}
	gv_app *app = gv_app_criar(&(gv_opcoes){ .titulo = "Barra", .app_id = "lumna-barra", .tipo = GV_CAMADA,
		.nivel = GV_NIVEL_CIMA, .ancoras = GV_ANCORA_CIMA | GV_ANCORA_ESQUERDA | GV_ANCORA_DIREITA,
		.altura = 40, .zona_exclusiva = 40,
		.saida = minha_saida ? minha_saida : "@principal" });
	if (!app) {
		return 1;
	}
	emmac_entregar = gv_na_linha_principal; /* o laço do Gravity não roda o do GLib: os pedidos assíncronos voltam por aqui */
	ler_ajustes();
	tela_cheia_ler();
	modos_atualizar();
	popup_medir();
	int fds[4] = { rede_iniciar(), bt_iniciar(), som_iniciar("Barra"), bandeja_iniciar(minha_saida == NULL) };
	for (int i = 0; i < 4; i++) {
		if (fds[i] >= 0) {
			gv_app_vigiar(app, fds[i], servico_mudou, NULL);
		}
	}
	modos_fd = modos_assinar();
	if (modos_fd >= 0) {
		gv_app_vigiar(app, modos_fd, modo_mudou, NULL);
	}
	int mpris_fd = mpris_iniciar();
	if (mpris_fd >= 0) {
		gv_app_vigiar(app, mpris_fd, musica_mudou, NULL);
	}
	char *ini = barra_ini();
	char *pasta = g_path_get_dirname(ini);
	g_mkdir_with_parents(pasta, 0755);
	int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd >= 0 && inotify_add_watch(fd, pasta, IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE) >= 0) {
		gv_app_vigiar(app, fd, ajustes_mudaram, NULL);
	}
	g_free(pasta);
	g_free(ini);
	return gv_app_correr(app, desenhar, NULL);
}
