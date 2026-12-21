#!/bin/sh
# A bandeja em duas barras (a principal e a de outro monitor): o app que se registra UMA vez (o Steam, o Discord) tem de aparecer nas DUAS.
# Antes, cada barra tomava o nome org.kde.StatusNotifierWatcher da anterior, e o app só aparecia na bandeja de quem era o dono na hora (a Steam do monitor 1
# só na barra do monitor 2). Num D-Bus de sessão de teste, sem Orbit: processos reais da bandeja, e apps falsos que se registram em momentos diferentes.
#   sh testes/bandeja_hospede.sh            o teste (tem de passar)
#   sh testes/bandeja_hospede.sh controle   o controle negativo: as duas barras disputam o nome como antes (tem de reproduzir o defeito)
gravity=$(cd "$(dirname "$0")/.." && pwd)
run=$(mktemp -d); chmod 700 "$run"
cc -g -Wall -I"$gravity/servicos" -o "$run/testa" "$gravity/testes/bandeja/testa_bandeja.c" "$gravity/servicos/bandeja.c" $(pkg-config --cflags --libs gio-2.0 cairo) || exit 1
if [ "$1" = controle ]; then segunda=dono; else segunda=hospede; fi
export run segunda
dbus-run-session -- sh -c '
	t="$run/testa"
	$t dono principal 8 > "$run/a.txt" 2>&1 &
	sleep 1
	$t item steam 12 > "$run/i1.txt" 2>&1 &     # o Steam abre com só a barra principal no ar
	sleep 1
	$t $segunda tela2 5 > "$run/b.txt" 2>&1 &   # o monitor 2 liga: a barra dele sobe depois (tem de achar o Steam que já estava)
	sleep 1
	$t item discord 10 > "$run/i2.txt" 2>&1 &   # o Discord abre com as duas barras no ar
	wait
'
a=$(sed -n 's/^RESULTADO principal ids=//p' "$run/a.txt"); b=$(sed -n 's/^RESULTADO tela2 ids=//p' "$run/b.txt")
echo "barra principal: [$a]"; echo "barra da tela 2: [$b]"
tem() { echo ",$1," | grep -q ",$2,"; }
falhas=0
if [ "$1" = controle ]; then
	# o defeito de antes: cada app só na bandeja de uma barra (a principal sem o Discord, a da tela 2 sem o Steam)
	if tem "$a" discord || tem "$b" steam; then echo "CONTROLE NAO REPRODUZIU O DEFEITO (o teste não prova nada)"; falhas=1; else echo "controle: defeito reproduzido (cada app só numa barra)"; fi
else
	for quem in "principal:$a" "tela2:$b"; do
		for app in steam discord; do
			tem "${quem#*:}" "$app" || { echo "FALHOU: o $app não aparece na bandeja da barra ${quem%%:*}"; falhas=$((falhas + 1)); }
		done
	done
	[ "$falhas" -eq 0 ] && echo "bandeja nas duas barras: ok"
fi
[ "$falhas" -eq 0 ] || { echo "(arquivos em $run)"; exit 1; }
rm -rf "$run"
