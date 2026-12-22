#include <dirent.h>
/*
 * Imagens: PNG, JPEG, WebP, SVG... (o que o gdk-pixbuf tiver carregador) e os ícones dos apps
 * pelo tema de ícones.
 *
 * - descodificam em duas threads, fora do quadro: a interface nunca espera por um JPEG grande;
 *   quando chegam, um eventfd acorda o ciclo e a imagem aparece com um esmaecer curto;
 * - descodificam já no tamanho em que vão aparecer (em pixels do ecrã), não no do ficheiro: um
 *   papel de parede 4K numa tela de 1080 ocupa a memória de 1080. Se a caixa cresce, volta a
 *   descodificar maior; um SVG descodifica sempre nítido;
 * - ficam em cache até GRAVITY_CACHE_MB (48 por omissão); passando disso saem as que não
 *   aparecem há mais tempo.
 */
#include "gv_interno.h"

#include <errno.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <unistd.h>

#define TRABALHADORES_MIN 2
#define TRABALHADORES_MAX 4
#define ESMAECER 0.18 /* s */

struct imagem {
	char *chave;           /* o caminho, ou "icone:" e o nome do ícone */
	cairo_surface_t *sup;  /* NULL: ainda não (ou saiu da cache) */
	int sw, sh;            /* o tamanho descodificado */
	int nw, nh;            /* o natural (0: ainda não se sabe) */
	bool vetor;            /* SVG: descodifica em qualquer tamanho */
	bool pedida;           /* um pedido a caminho */
	bool erro;
	uint64_t uso;          /* o último quadro em que apareceu */
	uint64_t desejada;     /* o último quadro em que entrou na lista de desejos (uma vez por quadro) */
	double chegou;         /* quando chegou pela primeira vez (para esmaecer) */
};

struct pedido {
	char *chave;
	int bw, bh;            /* a caixa, em pixels do ecrã */
	enum gv_ajuste ajuste;
};

struct resultado {
	char *chave;
	cairo_surface_t *sup;
	int nw, nh;
	bool vetor;
};

static GHashTable *imagens;
static GAsyncQueue *pedidos, *resultados;
static int aviso = -1; /* eventfd: há resultados */
static uint64_t quadro;
static size_t limite;
/* O que ESTE quadro mostra e ainda não tem: os pedidos só vão para as threads no fim do quadro, no máximo `em_voo_max` de cada vez, na ordem em que a
 * tela os pediu. Antes iam todos na hora, para uma fila: numa pasta com milhares de fotos, rolar depressa enfileirava centenas de miniaturas que já
 * não estavam à vista, e as que se vêem esperavam atrás delas. Agora o que sai da tela nunca chega a ser pedido. */
static GPtrArray *desejos;
static int em_voo, em_voo_max;

/* ---- os ícones do tema (freedesktop) ---- */

static bool existe(const char *caminho) {
	struct stat st;
	return stat(caminho, &st) == 0 && S_ISREG(st.st_mode);
}

/* Alguém sabe ler SVG? O librsvg direto (gv_rsvg.c) ou, se o gdk-pixbuf ainda tiver o carregador. Sem ninguém, o ícone SVG nem entra na busca: ele falharia em
 * silêncio e o app ficava sem ícone mesmo com os PNG do tema ao lado. */
static bool svg_legivel(void) {
	static int sim = -1;
	if (sim < 0) {
		sim = gv__svg_disponivel();
		if (!sim) {
			GSList *fs = gdk_pixbuf_get_formats();
			for (GSList *l = fs; l && !sim; l = l->next) {
				char *nome = gdk_pixbuf_format_get_name(l->data);
				sim = nome && !strcmp(nome, "svg");
				g_free(nome);
			}
			g_slist_free(fs);
		}
	}
	return sim;
}

/* Procura o ícone de um app: o tema de GRAVITY_ICONES, depois hicolor, depois /usr/share/pixmaps.
 * Sem ler o index.theme: as pastas de sempre (scalable e os tamanhos, maior primeiro). */
static char *achar_icone_exato(const char *nome, int tamanho) {
	if (nome[0] == '/') {
		return existe(nome) ? g_strdup(nome) : NULL;
	}
	static const int tamanhos[] = { 512, 256, 192, 128, 96, 72, 64, 48, 36, 32, 24, 22, 16 };
	const char *tema = getenv("GRAVITY_ICONES");
	const char *temas[] = { tema && *tema ? tema : "Papirus", "Adwaita", "hicolor" };
	GPtrArray *bases = g_ptr_array_new_with_free_func(g_free);
	const char *casa = g_get_home_dir();
	g_ptr_array_add(bases, g_build_filename(g_get_user_data_dir(), "icons", NULL));
	if (casa) {
		g_ptr_array_add(bases, g_build_filename(casa, ".icons", NULL));
	}
	for (const char *const *d = g_get_system_data_dirs(); *d; d++) {
		g_ptr_array_add(bases, g_build_filename(*d, "icons", NULL));
	}
	char *achado = NULL;
	char caminho[1024];
	for (size_t t = 0; t < G_N_ELEMENTS(temas) && !achado; t++) {
		for (guint b = 0; b < bases->len && !achado; b++) {
			const char *base = bases->pdata[b];
			snprintf(caminho, sizeof(caminho), "%s/%s/scalable/apps/%s.svg", base, temas[t], nome);
			if (svg_legivel() && existe(caminho)) {
				achado = g_strdup(caminho);
				break;
			}
			/* o menor que ainda chega ao tamanho pedido; senão o maior que houver */
			int melhor = -1;
			for (int i = G_N_ELEMENTS(tamanhos) - 1; i >= 0 && melhor < 0; i--) {
				if (tamanhos[i] < tamanho) {
					continue;
				}
				snprintf(caminho, sizeof(caminho), "%s/%s/%dx%d/apps/%s.png", base, temas[t], tamanhos[i], tamanhos[i], nome);
				if (existe(caminho)) {
					melhor = i;
				}
			}
			for (size_t i = 0; i < G_N_ELEMENTS(tamanhos) && melhor < 0; i++) {
				snprintf(caminho, sizeof(caminho), "%s/%s/%dx%d/apps/%s.png", base, temas[t], tamanhos[i], tamanhos[i], nome);
				if (existe(caminho)) {
					melhor = (int)i;
				}
			}
			if (melhor >= 0) {
				achado = g_strdup(caminho);
			}
		}
	}
	for (const char *const *d = g_get_system_data_dirs(); *d && !achado; d++) {
		static const char *const ext[] = { "svg", "png", "xpm" };
		for (size_t e = 0; e < G_N_ELEMENTS(ext) && !achado; e++) {
			if (!strcmp(ext[e], "svg") && !svg_legivel()) {
				continue;
			}
			snprintf(caminho, sizeof(caminho), "%s/pixmaps/%s.%s", *d, nome, ext[e]);
			if (existe(caminho)) {
				achado = g_strdup(caminho);
			}
		}
	}
	g_ptr_array_free(bases, TRUE);
	return achado;
}


/* o ícone do AppStream (pacote archlinux-appstream-data): existe mesmo para o app que ainda não foi instalado, que é o caso da loja.
 * Os arquivos se chamam PACOTE_ICONE.png em swcatalog/icons/ORIGEM/TAMANHO/ (e app-info/icons/ nos sistemas antigos). */
static char *achar_icone_appstream(const char *nome, int tamanho) {
	static const char *const tamanhos[] = { "128x128", "64x64", "48x48" };
	char prefixo[160];
	snprintf(prefixo, sizeof(prefixo), "%s_", nome);
	size_t np = strlen(prefixo);
	static const char *const raizes[] = { "swcatalog/icons", "app-info/icons" };
	for (const char *const *d = g_get_system_data_dirs(); *d; d++) {
		for (size_t r = 0; r < G_N_ELEMENTS(raizes); r++) {
			char base[1024];
			snprintf(base, sizeof(base), "%s/%s", *d, raizes[r]);
			DIR *origens = opendir(base);
			if (!origens) {
				continue;
			}
			struct dirent *o;
			while ((o = readdir(origens))) {
				if (o->d_name[0] == '.') {
					continue;
				}
								for (size_t k = 0; k < G_N_ELEMENTS(tamanhos); k++) {
					size_t t = tamanho > 64 ? k : (k == 0 ? 1 : k == 1 ? 0 : k); /* todos, o mais perto do pedido primeiro */
					char pasta[1300];
					snprintf(pasta, sizeof(pasta), "%s/%s/%s", base, o->d_name, tamanhos[t]);
					DIR *dir = opendir(pasta);
					if (!dir) {
						continue;
					}
					struct dirent *e;
					while ((e = readdir(dir))) {
						if (!strncmp(e->d_name, prefixo, np) && (g_str_has_suffix(e->d_name, ".png") || (g_str_has_suffix(e->d_name, ".jxl") && gv__jxl_disponivel()))) {
							char *achado = g_strdup_printf("%s/%s", pasta, e->d_name);
							closedir(dir);
							closedir(origens);
							return achado;
						}
					}
					closedir(dir);
				}
			}
			closedir(origens);
		}
	}
	return NULL;
}

/* o nome como veio; sem achar, em minúsculas (o app_id "Blender" é o ícone "blender"); sem achar, o do AppStream */
static char *achar_icone(const char *nome, int tamanho) {
	char *c = achar_icone_exato(nome, tamanho);
	if (c || nome[0] == '/') {
		return c;
	}
	char *baixo = g_ascii_strdown(nome, -1);
	if (strcmp(baixo, nome)) {
		c = achar_icone_exato(baixo, tamanho);
	}
	if (!c) {
		c = achar_icone_appstream(baixo, tamanho);
	}
	g_free(baixo);
	return c;
}

/* ---- as threads ---- */

/* GdkPixbuf (RGBA sem pré-multiplicar) para uma superfície do cairo (ARGB pré-multiplicado). */
static cairo_surface_t *para_cairo(GdkPixbuf *pb) {
	int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
	int canais = gdk_pixbuf_get_n_channels(pb);
	int passo = gdk_pixbuf_get_rowstride(pb);
	const guchar *src = gdk_pixbuf_read_pixels(pb);
	bool alfa = gdk_pixbuf_get_has_alpha(pb);
	cairo_surface_t *sup = cairo_image_surface_create(alfa ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24, w, h);
	if (cairo_surface_status(sup) != CAIRO_STATUS_SUCCESS) {
		cairo_surface_destroy(sup);
		return NULL;
	}
	cairo_surface_flush(sup);
	unsigned char *dst = cairo_image_surface_get_data(sup);
	int dpasso = cairo_image_surface_get_stride(sup);
	for (int y = 0; y < h; y++) {
		const guchar *s = src + (size_t)y * passo;
		uint32_t *d = (uint32_t *)(dst + (size_t)y * dpasso);
		for (int x = 0; x < w; x++, s += canais) {
			uint32_t a = alfa ? s[3] : 255;
			uint32_t r = s[0] * a / 255, g = s[1] * a / 255, b = s[2] * a / 255;
			d[x] = a << 24 | r << 16 | g << 8 | b;
		}
	}
	cairo_surface_mark_dirty(sup);
	return sup;
}

cairo_surface_t *gv__imagem_carregar(const char *caminho) {
	int sw, sh;
	if (caminho && gv__eh_svg(caminho) && gv__svg_tamanho(caminho, &sw, &sh)) {
		/* um papel de parede em SVG: no tamanho natural (no máximo 4096 de lado) */
		double k = fmin(1.0, 4096.0 / fmax(sw, sh));
		cairo_surface_t *sup = gv__svg_rasterizar(caminho, (int)ceil(sw * k), (int)ceil(sh * k));
		if (sup) {
			return sup;
		}
	}
	GdkPixbuf *pb = caminho && *caminho ? gdk_pixbuf_new_from_file(caminho, NULL) : NULL;
	if (!pb) {
		return NULL;
	}
	GdkPixbuf *direito = gdk_pixbuf_apply_embedded_orientation(pb);
	cairo_surface_t *sup = para_cairo(direito ? direito : pb);
	if (direito) {
		g_object_unref(direito);
	}
	g_object_unref(pb);
	return sup;
}

static gpointer trabalhar(gpointer dados) {
	(void)dados;
	for (;;) {
		struct pedido *p = g_async_queue_pop(pedidos);
		struct resultado *r = g_new0(struct resultado, 1);
		r->chave = p->chave;
		char *caminho = NULL;
		if (!strncmp(p->chave, "icone:", 6)) {
			caminho = achar_icone(p->chave + 6, MAX(p->bw, p->bh));
		} else {
			caminho = g_strdup(p->chave);
		}
		/* SVG: pelo librsvg direto (o gdk-pixbuf não tem mais carregador de SVG com o librsvg 2.60+); sem ele, o gdk-pixbuf de antes */
		bool via_rsvg = caminho && gv__eh_svg(caminho) && gv__svg_tamanho(caminho, &r->nw, &r->nh);
		/* JPEG XL (os ícones do AppStream): o gdk-pixbuf do Arch não abre; a libjxl direto */
		bool via_jxl = !via_rsvg && caminho && gv__eh_jxl(caminho) && gv__jxl_tamanho(caminho, &r->nw, &r->nh);
		GdkPixbufFormat *formato = via_rsvg || via_jxl ? NULL : (caminho ? gdk_pixbuf_get_file_info(caminho, &r->nw, &r->nh) : NULL);
		if (via_rsvg || via_jxl || (formato && r->nw > 0 && r->nh > 0)) {
			bool jpeg = false;
			if (via_rsvg) {
				r->vetor = true;
			} else if (via_jxl) {
				r->vetor = false;
			} else {
				char *nome = gdk_pixbuf_format_get_name(formato);
				r->vetor = nome && !strcmp(nome, "svg");
				jpeg = nome && !strcmp(nome, "jpeg");
				g_free(nome);
			}
			/* Só o JPEG descodifica já reduzido; os outros formatos abrem a imagem inteira (largura × altura × 4 bytes) para só então reduzir. Uma pasta de
			 * fotos grandes (ou de capturas de scanner) com quatro threads fazendo isso ao mesmo tempo comia a memória toda e o sistema matava o app. Acima
			 * do limite não há miniatura: o ícone genérico fica. */
			double pixels = (double)r->nw * r->nh;
			if (!r->vetor && pixels > (jpeg ? 4e8 : 6e7)) {
				fprintf(stderr, "gravity: %s: %dx%d é grande demais para uma miniatura\n", caminho, r->nw, r->nh);
				g_free(caminho);
				g_free(p);
				g_async_queue_push(resultados, r);
				uint64_t um_ = 1;
				ssize_t n_ = write(aviso, &um_, sizeof(um_));
				(void)n_;
				continue;
			}
			/* o tamanho em que vai aparecer; um bitmap nunca acima do natural */
			double ex = (double)p->bw / r->nw, ey = (double)p->bh / r->nh;
			double e = p->ajuste == GV_AJUSTE_COBRIR ? fmax(ex, ey) : fmin(ex, ey);
			int w, h;
			if (p->ajuste == GV_AJUSTE_ESTICAR) {
				w = p->bw;
				h = p->bh;
			} else {
				w = (int)ceil(r->nw * e);
				h = (int)ceil(r->nh * e);
			}
			if (!r->vetor && (w > r->nw || h > r->nh)) {
				w = r->nw;
				h = r->nh;
			}
			w = MAX(w, 1);
			h = MAX(h, 1);
			GError *erro = NULL;
			GdkPixbuf *pb = via_rsvg || via_jxl ? NULL : gdk_pixbuf_new_from_file_at_scale(caminho, w, h, p->ajuste != GV_AJUSTE_ESTICAR, &erro);
			if (via_rsvg) {
				r->sup = gv__svg_rasterizar(caminho, w, h);
				if (!r->sup) {
					fprintf(stderr, "gravity: %s: o librsvg não conseguiu desenhar\n", caminho);
				}
			} else if (via_jxl) {
				r->sup = gv__jxl_rasterizar(caminho, w, h);
				if (!r->sup) {
					fprintf(stderr, "gravity: %s: a libjxl não conseguiu abrir\n", caminho);
				}
			} else if (pb) {
				/* a orientação das fotos do celular (EXIF) */
				GdkPixbuf *girada = gdk_pixbuf_apply_embedded_orientation(pb);
				g_object_unref(pb);
				r->sup = para_cairo(girada);
				g_object_unref(girada);
			} else {
				fprintf(stderr, "gravity: %s: %s\n", caminho, erro ? erro->message : "?");
				g_clear_error(&erro);
			}
		} else if (caminho && strncmp(p->chave, "icone:", 6)) {
			fprintf(stderr, "gravity: %s: não é uma imagem que eu saiba abrir\n", caminho);
		}
		g_free(caminho);
		g_free(p);
		g_async_queue_push(resultados, r);
		uint64_t um = 1;
		ssize_t n = write(aviso, &um, sizeof(um));
		(void)n;
	}
	return NULL;
}

/* ---- o lado do quadro ---- */

static void chegaram(gv_app *app, int fd, void *dados) {
	(void)dados;
	uint64_t n;
	ssize_t lido = read(fd, &n, sizeof(n));
	(void)lido;
	struct resultado *r;
	double agora = gv_agora();
	while ((r = g_async_queue_try_pop(resultados))) {
		if (em_voo > 0) {
			em_voo--;
		}
		struct imagem *img = g_hash_table_lookup(imagens, r->chave);
		if (img) {
			img->pedida = false;
			img->nw = r->nw;
			img->nh = r->nh;
			img->vetor = r->vetor;
			if (r->sup) {
				if (img->sup) {
					cairo_surface_destroy(img->sup);
				} else if (img->chegou <= 0) {
					img->chegou = agora;
				}
				img->sup = r->sup;
				img->sw = cairo_image_surface_get_width(r->sup);
				img->sh = cairo_image_surface_get_height(r->sup);
			} else if (!img->sup) {
				img->erro = true;
			}
		} else if (r->sup) {
			cairo_surface_destroy(r->sup);
		}
		g_free(r->chave);
		g_free(r);
	}
	gv_app_redesenhar(app);
}

void gv__imagens_iniciar(gv_app *app) {
	if (imagens) {
		return;
	}
	imagens = g_hash_table_new(g_str_hash, g_str_equal);
	pedidos = g_async_queue_new();
	resultados = g_async_queue_new();
	aviso = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	const char *mb = getenv("GRAVITY_CACHE_MB");
	limite = (size_t)(mb && atoi(mb) > 0 ? atoi(mb) : 48) << 20;
	int trab = (int)g_get_num_processors();
	trab = trab < TRABALHADORES_MIN ? TRABALHADORES_MIN : trab > TRABALHADORES_MAX ? TRABALHADORES_MAX : trab;
	em_voo_max = trab * 2; /* dois por thread: ela nunca espera um quadro para ter o que fazer */
	desejos = g_ptr_array_new();
	for (int i = 0; i < trab; i++) {
		g_thread_unref(g_thread_new("gravity-imagens", trabalhar, NULL));
	}
	gv_app_vigiar(app, aviso, chegaram, NULL);
}

/* A imagem desta chave, pedindo-a (ou maior) se ainda não chega para a caixa bw × bh (px lógicos). */
static struct imagem *pedir(const char *chave, float bw, float bh, enum gv_ajuste ajuste) {
	if (!imagens || !chave || !*chave) {
		return NULL;
	}
	struct imagem *img = g_hash_table_lookup(imagens, chave);
	if (!img) {
		img = g_new0(struct imagem, 1);
		img->chave = g_strdup(chave);
		g_hash_table_insert(imagens, img->chave, img);
	}
	img->uso = quadro;
	if (img->erro || img->pedida || bw < 1 || bh < 1) {
		return img;
	}
	int escala = gv__app_escala();
	int pw = (int)ceilf(bw * escala), ph = (int)ceilf(bh * escala);
	bool falta = !img->sup;
	if (img->sup && img->nw > 0) {
		/* o que a caixa pede desta imagem, e se o que temos fica curto (com 15% de folga) */
		double ex = (double)pw / img->nw, ey = (double)ph / img->nh;
		double e = ajuste == GV_AJUSTE_COBRIR ? fmax(ex, ey) : fmin(ex, ey);
		double quer_w = ajuste == GV_AJUSTE_ESTICAR ? pw : img->nw * e;
		if (!img->vetor) {
			quer_w = fmin(quer_w, img->nw);
		}
		falta = quer_w > img->sw * 1.15;
	}
	if (falta && img->desejada != quadro + 1) { /* (+1: o quadro 0 não conta como "já pedido") */
		struct pedido *p = g_new0(struct pedido, 1);
		p->chave = g_strdup(chave);
		p->bw = pw;
		p->bh = ph;
		p->ajuste = ajuste;
		img->desejada = quadro + 1;
		g_ptr_array_add(desejos, p);
	}
	return img;
}

static struct gv_extra *extra_imagem(struct imagem *img, enum gv_ajuste ajuste) {
	struct gv_extra *e = gv__quadro_alloc(sizeof(*e));
	if (!e) {
		return NULL;
	}
	memset(e, 0, sizeof(*e));
	e->tipo = GV_EXTRA_IMAGEM;
	e->imagem.ajuste = ajuste;
	e->imagem.fundo = gv_t.elevada;
	if (img && img->sup) {
		e->imagem.sup = img->sup;
		double t = (gv_agora() - img->chegou) / ESMAECER;
		e->imagem.alfa = gv_t.animacoes ? (float)fmin(1, fmax(0, t)) : 1;
		if (e->imagem.alfa < 1) {
			gv__app_pedir();
		}
	}
	return e;
}

Clay_ElementDeclaration gv_imagem(Clay_ElementId id, const char *caminho, enum gv_ajuste ajuste, Clay_ElementDeclaration d) {
	Clay_ElementData dados = Clay_GetElementData(id);
	struct imagem *img = dados.found ? pedir(caminho, dados.boundingBox.width, dados.boundingBox.height, ajuste) : NULL;
	if (!dados.found) {
		/* primeiro quadro: ainda sem caixa; o próximo pede no tamanho certo */
		gv__app_pedir();
	}
	struct gv_extra *e = extra_imagem(img, ajuste);
	if (e && img && img->erro) {
		e->imagem.sup = NULL;
	}
	/* o Clay manda o retângulo do fundo depois da imagem (taparia-a): o fundo vai com ela, por baixo */
	if (e && d.backgroundColor.a > 0) {
		e->imagem.atras = d.backgroundColor;
	}
	d.backgroundColor = (Clay_Color){ 0 };
	d.custom.customData = e;
	return d;
}

float gv_imagem_proporcao(const char *caminho) {
	struct imagem *img = imagens ? g_hash_table_lookup(imagens, caminho) : NULL;
	/* sem pedido aqui: o tamanho natural chega junto com a primeira miniatura, que quem pergunta a proporção já pede ao desenhar a imagem
	 * (antes um pedido pequeno só para saber o tamanho fazia cada foto ser descodificada duas vezes) */
	return img && img->nh > 0 ? (float)img->nw / img->nh : 0;
}

void gv_icone_app(const char *nome, float tamanho) {
	char chave[256];
	snprintf(chave, sizeof(chave), "icone:%s", nome ? nome : "");
	struct imagem *img = nome && *nome ? pedir(chave, tamanho, tamanho, GV_AJUSTE_CONTER) : NULL;
	if (!img || img->erro) {
		/* sem ícone no tema: o desenho genérico do LUMNA */
		gv_icone("app", tamanho, gv_t.texto_secundario);
		return;
	}
	struct gv_extra *e = extra_imagem(img, GV_AJUSTE_CONTER);
	if (e) {
		e->imagem.fundo = (Clay_Color){ 0 }; /* um ícone a chegar não leva caixa por trás */
	}
	CLAY_AUTO_ID({
		.layout = { .sizing = { CLAY_SIZING_FIXED(tamanho), CLAY_SIZING_FIXED(tamanho) } },
		.custom = { .customData = e },
	}) {}
}

static void contar(gpointer chave, gpointer valor, gpointer dados) {
	(void)chave;
	struct imagem *img = valor;
	if (img->sup) {
		*(size_t *)dados += (size_t)cairo_image_surface_get_stride(img->sup) * img->sh;
	}
}

static void mais_velha(gpointer chave, gpointer valor, gpointer dados) {
	(void)chave;
	struct imagem *img = valor, **velha = dados;
	if (img->sup && img->uso < quadro && (!*velha || img->uso < (*velha)->uso)) {
		*velha = img;
	}
}

/* os desejos deste quadro vão para as threads, enquanto houver vaga; o resto se pede de novo no próximo quadro, se ainda estiver à vista */
static void despachar(void) {
	guint i = 0;
	for (; i < desejos->len && em_voo < em_voo_max; i++) {
		struct pedido *p = desejos->pdata[i];
		struct imagem *img = g_hash_table_lookup(imagens, p->chave);
		if (img && !img->pedida) {
			img->pedida = true;
			em_voo++;
			g_async_queue_push(pedidos, p);
		} else {
			g_free(p->chave);
			g_free(p);
		}
	}
	for (; i < desejos->len; i++) {
		struct pedido *p = desejos->pdata[i];
		g_free(p->chave);
		g_free(p);
	}
	g_ptr_array_set_size(desejos, 0);
}

void gv__imagens_fim_do_quadro(void) {
	if (!imagens) {
		return;
	}
	despachar();
	size_t total = 0;
	g_hash_table_foreach(imagens, contar, &total);
	/* passa do limite: saem as que não aparecem há mais tempo (as deste quadro ficam) */
	while (total > limite) {
		struct imagem *velha = NULL;
		g_hash_table_foreach(imagens, mais_velha, &velha);
		if (!velha) {
			break;
		}
		total -= (size_t)cairo_image_surface_get_stride(velha->sup) * velha->sh;
		cairo_surface_destroy(velha->sup);
		velha->sup = NULL;
		velha->sw = velha->sh = 0;
	}
	quadro++;
}
