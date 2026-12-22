# Pontas soltas (lista do Eric, 2026-12-21)

A lista de 20 itens que o Eric levantou, **distribuída pelas áreas** (regra do LEIAME: cada chat mexe na sua área; o que é de outra área vai para a seção
"Recebido de outras áreas" dela). Foi feita com uma conferência rápida no código; "Achado" diz o que o repositório mostra, **não** o que o PC do Eric prova.
**Depois desta lista:** o desempenho em jogos (CS2, `docs/areas/GAMING.md`). O plano da base CachyOS e do kernel próprio está guardado em `docs/PLANO-BASE-CACHYOS.md`.

| # | Item | Área | Achado |
|---|---|---|---|
| 1 | `multilib`, chaveiro populado, `base-devel`, `git` | Hardware (ISO) | `base-devel` e `git` já são dependências do `lumna-session`; o chaveiro é populado (`lumna-keyring`, `lumna-install`); **o ISO não liga o `multilib`** (nenhuma linha em `iso/` ou `lumna-install`); o `lumna-pkg` só tem a chave liga/desliga |
| 2 | `yay` e `paru` pré-instalados | Hardware (ISO) | não estão em `iso/packages.x86_64` (a Loja usa o que estiver instalado) |
| 3 | Flatpak + Flathub, AppImage (`fuse2`) | Hardware (ISO) + Painel | `flatpak` é dependência; falta conferir o Flathub configurado e o `fuse2` |
| 4 | Steam pré-instalada com `lib32-vulkan-radeon` | Gaming (+ ISO) | depende do item 1 (`multilib`) |
| 5 | "Instaladores de apps limitados pelo `.conf`" | **a esclarecer com o Eric** | não ficou claro qual `.conf` (o `pacman.conf`? o `lumna-pkg`?) |
| 6 | HDDs/SSDs montados desde o boot | Hardware | é a pendência 1 da área (decisão: permissão no Painel) |
| 7 | NetworkManager habilitado de fábrica | Hardware | **já feito no build** (`iso/build.sh` liga o serviço); conferir no PC |
| 8 | Wi-Fi na tela inicial pedindo senha | Hardware / Painel | é a tela de login (`lumna-entrada`); depende do 7 |
| 9 | VPN e proxy para configurar | Painel | páginas VPN estavam na "fase 2" do `PLANO-ISO.md` |
| 10 | Barra de endereço não deixa colar | Desktop **se for o Atlas**; Mídia se for o navegador | **a esclarecer**: no repositório o Atlas é o gerenciador de arquivos |
| 11 | Seletor de arquivos do upload não mostra HDD/SSD | **Desktop** | **corrigido** (era a lateral do Atlas no modo seletor, sem unidades; agora tem a seção Dispositivos); falta o teste D-13. Um disco que não monta no boot continua sendo o item 6 |
| 12 | Dock vindo com o Thunar | **Desktop** | **não é bug do repositório**: `session/dock-padrao` não tem Thunar; está no `~/.config/lumna/dock` do Eric, é só tirar a linha |
| 13 | Ícones da topbar muito espaçados | **Desktop** | **ajustado** (botão 40→34 px, vão 6→4); falta o Eric dizer se ficou bom (D-14) |
| 14 | Steam do monitor 1 só aparece na topbar do monitor 2 | **Desktop** | **causa achada e corrigida** (a bandeja: cada barra tomava o nome do watcher da outra); falta o teste D-12 no PC. Se a Steam nem abre, é o 19 |
| 15 | Alt+Tab sem overlay | **Desktop** | **v1 pronta** (painel com ícone e nome, Esc cancela); falta o teste D-15 e a v2 com miniaturas |
| 16 | Ícones faltando em todo lugar | **Desktop** (lançador, dock, barra) | **parcial**: Blender na dock e ícones da Loja (AppStream) corrigidos, falta o teste D-16; o ícone que demora no menu de apps não foi investigado |
| 17 | Wallpaper realista não aplicado | Painel (Aparência) | a imagem precisa ser anexada de novo |
| 18 | Voz padrão da Emma em tom masculino | Emma (fora das áreas) | o TTS é o Pocket TTS (`docs/EMMA.md`) |
| 19 | Steam não abre | Gaming | falta a saída do `steam` no terminal |
| 20 | Nome do navegador | decisão do Eric (Mídia) | não é código: é escolher o nome |

## Para este chat (Desktop e Orbit)

Ordem sugerida: **14, 15, 11, 12, 13, 16** (e o 10 se for o Atlas). O 15 pede esboço antes; o 14 e o 11 pedem a descrição do que o Eric viu.
