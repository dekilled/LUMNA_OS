/*
 * Imagens JPEG XL (.jxl) pela libjxl, carregada na hora (dlopen, como o librsvg em gv_rsvg.c). Existe por causa da Loja: os ícones do AppStream do Arch
 * (pacote archlinux-appstream-data, /usr/share/swcatalog/icons/...) são todos .jxl, e o Arch não tem carregador de JXL para o gdk-pixbuf. Sem a biblioteca
 * (ou sem os cabeçalhos na hora de compilar) tudo devolve falso e o ícone genérico fica.
 */
#include "gv_interno.h"

#include <dlfcn.h>
#include <glib.h>
#include <string.h>

#if __has_include(<jxl/decode.h>)
#include <jxl/decode.h>
#define GV_TEM_JXL 1
#endif

bool gv__eh_jxl(const char *caminho) {
	size_t n = caminho ? strlen(caminho) : 0;
	return n > 4 && !g_ascii_strcasecmp(caminho + n - 4, ".jxl");
}

#ifdef GV_TEM_JXL

static JxlDecoder *(*f_criar)(const JxlMemoryManager *);
static void (*f_destruir)(JxlDecoder *);
static JxlDecoderStatus (*f_assinar)(JxlDecoder *, int);
static JxlDecoderStatus (*f_entrada)(JxlDecoder *, const uint8_t *, size_t);
static void (*f_fechar)(JxlDecoder *);
static JxlDecoderStatus (*f_processar)(JxlDecoder *);
static JxlDecoderStatus (*f_info)(const JxlDecoder *, JxlBasicInfo *);
static JxlDecoderStatus (*f_tam_saida)(const JxlDecoder *, const JxlPixelFormat *, size_t *);
static JxlDecoderStatus (*f_saida)(JxlDecoder *, const JxlPixelFormat *, void *, size_t);
static bool lib_ok;

static void carregar(void) {
	static gsize feito = 0;
	if (g_once_init_enter(&feito)) {
		static const char *const nomes[] = { "libjxl.so.0.13", "libjxl.so.0.12", "libjxl.so.0.11", "libjxl.so.0.10", "libjxl.so.0.9", "libjxl.so.0.8", "libjxl.so.0.7", "libjxl.so" };
		void *h = NULL;
		for (size_t i = 0; i < G_N_ELEMENTS(nomes) && !h; i++) {
			h = dlopen(nomes[i], RTLD_LAZY | RTLD_LOCAL);
		}
		if (h) {
			f_criar = (JxlDecoder * (*)(const JxlMemoryManager *)) dlsym(h, "JxlDecoderCreate");
			f_destruir = (void (*)(JxlDecoder *))dlsym(h, "JxlDecoderDestroy");
			f_assinar = (JxlDecoderStatus(*)(JxlDecoder *, int))dlsym(h, "JxlDecoderSubscribeEvents");
			f_entrada = (JxlDecoderStatus(*)(JxlDecoder *, const uint8_t *, size_t))dlsym(h, "JxlDecoderSetInput");
			f_fechar = (void (*)(JxlDecoder *))dlsym(h, "JxlDecoderCloseInput");
			f_processar = (JxlDecoderStatus(*)(JxlDecoder *))dlsym(h, "JxlDecoderProcessInput");
			f_info = (JxlDecoderStatus(*)(const JxlDecoder *, JxlBasicInfo *))dlsym(h, "JxlDecoderGetBasicInfo");
			f_tam_saida = (JxlDecoderStatus(*)(const JxlDecoder *, const JxlPixelFormat *, size_t *))dlsym(h, "JxlDecoderImageOutBufferSize");
			f_saida = (JxlDecoderStatus(*)(JxlDecoder *, const JxlPixelFormat *, void *, size_t))dlsym(h, "JxlDecoderSetImageOutBuffer");
			lib_ok = f_criar && f_destruir && f_assinar && f_entrada && f_fechar && f_processar && f_info && f_tam_saida && f_saida;
		}
		g_once_init_leave(&feito, 1);
	}
}

/* decodifica para RGBA de 8 bits (sem pré-multiplicar); com so_tamanho, só lê a largura e a altura */
static bool decodificar(const char *caminho, int *w, int *h, uint8_t **rgba, bool so_tamanho) {
	carregar();
	if (!lib_ok || !caminho) {
		return false;
	}
	gchar *dados = NULL;
	gsize n = 0;
	if (!g_file_get_contents(caminho, &dados, &n, NULL) || n > (32u << 20)) {
		g_free(dados);
		return false;
	}
	bool ok = false;
	uint8_t *pixels = NULL;
	JxlDecoder *d = f_criar(NULL);
	JxlPixelFormat fmt = { 4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0 };
	if (d && f_assinar(d, JXL_DEC_BASIC_INFO | JXL_DEC_FULL_IMAGE) == JXL_DEC_SUCCESS && f_entrada(d, (const uint8_t *)dados, n) == JXL_DEC_SUCCESS) {
		f_fechar(d);
		for (;;) {
			JxlDecoderStatus st = f_processar(d);
			if (st == JXL_DEC_BASIC_INFO) {
				JxlBasicInfo info;
				if (f_info(d, &info) != JXL_DEC_SUCCESS || info.xsize == 0 || info.ysize == 0 || info.xsize > 4096 || info.ysize > 4096) {
					break;
				}
				*w = (int)info.xsize;
				*h = (int)info.ysize;
				if (so_tamanho) {
					ok = true;
					break;
				}
			} else if (st == JXL_DEC_NEED_IMAGE_OUT_BUFFER) {
				size_t tam = 0;
				if (f_tam_saida(d, &fmt, &tam) != JXL_DEC_SUCCESS || tam != (size_t)(*w) * (size_t)(*h) * 4) {
					break;
				}
				pixels = g_malloc(tam);
				if (f_saida(d, &fmt, pixels, tam) != JXL_DEC_SUCCESS) {
					break;
				}
			} else if (st == JXL_DEC_FULL_IMAGE) {
				ok = pixels != NULL;
				break;
			} else if (st == JXL_DEC_SUCCESS) {
				ok = pixels != NULL;
				break;
			} else {
				break; /* erro, ou pedido de mais dados que não existem */
			}
		}
	}
	if (d) {
		f_destruir(d);
	}
	g_free(dados);
	if (ok && !so_tamanho) {
		*rgba = pixels;
	} else {
		g_free(pixels);
	}
	return ok;
}

bool gv__jxl_disponivel(void) {
	carregar();
	return lib_ok;
}

bool gv__jxl_tamanho(const char *caminho, int *w, int *h) {
	return decodificar(caminho, w, h, NULL, true);
}

/* desenha a imagem inteira, esticada para caber em w x h, numa superfície ARGB32 pré-multiplicada */
cairo_surface_t *gv__jxl_rasterizar(const char *caminho, int w, int h) {
	int nw = 0, nh = 0;
	uint8_t *rgba = NULL;
	if (w < 1 || h < 1 || !decodificar(caminho, &nw, &nh, &rgba, false)) {
		return NULL;
	}
	cairo_surface_t *orig = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, nw, nh);
	if (cairo_surface_status(orig) != CAIRO_STATUS_SUCCESS) {
		g_free(rgba);
		cairo_surface_destroy(orig);
		return NULL;
	}
	cairo_surface_flush(orig);
	uint8_t *dest = cairo_image_surface_get_data(orig);
	int passo = cairo_image_surface_get_stride(orig);
	for (int y = 0; y < nh; y++) {
		uint32_t *linha = (uint32_t *)(dest + (size_t)y * passo);
		for (int x = 0; x < nw; x++) {
			const uint8_t *p = rgba + ((size_t)y * nw + x) * 4;
			uint32_t a = p[3];
			linha[x] = (a << 24) | (((p[0] * a + 127) / 255) << 16) | (((p[1] * a + 127) / 255) << 8) | ((p[2] * a + 127) / 255);
		}
	}
	cairo_surface_mark_dirty(orig);
	g_free(rgba);
	if (nw == w && nh == h) {
		return orig;
	}
	cairo_surface_t *sup = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
	cairo_t *cr = cairo_create(sup);
	cairo_scale(cr, (double)w / nw, (double)h / nh);
	cairo_set_source_surface(cr, orig, 0, 0);
	cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
	cairo_paint(cr);
	cairo_destroy(cr);
	cairo_surface_destroy(orig);
	return sup;
}

#else /* sem os cabeçalhos da libjxl: nada de JXL */

bool gv__jxl_disponivel(void) {
	return false;
}
bool gv__jxl_tamanho(const char *caminho, int *w, int *h) {
	(void)caminho;
	(void)w;
	(void)h;
	return false;
}
cairo_surface_t *gv__jxl_rasterizar(const char *caminho, int w, int h) {
	(void)caminho;
	(void)w;
	(void)h;
	return NULL;
}

#endif
