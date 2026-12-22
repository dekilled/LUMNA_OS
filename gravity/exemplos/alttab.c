/*
 * lumna-alttab: o painel do Alt+Tab (Orbit: o primeiro Alt+Tab com duas janelas ou mais abre este programa). Quem decide é o Orbit: Tab e
 * Shift+Tab giram (e já trazem a janela para a frente), soltar o Alt confirma, Esc cancela e devolve o foco a quem o tinha. Este programa só
 * desenha e acompanha:
 *   - o Orbit chama com LUMNA_SAIDA (a tela do Alt+Tab);
 *   - a cada aviso do Orbit ele pergunta "orbit-msg alttab" ({"aberto","i","n","espaco","itens":[{"app","titulo"}]}) e redesenha;
 *   - quando o Orbit diz que fechou, o painel esmaece e sai.
 * Esta primeira versão mostra o ícone e o nome de cada janela (as miniaturas da tela ficam para a segunda).
 *   ./alttab
 */
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gravity.h"
#include "modos.h"

#define MAXJ 64
#define VISIVEIS 7
#define CHAVE_FUNDO 0x6c740001u

struct janela {
	char app[96];
	char titulo[256];
};

static char saida[32];
static struct janela jan[MAXJ];
static int n, sel, espaco = 1;
static bool fechando, iniciado;

/* lê uma string JSON a partir da aspa de abertura; devolve onde parou (depois da aspa de fechamento) */
static const char *ler_str(const char *p, char *dest, size_t tam) {
	size_t k = 0;
	p++; /* a aspa */
	while (*p && *p != '"') {
		char c = *p++;
		char buf[8];
		int nb = 1;
		if (c == '\\' && *p) {
			char e = *p++;
			if (e == 'n' || e == 't' || e == 'r') {
				c = ' ';
			} else if (e == 'u' && p[0] && p[1] && p[2] && p[3]) {
				char hex[5] = { p[0], p[1], p[2], p[3], 0 };
				nb = g_unichar_to_utf8((gunichar)strtoul(hex, NULL, 16), buf);
				p += 4;
				if (k + (size_t)nb < tam) {
					memcpy(dest + k, buf, (size_t)nb);
					k += (size_t)nb;
				}
				continue;
			} else {
				c = e;
			}
		}
		if (k + 1 < tam) {
			dest[k++] = c;
		}
	}
	dest[k] = '\0';
	return *p ? p + 1 : p;
}

static void perguntar(gv_app *app) {
	static char r[40000];
	if (!orbit_pedido("alttab", r, sizeof(r)) || !strstr(r, "\"ok\":true")) {
		fechando = true; /* sem Orbit: nada a mostrar */
		return;
	}
	if (!strstr(r, "\"aberto\":true")) {
		fechando = true;
		gv_app_redesenhar(app);
		return;
	}
	const char *i = strstr(r, "\"i\":");
	sel = i ? atoi(i + 4) : 0;
	const char *e = strstr(r, "\"espaco\":");
	espaco = e ? atoi(e + 9) : 1;
	n = 0;
	const char *p = strstr(r, "\"itens\":[");
	while (p && n < MAXJ && (p = strstr(p, "{\"app\":\""))) {
		p = ler_str(p + 7, jan[n].app, sizeof(jan[n].app));
		const char *t = strstr(p, "\"titulo\":\"");
		if (!t) {
			break;
		}
		p = ler_str(t + 9, jan[n].titulo, sizeof(jan[n].titulo));
		n++;
	}
	if (sel < 0 || sel >= n) {
		sel = 0;
	}
	gv_app_redesenhar(app);
}

static void aviso(gv_app *app, int fd, void *dados) {
	(void)dados;
	modos_assinar_ler(fd);
	perguntar(app);
}

/* "lumna-atlas" -> "Atlas", "org.mozilla.firefox" -> "Firefox" */
static void nome_do_app(const char *app_id, char *dest, size_t tam) {
	const char *p = app_id;
	const char *ponto = strrchr(p, '.');
	if (ponto && ponto[1]) {
		p = ponto + 1;
	}
	if (!strncmp(p, "lumna-", 6) && p[6]) {
		p += 6;
	}
	snprintf(dest, tam, "%s", *p ? p : "Janela");
	if (dest[0] >= 'a' && dest[0] <= 'z') {
		dest[0] = (char)(dest[0] - 'a' + 'A');
	}
}

static Clay_Color com_alfa(Clay_Color c, float f) {
	c.a = (float)c.a * (f < 0 ? 0 : f > 1 ? 1 : f);
	return c;
}

static void cartao(int i, float alfa) {
	bool ativo = i == sel;
	char nome[96];
	nome_do_app(jan[i].app, nome, sizeof(nome));
	CLAY(CLAY_IDI("cartao", (uint32_t)i), { .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_FIXED(168), CLAY_SIZING_FIXED(156) },
			.padding = CLAY_PADDING_ALL(12), .childGap = 8, .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = com_alfa(ativo ? (Clay_Color){ 167, 139, 250, 38 } : (Clay_Color){ 255, 255, 255, 10 }, alfa),
		.cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_grande),
		.border = { .color = com_alfa(gv_t.acento, ativo ? alfa : 0.0f), .width = GV_BORDA(ativo ? 2.0f : 0.0f) } }) {
		gv_icone_app(jan[i].app, 64);
		CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } }, .clip = { .horizontal = true } }) {
			gv_texto(gv_str(nome), gv_t.tamanho_corpo, com_alfa(ativo ? gv_t.texto : gv_t.texto_secundario, alfa), ativo ? GV_PESO_MEDIO : GV_PESO_NORMAL);
		}
	}
}

static void tecla(const char *t, const char *d, float alfa) {
	CLAY_AUTO_ID({ .layout = { .childGap = 8, .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } } }) {
		CLAY_AUTO_ID({ .layout = { .padding = { 10, 10, 4, 4 } }, .backgroundColor = com_alfa((Clay_Color){ 255, 255, 255, 14 }, alfa), .cornerRadius = CLAY_CORNER_RADIUS(6),
			.border = { .color = com_alfa(gv_t.borda, alfa), .width = GV_BORDA(1) } }) {
			gv_texto(gv_str(t), gv_t.tamanho_corpo - 1, com_alfa(gv_t.texto, alfa), GV_PESO_NORMAL);
		}
		gv_texto(gv_str(d), gv_t.tamanho_corpo - 1, com_alfa(gv_t.texto_secundario, alfa), GV_PESO_NORMAL);
	}
}

static void desenhar(gv_app *app, void *dados) {
	(void)dados;
	if (!iniciado) {
		iniciado = true;
		gv_anim(CHAVE_FUNDO, 0.0f, 0);
	}
	float fundo = gv_anim(CHAVE_FUNDO, fechando ? 0.0f : 1.0f, fechando ? 120 : 140);
	if (fechando && fundo < 0.02f) {
		gv_app_sair(app);
		return;
	}
	/* a janela de sete cartões que acompanha o escolhido */
	int ini = 0, fim = n;
	if (n > VISIVEIS) {
		ini = sel - VISIVEIS / 2;
		ini = ini < 0 ? 0 : ini > n - VISIVEIS ? n - VISIVEIS : ini;
		fim = ini + VISIVEIS;
	}
	char nome[96] = "", linha1[400] = "", linha2[96] = "";
	if (n > 0) {
		nome_do_app(jan[sel].app, nome, sizeof(nome));
		snprintf(linha1, sizeof(linha1), "%s%s%s", nome, *jan[sel].titulo ? " — " : "", jan[sel].titulo);
		snprintf(linha2, sizeof(linha2), "Espaço %d · Janela %d de %d", espaco, sel + 1, n);
	}
	CLAY(CLAY_ID("raiz"), { .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) }, .childAlignment = { CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER } },
		.backgroundColor = com_alfa((Clay_Color){ 0, 0, 0, 90 }, fundo) }) {
		CLAY(CLAY_ID("painel"), { .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .padding = { 36, 36, 32, 26 }, .childGap = 22, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } },
			.backgroundColor = com_alfa((Clay_Color){ 22, 20, 34, 255 }, fundo), .cornerRadius = CLAY_CORNER_RADIUS(gv_t.raio_grande + 6),
			.border = { .color = com_alfa(gv_t.borda, fundo), .width = GV_BORDA(1) } }) {
			CLAY_AUTO_ID({ .layout = { .childGap = 14 } }) {
				for (int i = ini; i < fim; i++) {
					cartao(i, fundo);
				}
			}
			CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } }, .backgroundColor = com_alfa(gv_t.borda, fundo) }) {}
			CLAY_AUTO_ID({ .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 4, .sizing = { CLAY_SIZING_FIXED(640) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } } }) {
				CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0) }, .childAlignment = { .x = CLAY_ALIGN_X_CENTER } }, .clip = { .horizontal = true } }) {
					gv_texto(gv_str(linha1), gv_t.tamanho_corpo + 6, com_alfa(gv_t.texto, fundo), GV_PESO_MEDIO);
				}
				gv_texto(gv_str(linha2), gv_t.tamanho_corpo, com_alfa(gv_t.texto_suave, fundo), GV_PESO_NORMAL);
			}
		}
		CLAY_AUTO_ID({ .layout = { .childGap = 18, .padding = { 0, 0, 0, 0 } },
			.floating = { .attachTo = CLAY_ATTACH_TO_PARENT, .attachPoints = { .element = CLAY_ATTACH_POINT_CENTER_BOTTOM, .parent = CLAY_ATTACH_POINT_CENTER_BOTTOM },
				.offset = { 0, -150 }, .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH } }) {
			tecla("Tab", "Próxima", fundo);
			tecla("Shift + Tab", "Anterior", fundo);
			tecla("Solte Alt", "Abrir", fundo);
			tecla("Esc", "Cancelar", fundo);
		}
	}
}

int main(void) {
	const char *s = getenv("LUMNA_SAIDA");
	snprintf(saida, sizeof(saida), "%s", s ? s : "");
	gv_app *app = gv_app_criar(&(gv_opcoes){ .titulo = "Alt+Tab", .app_id = "lumna-alttab", .tipo = GV_CAMADA, .nivel = GV_NIVEL_OVERLAY,
		.ancoras = GV_ANCORA_TUDO, .zona_exclusiva = -1, .largura = 0, .altura = 0, .saida = saida[0] ? saida : NULL });
	if (!app) {
		return 1;
	}
	int fd = modos_assinar();
	if (fd >= 0) {
		gv_app_vigiar(app, fd, aviso, NULL);
	}
	perguntar(app);
	return gv_app_correr(app, desenhar, NULL);
}
