/* Decodifica um .jxl com o Gravity (gv_jxl.c) e grava num PNG: decodifica_jxl ENTRADA.jxl LARGURA ALTURA SAIDA.png. Só para os testes. */
#include "../../src/gv_interno.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
	if (argc < 5) {
		return 2;
	}
	int nw = 0, nh = 0;
	if (!gv__jxl_disponivel()) {
		printf("sem libjxl\n");
		return 3;
	}
	if (!gv__jxl_tamanho(argv[1], &nw, &nh)) {
		printf("tamanho: falhou\n");
		return 1;
	}
	printf("natural %dx%d\n", nw, nh);
	cairo_surface_t *s = gv__jxl_rasterizar(argv[1], atoi(argv[2]), atoi(argv[3]));
	if (!s) {
		printf("rasterizar: falhou\n");
		return 1;
	}
	cairo_surface_write_to_png(s, argv[4]);
	cairo_surface_flush(s);
	int cw = cairo_image_surface_get_width(s), ch = cairo_image_surface_get_height(s);
	unsigned int px = ((unsigned int *)(cairo_image_surface_get_data(s) + (size_t)(ch / 2) * cairo_image_surface_get_stride(s)))[cw / 2];
	printf("centro %08x\n", px);
	printf("ok %dx%d\n", cairo_image_surface_get_width(s), cairo_image_surface_get_height(s));
	return 0;
}
