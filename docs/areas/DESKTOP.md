# Área: Desktop e Orbit

Leia antes o [LEIAME.md](LEIAME.md). Área sugerida pela Claudia e aprovada pelo Eric (2026-11-17): o compositor e o dia a dia do Desktop.

## Escopo

O **Orbit** (o compositor: janelas livres, encaixe e multitarefa, foco, multi-monitor, XWayland, animações de janela, carrossel de modos,
espaços), a **dock**, a **barra** de cima, o **lançador**, a área de trabalho (ícones) e os apps do dia a dia: **Atlas** (arquivos), **Música**,
**Galeria** (e o player de vídeo), **Signals** (editor), **Captura**, **Calculadora**, **Processos** (Ctrl+Shift+Esc).

## Onde fica

- Orbit: `orbit/` (C, wlroots 0.18/0.20). Encaixe: `float.c`; arranjo: `arrange.c`; foco: `view.c`; X11: `xwl.c`; animação: `anim.c`, `winanim.c`;
  dock/foreign-toplevel: `foreign.c`; comandos: `ipc.c` + `orbit-msg`. Guia: `orbit/leiame.txt`.
- Testes do Orbit: `orbit/testes-encaixe/` (encaixe, divisas, dock, menu X11; ver o LEIAME de lá), `orbit/testes-foco/` (`foco.py`, `saida.py`),
  `orbit/testes-arrasto/` (roteiros antigos), `orbit/regressao.sh`.
- Apps: `gravity/exemplos/{dock,barra,lancador,atlas,captura,signals,processos}.c`, `gravity/exemplos/musica/`, `gravity/exemplos/galeria/`.
  Docs: `docs/DESKTOP.md`, `docs/ATLAS.md`, `docs/MUSICA.md`, `docs/GALERIA.md`, `docs/CAPTURA.md`, `docs/SIGNALS.md`, `docs/MODOS.md`.

## Estado

- **Encaixe novo** (2026-11-17, `8597b85`): só pelo cursor (faixa de 24 px); meio da lateral = metade, terço de cima/baixo = canto (grade de 4);
  janela encaixada esconde a dock e vai até a borda de baixo; arrastar a divisa redimensiona as janelas encaixadas juntas. O Eric testou:
  **funciona, com uma pequena inconsistência no resize** (ainda não descrita).
- **Menu de clique direito no outro monitor:** corrigido (`e73bed0`, a janela X11 não sabia a própria posição) e **confirmado pelo Eric**.
- **xdg-foreign v1 e v2** (2026-11-26, `orbit/protocolos.c`): o Orbit anuncia exporter/importer nas duas versões (registro único do wlroots). Testado só aqui,
  headless, com `orbit/testes-protocolos/teste_foreign.sh` (app + portal de mentira; controle negativo feito). **Não faz** ainda o diálogo ficar por cima da
  janela-pai: o Orbit não trata janela-filha (`set_parent`) em lugar nenhum; isso é decisão de produto (ver pendência 7).
- **Bandeja nas barras de todos os monitores** (2026-12-21, item 14 da lista, `gravity/servicos/bandeja.c`): cada barra (a principal e a de cada outro monitor) tomava o nome
  `org.kde.StatusNotifierWatcher` da anterior (`REPLACE`), e o app, que se registra uma vez só, ficava só na bandeja de quem era o dono na hora. Agora **só a barra
  principal é o watcher**; as das outras telas são "hóspedes" (leem a lista do watcher e acompanham `StatusNotifierItemRegistered`). Testado só aqui, no D-Bus de sessão de
  teste, com processos reais da bandeja e apps falsos (`gravity/testes/bandeja_hospede.sh`; o controle negativo reproduz o defeito). **Não** subi duas telas com a barra de verdade
  nem compilei a `barra.c` inteira neste container; o CI compila o pacote. Falta o Eric (teste D-12).
- **Seletor de arquivos com os discos** (2026-12-21, item 11 da lista, `gravity/exemplos/atlas.c`): o seletor do sistema é o Atlas em `--escolher` e não abre no Início, que era o
  único lugar com as unidades; a lateral só tinha Espaços, Coleções, Rede e Lixeira. Agora o **seletor** (só ele, o Atlas normal não mudou) tem a seção **Dispositivos**: unidades
  montadas (tocar abre) e discos ligados não montados (**Montar**: monta e abre, o mesmo código do Início). Testado aqui no Orbit headless com lsblk e udisksctl de mentira
  (`gravity/testes/atlas/teste_escolher_discos.py`; controle negativo feito; os testes antigos do seletor e dos discos continuam passando; vi a captura de tela). Disco não montado
  que o `lsblk` não considera "para montar" não aparece. Falta o Eric (D-13).
- **Alt+Tab com painel (v1)** (item 15, esboço do Eric): o Orbit abre o `lumna-alttab` (`gravity/exemplos/alttab.c`, camada overlay como o carrossel) no primeiro Alt+Tab com duas
  janelas ou mais e avisa pelo evento `alttab`; o painel pergunta `orbit-msg alttab` (lista em ordem de uso, índice, espaço). Mantive o comportamento de sempre (cada Tab já traz a janela);
  soltar o Alt confirma, **Esc cancela e devolve o foco** (novo), sem painel com uma janela só. Config: `orbit.ini [geral] alttab = comando`. Testado aqui no Orbit headless com teclado
  falso e 3 janelas (`gravity/testes/alttab_orbit.sh`, controle negativo feito; vi a captura). **Falta a v2: miniaturas das janelas** (precisa capturar cada janela; decisão aberta) e
  o Eric testar no PC (D-15). No container não há tema de ícones: o ícone dos cartões só foi visto como quadrado de reserva.
- **Ícones que faltavam** (item 16, `gravity/src/gv_imagem.c`, `gravity/exemplos/dock.c`): (1) **dock**: janela aberta e não fixa usava o `app_id` cru como nome do ícone e o app_id "Blender"
  nunca achava `blender.svg` (o sistema de arquivos distingue maiúscula); agora a dock usa o `Icon=` do `.desktop` (guardado por app_id) e o Gravity tenta o nome em minúsculas; (2) **Loja**: o app
  que ainda não está instalado não tem ícone no disco; agora cai para o ícone do **AppStream** (`/usr/share/swcatalog/icons/...`, pacote `archlinux-appstream-data`, posto no ISO e como dependência
  do `lumna-gravity`). **Os ícones do AppStream do Arch são todos `.jxl` (JPEG XL)** (conferi no pacote real, 1399 arquivos) e o Arch não tem carregador de JXL para o gdk-pixbuf: por isso o
  Gravity ganhou `src/gv_jxl.c` (libjxl por dlopen, como o librsvg), e o pacote `libjxl` entrou como dependência e no ISO e no CI (`pacotes.yml`). Decodifiquei o ícone real do Audacity aqui. Testado com pastas de dados de mentira (`gravity/testes/icones.sh`, controle negativo feito) e a dock continua passando seus testes; **não vi na Loja nem na dock reais** (D-16).
  **Não resolvido:** o ícone que "demora para aparecer" no menu de apps depois de instalar (não investigado), e o Audacity pode ter outra causa se ele já estiver instalado e mesmo assim sem ícone.
- **Ideia guardada, NÃO pedida** (Eric, 2026-12-22): na bandeja, o ícone de um app (ex.: Steam) talvez devesse aparecer **só na barra do monitor onde o app abriu**. A correção de hoje (D-12) mostra
  em todas as barras, e o Eric aceitou assim por enquanto. Só mexer se ele pedir de novo, com a regra especificada.
- **Ícones da barra mais juntos** (item 13): botões de 40 para 34 px e vão de 6 para 4 (`BARRA_ICONE_L` e `BARRA_ICONE_GAP`). Número escolhido pela Claudia, sem ver a tela do Eric: falta ele dizer
  se ficou bom (D-14).
- Foco (a janela usada mais recentemente recebe o foco) e o Orbit não abortar mais ao sair: corrigidos; foco confirmado no PC.

## Pendências

1. **A inconsistência no resize das janelas encaixadas:** pedir ao Eric o que acontece (qual divisa, com quantas janelas, o que esperava). Suspeitos:
   a faixa de pegar a divisa é só de 6 px dentro da janela (o espaço entre as janelas não pega); a prévia do encaixe aparece com a dock ainda à
   vista (menor) e a janela cresce ao soltar; app com tamanho mínimo próprio.
2. Cantos pelo teclado (Super+setas só faz as metades).
3. Menu de contexto do **Chromium/CEF** (Wayland, `xdg_popup`): não reproduzido; se errar, o Orbit grava `menu da janela APP: ...` no log.
4. Barra de título do Firefox completa no estilo do LUMNA; `app_id` do Spotify para a barra do Orbit.
5. Música: crash logo depois de tocar com HDD recém-montado (pedir o log); letra sem sincronia.
6. Itens antigos sem confirmação no PC (TESTES-ISO 2.469 a 2.483): menu de contexto de arquivos, animações de janela e do lançador, Atlas e Música
   estreitos, captura "última área".
7. **Janela-filha (xdg_toplevel `parent`, inclusive a importada pelo xdg-foreign):** hoje o diálogo não fica sobre a janela-pai nem acompanha ela. Perguntar ao Eric
   o comportamento que quer (sempre por cima, centralizar sobre a pai, modal) antes de mexer.
8. ~~Creality Print: dropdowns da barra lateral direita~~ **Encerrada (2026-11-26): bug do próprio Creality Print.** O Eric confirmou que ele também falha no BigLinux
   (mais polido que o LUMNA). Não é o Orbit nem o xdg-foreign. Não mexer; o `testes-encaixe/combo_gtk.c` fica só como cliente de apoio para popups futuros.
9. **Pontas soltas da lista do Eric (2026-12-21, `docs/areas/PONTAS-SOLTAS.md`)**, na ordem sugerida: (14) ~~a Steam do monitor 1 só aparece na barra do monitor 2~~ **corrigido, falta o teste D-12 no PC**;
   (15) ~~Alt+Tab sem overlay~~ **v1 pronta, falta o Eric testar (D-15) e a v2 com miniaturas**; (11) ~~o seletor de arquivos do upload não mostra
   HDD/SSD~~ **corrigido, falta o teste D-13** (não era o `portal.c`: era a lateral do Atlas em modo seletor, sem unidades); (12) ~~dock com Thunar~~ **não é bug do repositório**: a dock padrão (`session/dock-padrao`) não tem Thunar, ele está no `~/.config/lumna/dock` do Eric
   (o `/etc/skel` só vale para usuário novo): tirar a linha de lá;
   (13) ~~ícones da barra muito espaçados~~ **ajustado, falta o Eric dizer se ficou bom (D-14)**; (16) ícones faltando (pedir exemplos); (10) a barra de endereço não deixa colar, se for a do Atlas.

## Para o Eric conferir

No registro de testes: `python3 docs/testes/teste.py lista Desktop` (pendentes) e `lista Desktop falhou`. Os itens recentes:

- [ ] Descrever a inconsistência do resize (pendência 1).
- [ ] A faixa de 24 px do encaixe está boa de acertar?
- [ ] xdg-foreign: depois de atualizar o `lumna-orbit` e sair/entrar na sessão, `wayland-info | grep xdg_` mostra os 4 globais, e o app que precisava dele funciona (D-11).

## Confirmado no PC

- Foco (2026-11-16); clique direito no cursor em janela encaixada/arrastada (2026-11-17); encaixe lado a lado e em grade (2026-11-17, com a ressalva do resize).

## Decisões já tomadas

- Encaixe: o cursor manda, não a borda da janela; metade no meio da lateral, canto nos terços; a dock se esconde com janela encaixada.
- Carrossel de espaços sem miniaturas reais da tela.

## Recebido de outras áreas

- **Atlas, Ctrl+L: o Tab não completa** (teste T2.83, falhou, Eric no PC, 2026-11-17). O campo abre e dá para digitar, mas o Tab só tira o foco do campo.
  O doc (`docs/ATLAS.md`, "O caminho digitado") e o código (`atlas.c`: `editar_caminho_completar` ~l.1607 e o tratamento do Tab ~l.4587, com
  `gv_teclado_cru()`) dizem que Tab completa e entra na pasta. Possíveis causas a olhar: o Tab chegando ao foco do Gravity antes do ramo do
  `editando_caminho`; ou a lista `sug` vazia no momento do Tab (o `return` silencioso). **Confirmado pelo Eric (com captura):** a lista de sugestões APARECE (ex.: digitando `/usr/in` mostra "include /usr/include" e a legenda "Tab Completar"), então `sug` não está vazia: o defeito é o Tab não chegar ao ramo `editar_caminho_completar` (o foco do Gravity o consome antes).
- **Atlas, abas: o anel de foco não acompanha a aba ativa** (teste T2.95, visual; Eric, com capturas, 2026-11-17). Tudo funciona, mas ao trocar de aba com
  Ctrl+Tab o destaque violeta vai para a aba nova e o contorno de foco do teclado (o do Tab) continua no botão X de outra aba. O foco do Tab e a aba ativa
  andam separados; o Eric pediu um ajuste para ficarem juntos (ou ao menos o anel não ficar parado num X que não é o da aba ativa). Detalhe estético, sem pressa.
