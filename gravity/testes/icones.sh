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
[ $ok = 1 ] && echo "ícones (maiúscula e AppStream): ok" || exit 1
