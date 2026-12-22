/* Chama o achar_icone() do Gravity (o de dentro do gv_imagem.c) com os nomes dados e imprime o caminho achado ou "-". Só para os testes. */
#include "../../src/gv_imagem.c"
int main(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		char *c = achar_icone(argv[i], 64);
		printf("%s -> %s\n", argv[i], c ? c : "-");
		g_free(c);
	}
	return 0;
}
