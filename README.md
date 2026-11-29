# Tekken 5 Recomp — recompilação de PS2 para PC (Windows e Vulkan)

**Tekken 5 Recomp** é um projeto de fãs que roda Tekken 5 de PlayStation 2 no PC com Windows x64 e renderização Vulkan. O launcher em português recompila o jogo localmente a partir da sua própria ISO da edição americana de PS2 (SLUS-21059, v1.00).

**English:** Tekken 5 Recomp is a fan-made PS2-to-PC recompilation of Tekken 5 for Windows x64 with Vulkan rendering. It builds locally from your own NTSC-U PlayStation 2 disc image.

**[Baixar o launcher para Windows x64 no GitHub Releases](https://github.com/rogerddr3/tekken5-vulkan/releases)**

## Primeira execução

1. Baixe o instalador para Windows x64. [Tekken5Recomp-Setup.exe](https://github.com/rogerddr3/tekken5-vulkan/releases/latest/download/Tekken5Recomp-Setup.exe)
2. Execute o instalador e selecione sua ISO americana de Tekken 5 (SLUS-21059, v1.00) no launcher. Em **Início**, clique em **Preparar jogo**. O instalador inclui as ferramentas de compilação.
3. Depois do preparo, clique em **Jogar**. O botão **Xbox / Guide** do controle abre o menu extra durante o jogo.

Na versão **0.2.1**, a aba **Gráficos** mostra a resolução de entrada e saída do FSR. Para suavizar as bordas das lutas em Full HD, selecione **AMD FSR 4.1**, **Native AA** e a saída **1920 × 1080**, inclusive em um monitor 4K.

A versão **0.2.0** inclui **Devil Within** e os três títulos de **Arcade History**. Quem usa a 0.1.5 pode atualizar pelo menu de versões do launcher. O primeiro **Jogar** recompila os programas adicionais.

## Opções

Na v0.1.2, **Jogar** prepara os shaders Vulkan de desenho e de mipmaps antes de entrar no jogo. Em 1×, o renderer também prepara as combinações de estado gráfico conhecidas para a placa. Em 2×, 3× e 4×, ele reaproveita as texturas já decodificadas.

Ao atualizar, o primeiro **Jogar** recompila o executável local. Se uma luta revelar novos microprogramas das unidades vetoriais do PS2, o launcher os incorpora na próxima abertura. O andamento fica em `compilacao.log`. O indicador de CPU na janela soma o trabalho das threads do processo. Uma leitura de 100% equivale a um processador lógico ocupado.

Em **Gráficos → Proporção da tela**, escolha **16:9 · Panorâmico** (padrão) ou **4:3 · Original**. A escolha vale ao abrir o jogo em janela ou em tela cheia e pode ser usada junto com um patch de dados da aba Mods.

O launcher ajusta um byte da opção de tela do disco americano e solicita a mesma proporção ao renderer Vulkan. No Story Battle, o modo panorâmico original aproxima a câmera e mostra menos da arena na vertical. A referência para o endereço da opção de tela está no [catálogo de patches PS2-Widescreen](https://github.com/PS2-Widescreen/OPL-Widescreen-Cheats/blob/main/CHT/SLUS_210.59.cht).

- **Gráficos** permite alternar entre janela e tela cheia. Na v0.1.3, o VSync vem ligado e pode ser desativado. As escalas internas nas lutas são 1× (original), 2×, 3× (1920 × 1344, largura Full HD), 4× (2560 × 1792, largura Quad HD) e 6× (3840 × 2688, largura 4K UHD experimental). A configuração inicial é 1×. A imagem é ajustada à janela ou à tela após a renderização.
- Nos testes em três arenas na Radeon RX 6600, a escala 3× ficou perto de 60 FPS. Em 6× com VSync, as medianas foram de 22 FPS na cidade, 20 FPS no campo ao luar e 11 FPS no templo em chamas.
- **Mods** permite ativar um patch de dados por vez, no formato de texto do ps2-native-recomp (momento, endereço hexadecimal, largura em bytes, valor hexadecimal). Use patches feitos para a edição americana.
- **Lançamentos** verifica as versões do launcher no GitHub e instala o pacote escolhido. O atualizador mantém a compilação local, o perfil e o cartão de memória.

O perfil fica em `tekken5-perfil.xml`. O cartão de memória fica em `ps2-native-recomp/games/tekken5/tekken5.ps2`. A imagem testada tem SHA-1 `AEC7958A90D603DAEC0BF850F2F0EB19029CF11F`. Esta é uma versão experimental. O teste inicial chegou ao Story Battle em uma Radeon RX 6600.

## Desenvolvimento

`launcher/Compilar.ps1` gera o launcher WPF usando o compilador do .NET Framework do Windows. `launcher/Empacotar.ps1` gera o ZIP público a partir de uma lista explícita de arquivos. Para publicar uma nova versão, atualize `VERSION` em `main`.

A recompilação e o renderer vêm de [ps2-native-recomp](https://github.com/exoteric33/ps2-native-recomp). A extração dos programas de Tekken 5 usa [tekken5-recomp](https://github.com/MrPrinceYL/tekken5-recomp). O launcher adapta o design e o fluxo de atualização do projeto [Downhill Revived](https://github.com/rogerddr3/downhill-revived). Projeto de fãs independente.
