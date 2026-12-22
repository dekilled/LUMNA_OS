#!/bin/sh
# Onde o Gravity acha o ícone de um app: o nome com maiúscula (app_id "Blender" -> blender.svg do tema) e o app que ainda não está instalado (o AppStream,
# o que a Loja mostra). Usa uma pasta de dados de mentira. Uso: sh testes/icones.sh   (na pasta gravity)
aqui=$(cd "$(dirname "$0")" && pwd); g=$aqui/..
run=$(mktemp -d)
mkdir -p "$run/share/icons/hicolor/scalable/apps" "$run/share/swcatalog/icons/archlinux-arch-extra/64x64" "$run/share/swcatalog/icons/archlinux-arch-extra/128x128"
: > "$run/share/icons/hicolor/scalable/apps/blender.svg"
: > "$run/share/swcatalog/icons/archlinux-arch-extra/64x64/audacity_audacity.png"
: > "$run/share/swcatalog/icons/archlinux-arch-extra/128x128/kdenlive_org.kde.kdenlive.png"
cc -std=gnu11 -D_POSIX_C_SOURCE=200809L -w -I"$g/src" -I"$g/vendor/clay" -I"$g" $(pkg-config --cflags wayland-client wayland-cursor xkbcommon cairo pangocairo glib-2.0 gdk-pixbuf-2.0) -o "$run/acha" "$aqui/icones/acha_icone.c" "$g/libgravity.a" $(pkg-config --libs wayland-client wayland-cursor xkbcommon cairo pangocairo glib-2.0 gdk-pixbuf-2.0) -lm -ldl 2>"$run/cc.err" || { cat "$run/cc.err" | head; echo "não compilou o ajudante"; exit 1; }
out=$(XDG_DATA_HOME="$run/nada" XDG_DATA_DIRS="$run/share" HOME="$run/casa" "$run/acha" Blender audacity kdenlive inexistente)
ok=1
confere() { echo "$out" | grep -q "$1" || { echo "FALHOU: $2 ($out)" >&2; ok=0; }; }
confere "^Blender -> $run/share/icons/hicolor/scalable/apps/blender.svg" "o app_id Blender devia achar blender.svg"
confere "^audacity -> $run/share/swcatalog/.*/64x64/audacity_audacity.png" "um app não instalado devia achar o ícone do AppStream"
confere "^kdenlive -> $run/share/swcatalog/.*/128x128/kdenlive_org.kde.kdenlive.png" "o AppStream com nome de ícone composto"
confere "^inexistente -> -" "sem ícone nenhum, nada (cai no desenho genérico)"
# JPEG XL (o formato dos ícones do AppStream do Arch): o arquivo de teste é um quadrado vermelho de 16x16 (E02020), esticado para 32x32
P="wayland-client wayland-cursor xkbcommon cairo pangocairo glib-2.0 gdk-pixbuf-2.0"
cc -std=gnu11 -D_POSIX_C_SOURCE=200809L -w -I"$g/src" -I"$g/vendor/clay" -I"$g" $(pkg-config --cflags $P) -o "$run/jxl" "$aqui/icones/decodifica_jxl.c" "$g/libgravity.a" $(pkg-config --libs $P) -lm -ldl 2>"$run/cc2.err" || { head "$run/cc2.err"; echo "não compilou o ajudante de JXL"; exit 1; }
saida=$("$run/jxl" "$aqui/icones/vermelho.jxl" 32 32 "$run/v.png" 2>&1)
if echo "$saida" | grep -q "sem libjxl"; then
	echo "(JXL: a libjxl não está instalada aqui, parte pulada)"
else
	echo "$saida" | grep -q "natural 16x16" || { echo "FALHOU: o tamanho natural do .jxl ($saida)" >&2; ok=0; }
	echo "$saida" | grep -q "centro ffe02020" || { echo "FALHOU: a cor do centro do .jxl devia ser E02020 ($saida)" >&2; ok=0; }
	echo "$saida" | grep -q "ok 32x32" || { echo "FALHOU: o .jxl devia sair em 32x32 ($saida)" >&2; ok=0; }
	cp "$aqui/icones/vermelho.jxl" "$run/share/swcatalog/icons/archlinux-arch-extra/64x64/gimp_gimp.jxl"
	out2=$(XDG_DATA_HOME="$run/nada" XDG_DATA_DIRS="$run/share" HOME="$run/casa" "$run/acha" gimp)
	echo "$out2" | grep -q "gimp_gimp.jxl" || { echo "FALHOU: o ícone .jxl do AppStream devia ser achado ($out2)" >&2; ok=0; }
fi
[ $ok = 1 ] && echo "ícones (maiúscula e AppStream): ok" || exit 1
