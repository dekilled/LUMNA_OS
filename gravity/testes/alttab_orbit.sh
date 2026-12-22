#!/bin/sh
# O Alt+Tab no Orbit (sem tela, teclados falsos, três janelas de verdade): o primeiro Alt+Tab abre o painel (lumna-alttab) e já passa para a janela
# seguinte, Tab e Shift+Tab giram, soltar o Alt confirma e fecha, Esc cancela e devolve o foco a quem o tinha. Com uma janela só não abre painel.
# Uso: sh testes/alttab_orbit.sh <pasta do orbit> <pasta do gravity>
orbit=${1:?}; gravity=${2:?}
run=$(mktemp -d); chmod 700 "$run"; mkdir -p "$run/cfg" "$run/home" "$run/bin"
printf '#!/bin/sh\necho "$LUMNA_SAIDA" >> %s/alttab.chamadas\n' "$run" > "$run/bin/lumna-alttab"; chmod +x "$run/bin/lumna-alttab"
: > "$run/orbit.conf"
export PATH="$run/bin:$PATH" HOME="$run/home" XDG_CONFIG_HOME="$run/cfg" XDG_RUNTIME_DIR="$run" ORBIT_CONFIG="$run/orbit.conf"
ok=1
falha() { echo "FALHOU: $1" >&2; ok=0; }
(cd "$orbit" && LUMNA_TESTE_TECLADOS=1 WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=1 WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 ./orbit >"$run/log" 2>&1 &)
sleep 2.5; sock=$(ls "$run"/orbit.*.sock | head -1)
export WAYLAND_DISPLAY=$(basename "$sock" .sock | sed 's/^orbit\.//')
msg() { "$orbit/orbit-msg" -s "$sock" "$@"; }
tecla() { msg tecla_falsa 0 "$@" >/dev/null; sleep 0.2; }
estado() { msg alttab; }
aberto() { estado | grep -o '"aberto":[a-z]*' | cut -d: -f2; }
indice() { estado | grep -o '"i":[0-9]*' | cut -d: -f2; }
focada() { msg janelas | grep -o '"foco":true' | wc -l; }
ALT=56; TAB=15; SHIFT=42; ESC=1
# uma janela só: o Alt+Tab não abre painel
"$gravity/atlas" >/dev/null 2>&1 & sleep 2
tecla $ALT baixo; tecla $TAB; tecla $TAB cima; tecla $ALT cima
[ "$(aberto)" = false ] || falha "com uma janela só o Alt+Tab não devia abrir o painel"
[ -e "$run/alttab.chamadas" ] && falha "com uma janela só o lumna-alttab não devia ser chamado"
"$gravity/atlas" >/dev/null 2>&1 & sleep 1.5
"$gravity/atlas" >/dev/null 2>&1 & sleep 2
n=$(msg janelas | grep -o '"id":' | wc -l); [ "$n" -ge 3 ] || falha "esperava 3 janelas abertas (há $n)"
inicial=$(msg janelas | tr '{' '\n' | grep '"foco":true' | grep -o '"id":[0-9]*' | cut -d: -f2)
# 1. o primeiro Alt+Tab abre o painel, com a janela do foco primeiro e já passa para a seguinte
tecla $ALT baixo; tecla $TAB
[ "$(aberto)" = true ] || falha "Alt+Tab devia abrir o painel"
[ "$(indice)" = 1 ] || falha "o primeiro Tab devia ir para a segunda da lista (está em $(indice))"
estado | grep -q "\"n\":3" || falha "a lista devia ter as 3 janelas ($(estado))"
estado | grep -q '"app":"' || falha "cada item devia trazer o app ($(estado))"
tecla $TAB; [ "$(indice)" = 2 ] || falha "Tab devia ir para a terceira (está em $(indice))"
tecla $TAB; [ "$(indice)" = 0 ] || falha "Tab devia dar a volta (está em $(indice))"
tecla $SHIFT baixo; tecla $TAB; tecla $SHIFT cima
[ "$(indice)" = 2 ] || falha "Shift+Tab devia voltar (está em $(indice))"
# 2. soltar o Alt fecha e deixa a janela escolhida com o foco
tecla $TAB cima; tecla $ALT cima
[ "$(aberto)" = false ] || falha "soltar o Alt devia fechar o painel"
estado | grep -q '"fim":"confirmado"' || falha "soltar o Alt devia dizer confirmado ($(estado))"
escolhida=$(msg janelas | tr '{' '\n' | grep '"foco":true' | grep -o '"id":[0-9]*' | cut -d: -f2)
[ "$escolhida" != "$inicial" ] || falha "a janela escolhida devia ter o foco (era $inicial, continua $escolhida)"
# 3. Esc cancela e devolve o foco a quem o tinha
antes=$escolhida
tecla $ALT baixo; tecla $TAB; tecla $TAB
[ "$(aberto)" = true ] || falha "o segundo Alt+Tab devia abrir o painel de novo"
tecla $ESC
[ "$(aberto)" = false ] || falha "Esc devia fechar o painel"
estado | grep -q '"fim":"cancelado"' || falha "Esc devia dizer cancelado ($(estado))"
depois=$(msg janelas | tr '{' '\n' | grep '"foco":true' | grep -o '"id":[0-9]*' | cut -d: -f2)
[ "$depois" = "$antes" ] || falha "Esc devia devolver o foco a $antes (está em $depois)"
tecla $ALT cima
[ "$(aberto)" = false ] || falha "soltar o Alt depois do Esc não devia reabrir"
# 4. o painel foi chamado uma vez por Alt+Tab, na saída da janela
c=$(wc -l < "$run/alttab.chamadas" 2>/dev/null || echo 0)
[ "$c" = 2 ] || falha "o lumna-alttab devia ser chamado uma vez por Alt+Tab (chamadas: $c)"
pkill -x orbit; pkill -x atlas
[ $ok = 1 ] && echo "alttab no orbit: ok" || { echo "(log em $run)"; exit 1; }
