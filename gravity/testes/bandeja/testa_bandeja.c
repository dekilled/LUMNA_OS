/*
 * Cliente de teste da bandeja (servicos/bandeja.c) com várias barras, sem Orbit e sem tela. Modos:
 *   testa dono|hospede ROTULO SEGUNDOS   faz o papel de uma barra (dono = a principal, que é o watcher; hospede = a de outra tela). No fim imprime
 *                                        "RESULTADO ROTULO ids=a,b" com os itens que a bandeja dela mostra.
 *   testa item ID SEGUNDOS               faz o papel de um app (Steam, Discord...) que se registra no watcher uma vez só e fica vivo.
 */
#include "bandeja.h"

#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *item_xml =
	"<node><interface name='org.kde.StatusNotifierItem'>"
	"<property name='Id' type='s' access='read'/><property name='Title' type='s' access='read'/>"
	"<property name='IconName' type='s' access='read'/><property name='Status' type='s' access='read'/>"
	"<property name='ItemIsMenu' type='b' access='read'/></interface></node>";

static const char *item_id;

static GVariant *item_prop(GDBusConnection *c, const gchar *r, const gchar *o, const gchar *i, const gchar *nome, GError **e, gpointer d) {
	if (!strcmp(nome, "Id") || !strcmp(nome, "Title")) {
		return g_variant_new_string(item_id);
	}
	if (!strcmp(nome, "Status")) {
		return g_variant_new_string("Active");
	}
	if (!strcmp(nome, "ItemIsMenu")) {
		return g_variant_new_boolean(FALSE);
	}
	return g_variant_new_string("applications-games");
}
static const GDBusInterfaceVTable item_vtable = { .get_property = item_prop };

static void item_nome(GDBusConnection *c, const gchar *nome, gpointer d) {
	GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(item_xml, NULL);
	g_dbus_connection_register_object(c, "/StatusNotifierItem", info->interfaces[0], &item_vtable, NULL, NULL, NULL);
	/* o watcher pode ainda não existir: tenta por até 5 s, como um app de verdade que espera a bandeja aparecer */
	for (int i = 0; i < 50; i++) {
		GVariant *r = g_dbus_connection_call_sync(c, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher",
			"RegisterStatusNotifierItem", g_variant_new("(s)", nome), NULL, G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
		if (r) {
			g_variant_unref(r);
			printf("item %s registrado\n", item_id);
			fflush(stdout);
			return;
		}
		g_usleep(100000);
	}
	printf("item %s: sem watcher\n", item_id);
}

int main(int argc, char **argv) {
	if (argc < 4) {
		return 2;
	}
	int segundos = atoi(argv[3]);
	if (!strcmp(argv[1], "item")) {
		item_id = argv[2];
		char *nome = g_strdup_printf("org.lumna.teste.%s", argv[2]);
		g_bus_own_name(G_BUS_TYPE_SESSION, nome, G_BUS_NAME_OWNER_FLAGS_NONE, NULL, item_nome, NULL, NULL, NULL);
		GMainLoop *laco = g_main_loop_new(NULL, FALSE);
		g_timeout_add_seconds(segundos, (GSourceFunc)g_main_loop_quit, laco);
		g_main_loop_run(laco);
		return 0;
	}
	bandeja_iniciar(!strcmp(argv[1], "dono"));
	g_usleep((gulong)segundos * 1000000);
	struct bandeja_estado e;
	bandeja_estado_copiar(&e);
	printf("RESULTADO %s ids=", argv[2]);
	for (int i = 0; i < e.n; i++) {
		printf("%s%s", i ? "," : "", e.itens[i].id);
	}
	printf("\n");
	return 0;
}
