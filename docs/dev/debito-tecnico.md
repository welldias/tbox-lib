# Débito técnico conhecido

> - **Escopo:** trabalho conscientemente adiado, com o gatilho que justifica revisitar cada item. Só itens ainda abertos.
> - **Código relacionado:** indicado em cada item
> - **Veja também:** [Decisões](decisoes.md), [Limitações e roadmap](../14-limitacoes-e-roadmap.md)

Diferente de uma lista de features faltando (essa está em
[Limitações e roadmap](../14-limitacoes-e-roadmap.md)), aqui ficam decisões
de design adiadas que têm complexidade própria. Cada item diz **o que é**,
**por que importa**, **quando revisitar** e **o que toca**. Itens resolvidos
saem da lista (o histórico deles está em [historico.md](historico.md)).

## Limites de polígonos e gradientes cônicos

- **O que é:** polígonos limitam-se a 32 pontos, sem arredondamento,
  antialiasing das arestas, caixas explícitas ou interpolação de animação.
  São compostos em camada temporária; bounds de damage conservam a área
  original, sem otimização pelo polígono. Barras de rolagem anexadas depois
  do conteúdo recebem camadas extras para os polígonos ancestrais.
  Cônicos usam sRGB premultiplicado e até oito stops, sem hints, escolha de
  espaço de cor ou cálculos misturando ângulos e percentuais. Período nulo
  em repetidos ainda não produz a cor média especificada.
- **Quando resolver:** conforme casos reais exigirem fidelidade ou a medição
  mostrar custo das camadas; compartilhar a geometria entre pintura e eventos.
- **Código:** style functions, render, raster/damage e context hit-test/scroll.

## Limites do avaliador angular CSS

- **O que é:** `asin`/`acos`/`atan`/`atan2` operam com entradas finitas;
  `atan2` não resolve percentuais de comprimento pendentes nem dimensões de
  tempo/frequência. O contexto de opacidade converte percentuais em números.
  Ângulos também preservam o tipo em `abs`, `hypot`, `round`, `mod` e
  `rem`; `sign` de ângulo produz número. Funções matemáticas em componentes
  de cor e operações que dependem de percentuais não resolvidos seguem fora
  desse avaliador.
- **Quando resolver:** ao ampliar os tipos matemáticos ou conectar novos
  consumidores; preservar a distinção entre ângulos, números e comprimentos.
- **Código:** `src/style/tbox_style_functions.c`, `tbox_style_internal.h`.

## Pipeline

### Float sob ancestral posicionado sem contexto próprio

Um float comum sob position:relative/z-index:auto pode ser pintado antes do
fundo do ancestral e ficar coberto. O coletor o promove ao contexto externo;
o percurso de ordem usado por hit testing compartilha essa decisão. O
fixture effects-positioned-floats distingue ancestral estático, relativo
auto e relativo com z-index zero. Corrigir os percursos juntos na etapa 9
de pintura, preservando a participação de descendentes posicionados no
contexto externo. Toca render/paint_order, contexto de hit-test e raster.

### Interoperabilidade de inlines vazios em quirks

O fixture html-quirks-empty-inline mede altura 20/60 no Firefox para spans
vazios com margem horizontal; a tbox zera a contribuição sem borda/padding
horizontal conforme Quirks §3.3 e seus casos WPT de margin. O fixture
standards passa. Não confundir a diferença medida com conformidade integral
de line boxes: métricas de ancestrais inline ainda precisam ser propagadas.
Revisitar com a família de texto e a execução do WPT em mais motores.

### Estilo e layout incrementais

- **O que é:** desde a v20 só a repintura é parcial. `tbox_style_resolve_tree`
  e `tbox_layout_build` ainda rodam sobre o documento inteiro a cada frame
  sujo e passam a dominar o custo do frame (ver medição em
  [Atualização da tela](../05-atualizacao-da-tela.md#custo-medido)).
- **Por que importa:** é o próximo gargalo para hover, digitação e cursor
  piscando em documentos grandes.
- **Quando revisitar:** quando o tempo de estilo+layout for medido como
  problema num caso real — já é: no hover do `example/file-explorer`
  (~370 elementos) um frame de transição custa ~16 ms em Release, ~75%
  em estilo (2026-10-20, depois do cache de runs e dos grupos fora de linha;
  ver [Histórico](historico.md)). Durante uma
  transição só o tempo muda; reaproveitar o resultado da cascata entre
  frames sem mudança de DOM/estado/viewport já cortaria a maior parte.
  Esboço já discutido:
  - marcar nós sujos na origem da mudança (hover, foco, `:active`, texto,
    scroll, mutação via API);
  - estilo: invalidar o nó, os descendentes (herança) e os afetados por
    seletores dependentes (`:hover > x`, `+`, `~`);
  - layout: reaproveitar caixas cujo estilo e conteúdo não mudaram;
    mudança de tamanho propaga para pais e irmãos seguintes;
  - arenas: hoje tudo vive na `frame_arena`; reter árvores entre frames
    exige outro esquema de vida;
  - transições, sticky, scroll e hit-test leem a árvore completa e precisam
    continuar consistentes.

  O damage tracking da v20 continua válido: ele compara display lists,
  independentemente de como foram produzidas.
- **Toca:** `tbox_context_run_frame`, Style, Layout, arenas.

### Tabelas grandes

- **O que é:** medido em 2026-10-27 (Release, tabela de 5 colunas). Depois
  do índice da tabela de estilos, do cache de runs que cresce e do estado
  de transição só para quem declara `transition`, da capacidade certa para
  a tabela de estilos, do culling, do compartilhamento de estilo (agora por
  endereço em nível de bloco), do índice de regras e do filtro dos
  validadores e do rascunho do layout fora da arena do frame, o frame é
  linear e a arena do frame tem ~8 MB com 1000 linhas (RSS ~27 MB).
  Restam estes custos:
  - a cascata é pulada entre elementos iguais (passo C em
    [Decisões](decisoes.md)), as de pseudo-elemento só rodam quando
    alguma regra pode servir ao elemento, e quem compartilha sem passo por
    nó não copia o estilo; sobra a cópia própria de 4 KB de cada elemento
    inline;
  - o layout ocupa ~1 KB por célula (6,1 MB com 1000 linhas, depois do
    rascunho fora da arena do frame): caixas de 424 B, glifos de 40 B cada
    e runs de 152 B; uma `tbox_layout_word` tem 216 B, mas agora só vive no
    rascunho;
  - cada estilo próprio ocupa ~4 KB (era 9,7 KB antes dos grupos raros
    fora de linha): pesa para inline (cada `<span>` numa célula tem o seu,
    20,6 MB com 5000), elementos com dados por nó e cópias feitas no frame.
    O que sobra de maior são os 45 `tbox_style_length` de 48 bytes (~2,1 KB;
    ver [Decisões](decisoes.md#css-e-estilo) para por que não foram
    compactados), `font_family` (192 B), sombras (320 B), `filter_matrix`
    (160 B) e `parts` (144 B);
  - a display list ocupa 9,9 MB com 17 mil operações numa tabela com
    elementos inline por célula (era 38 MB antes do rascunho):
    `tbox_paint_op` tem 608 bytes para todo tipo de op, embora um
    `TEXT_RUN` use ~150; tirar de linha o recorte arredondado, a borda
    interna do `FILL_RING` e a matriz da camada pouparia ~240 bytes por op.
    As carets de campo focado ainda copiam a lista inteira (uma vez, no
    tamanho exato);
  - o texto de cada célula é coletado e medido uma vez (o shaping já era
    único pelo cache de runs); a busca de face ainda monta as opções de
    shaping do estilo a cada chamada (~310 instruções) e percorre o cache
    de faces linearmente;
  - rolar ou passar o mouse sobre a tabela refaz estilo e layout inteiros
    (ver [Estilo e layout incrementais](#estilo-e-layout-incrementais)).
- **Por que importa:** cada movimento do mouse sobre linhas com `:hover`
  custa um frame inteiro, e uma tabela com elementos inline por célula
  paga ~4 KB de estilo e ~0,6 KB por op da display list.
- **Quando revisitar:** ordem proposta: op menor da display list.
- **Toca:** `src/style/tbox_style.c`, `include/tbox/style.h`,
  `src/layout/tbox_layout_table*.c`, `include/tbox/render.h`,
  `src/output/tbox_raster*.c`.

### Screenshot headless incremental

- **O que é:** o caminho de captura (`tbox_app_screenshot_from_files`) sempre
  repinta tudo.
- **Quando revisitar:** só se a captura passar a ser usada em loop.

### Integração com loops externos

- **O que é:** quem já tem um loop (glib, libuv, o executor de uma
  linguagem) só integra chamando `tbox_app_wait` com o próprio prazo e
  recebendo trabalho por `tbox_app_post`. Não há um fd + timeout exportado
  para ser vigiado de fora, nem um modo em que o loop é do chamador e o tbox
  só reage a callbacks (como o `SDL_AppIterate` do SDL3).
- **Por que importa:** no Windows e no macOS o sistema prende o loop em
  laços modais ao arrastar/redimensionar; com o loop do chamador, a janela
  congela nesse intervalo.
- **Quando revisitar:** junto do primeiro backend Windows/macOS, ou do
  motor de script.
- **Toca:** `src/app/tbox_app.c`, `tbox_window_backend.h`.

## API e modelo de documento

### Caminhos em folhas CSS vinculadas

- **O que é:** `<link rel=stylesheet>` concatena CSS local às folhas do
  documento. Isso preserva a ordem das regras, mas `url()` de `@font-face`
  ainda é resolvido contra `asset_base_dir`, não contra o diretório da folha
  (o `@import` já resolve contra a folha que importa).
- **Quando revisitar:** quando um exemplo precisar de fontes em folhas CSS
  armazenadas em subdiretórios.
- **Toca:** `src/context/tbox_context.c`, registro de fontes e cascata.

### Memória do DOM em sessões longas

- **O que é:** `tbox_html_node` vive na arena do documento sem `free`
  individual. `tbox_html_node_remove`, `set_attribute`, `remove_attribute` e
  `set_text_content` deixam a memória antiga órfã até o documento ser
  destruído.
- **Por que importa:** uma UI de vida longa com milhares de mutações só faz a
  arena crescer.
- **Quando revisitar:** quando medido como problema real. Não resolver
  preventivamente. Em 2026-10-27 `set_text_content` passou a reescrever no
  lugar o texto que ela mesma criou quando o novo cabe (o caso das linhas
  recicladas de uma tabela virtual: rolar 2000 linhas não cresce a arena).
  Falta o valor de atributo: na tabela virtual, cada troca de classe numa
  linha reciclada ainda copia o valor.
- **Toca:** `src/html_parser/`, `tbox_context`.

### Um `FT_Face` por tamanho

- **O que é:** cada tamanho de fonte é um `tbox_font_face` com o próprio
  `FT_Face` (e o próprio `hb_face`/`hb_font` do HarfBuzz), mesmo quando
  vários tamanhos vêm do mesmo arquivo. Os bytes do arquivo já são
  compartilhados (2026-11-12).
- **Por que importa:** pouco: o FreeType carrega as tabelas sob demanda e
  medimos ~14 KB por face no t-explorer. `FT_New_Size` sobre um `FT_Face`
  só exigiria `FT_Activate_Size` antes de cada uso, em medição, raster e
  shaper.
- **Quando revisitar:** se um documento usar dezenas de tamanhos e isso
  aparecer numa medição.
- **Toca:** `src/font/tbox_font_face.c`, `src/font/tbox_font_shaper_harfbuzz.c`.

### Tabela virtual: limites

- **O que é:** só rolagem vertical num contêiner `overflow-y: auto` (ou a
  altura da viewport); total conhecido (sem "carregar mais" de total
  aberto); com `table-layout: auto` as colunas mudam conforme as linhas à
  vista; a linha com o foco sai da janela e perde o foco; `colspan`/`rowspan`
  entre linhas da janela e de fora não são tratados; `tbox_table_scroll_to_row`
  só depois do primeiro frame.
- **Por que importa:** uma tabela de dados de altura aberta (feed) ou com
  células mescladas entre linhas não cabe no modelo.
- **Quando revisitar:** quando um caso real pedir.
- **Toca:** `src/context/tbox_context_table_virtual.c`.

### Restante da API de controles

- **O que é:** a proposta de API de controles (ver
  [Decisões](decisoes.md#camada-de-controles-separada-do-dom--2026-10-22))
  foi entregue em parte (busca, DOM, valor/rótulo/checked/disabled/foco,
  opções de `<select>`). Faltam: `innerHTML`/`insertAdjacentHTML` (exige
  parser de fragmento), seleção e inserção em campos de texto por código,
  `tbox_control_number/_set_number`, reset/submit/validação de formulário
  por código (absorvendo `tbox_context_*_valid`), `<details open>`,
  eventos por seletor para input/select, `on_change`, `on_focus/on_blur`.
- **Também:** controles criados por código depois da abertura não têm
  valor inicial registrado: o reset do formulário não os restaura
  (`tbox_context_capture_form_defaults` só roda no `open`).
- **Toca:** `include/tbox/controls.h`, `src/app/tbox_app_controls.c`, `src/context/`, `src/html_parser/`,
  `src/app/`.

### Largura dos botões `input`

- **O que é:** `input type=button/submit/reset` herdam a largura fixa de
  240px da regra UA de `input` e alinham o texto à esquerda; nos
  navegadores, ajustam-se ao `value` e centralizam. `width: auto` não
  resolve: o layout não usa o `value` como conteúdo intrínseco e o botão
  colapsa para largura zero. `<button>` não tem o problema.
- **Quando revisitar:** quando um exemplo ou fixture precisar de botões
  `input` lado a lado (o `keyboard_demo` usa `flex-wrap` para acomodar).
- **Toca:** `src/context/tbox_ua_style.c`, `src/layout/tbox_layout_input.c`.

### Um documento por janela

- **O que é:** `tbox_context` assume um documento, uma árvore de layout e uma
  display list. Tooltips, menus de contexto e diálogos modais poderiam pedir
  passadas de layout/render separadas (ou subsurfaces) compostas na mesma
  janela, para não forçar relayout do app inteiro e escapar do clipping do
  container. Os popups atuais dos controles (`tbox-popup`) são resolvidos
  dentro do mesmo contexto.
- **Por que importa:** mudaria a assinatura de `tbox_context` e
  `tbox_context_run_frame` desde a raiz.
- **Quando revisitar:** quando um desses casos entrar em escopo.

### Composição de texto (IME)

- **O que é:** o texto chega por `tbox_context_dispatch_text`, separado das
  teclas, mas o backend Wayland ainda não implementa o protocolo de
  composição (text-input/IME). Sequências XKB Compose funcionam.
- **Quando revisitar:** quando houver necessidade de idiomas com IME.
- **Toca:** `src/output/tbox_backend_wayland.c`, `tbox_window_backend.h`.

### Carregamento assíncrono de recursos

- **O que é:** fontes e imagens são carregadas de forma síncrona durante o
  frame que precisa delas. Não há gatilho de redesenho por recurso que
  terminou de carregar.
- **Quando revisitar:** quando houver recursos remotos ou grandes.

### ABI das structs públicas

- **O que é:** structs de opções (`tbox_context_options`) já entram por
  ponteiro, mas não têm campo de tamanho/versão; `tbox_context_options_default()`
  e `tbox_ua_style_config_default()` retornam por valor. Um binding
  compilado contra uma versão continua quebrando se a struct crescer em
  outra.
- **Quando revisitar:** antes da primeira versão estável (até lá a API muda
  livremente). Caminho provável: `size_t struct_size` no início, ou funções
  `_init(ptr)` no lugar dos `_default()`.
- **Toca:** `include/tbox/context.h`, `include/tbox/app.h`.

## Build e empacotamento

### Triagem da análise estática global (2026-12-03)

A execução global de cppcheck foi interrompida após apontar achados em
arquivos que não foram alterados no incremento de recuperação HTML:
`tbox_font_face_cache.c` (`uninitvar` na criação da chave),
`example/table_virtual_demo.c` (`nullPointer`) e sugestões de const em
virtualização de tabelas, fontes e estilos. Exigem triagem antes de serem
classificados como defeitos reais; não foram corrigidos por uma mudança
de escopo do parser. A análise dirigida das nove unidades de tradução de
HTML/contexto passou sem achados após ajustes de const. O relatório global
em `build/cppcheck-report.txt` é parcial, não uma execução aprovada.

### Consumo por outro projeto

- **O que é:** resolvido em parte (2026-10-25): o tbox funciona como
  subprojeto (`add_subdirectory`/`FetchContent`) e instalado
  (`find_package(tbox)`), com o alvo `tbox::tbox` nos dois casos (ver
  [Plataformas e build](../11-plataformas-e-build.md#usar-em-outro-projeto)).
  Continuam faltando: um `tbox.pc` para quem não usa CMake, e uma macro de
  exportação nos headers públicos (`GenerateExportHeader` +
  visibilidade `hidden`). Sem ela a `.so` exporta todo símbolo não
  `static`, inclusive os internos usados pelos testes, e uma DLL no Windows
  não exportaria nada. A fonte embutida não precisa ser instalada: a
  aplicação passa os bytes para `tbox_font_source_embedded_create`.
- **Quando revisitar:** `tbox.pc` quando um consumidor sem CMake pedir; a
  macro de exportação junto com o backend de Windows (item 4 do roadmap).
- **Toca:** `CMakeLists.txt`, `src/CMakeLists.txt`, `include/tbox/*.h`.

## Thread-safety

- **O que é:** a lib usa afinidade de thread: só `tbox_app_post` (fila por
  instância, com mutex) pode ser chamada de outra thread. Estado
  compartilhado conhecido no resto: arenas, os contextos globais de `:hover`/`:focus`/
  `:active` em `css_selector.c` (`tbox_css_selector_set_*_context`), caches de
  fonte e imagem.
- **Por que importa:** decisão transversal; a estratégia (lock por estrutura,
  lock global, "cada contexto só na thread que o criou") depende do caso de
  uso.
- **Quando revisitar:** quando threading virar requisito real (documentos em
  paralelo, motor de script em outra thread). Nesse momento, mapear cada
  estado mutável compartilhado e decidir caso a caso.
- **Regra até lá:** ver [Convenções](convencoes.md#estado-global-e-threads) —
  nenhum global/estático mutável novo sem discussão.

### Limites das at-rules de cascata

`@scope` aceita nesting, `&`, combinadores iniciais e declarações diretas
na raiz; permanecem os limites gerais dos seletores.
`@property` não tem gramáticas compostas (`<length>+`, `|`), `currentColor`
nem valor inicial relativo, e as propriedades registradas não fazem
transição. `@counter-style`: até 64 símbolos, 16 intervalos de `range` e
4096 repetições de `pad`.

### Seletores — limites após listas funcionais (2026-12-03)

Is/where/not/has, filtro of em nth-child/nth-last-child e especificidade
das listas estão implementados; id/classe respeitam quirks na consulta e
na cascata indexada. O núcleo de CSS nesting está implementado. Restam
escapes/namespaces completos e
invalidação de todo o grupo por pseudo-classe desconhecida no topo (o
contrato legado ainda é nunca casar essa pseudo-classe). `:has()` percorre
descendentes/irmãos por candidato; não tem índice relacional nem cache e
pode ter custo quadrático. Medir antes de introduzir cache ou invalidação.
Funções aninhadas são limitadas a 64; coeficientes An+B, a INT32_MAX em
módulo. O compartilhamento de estilo trata has/nth/estado como contextual.

### Limites das container queries

Uma iteração por frame: contêineres aninhados cujo tamanho depende de uma
consulta a um contêiner externo usam o tamanho da primeira passada. O
tamanho medido ignora transições em curso no próprio contêiner. Com
contêiner presente, a árvore inteira é re-resolvida e o layout é feito
duas vezes. `@keyframes`/`@font-face`/`@font-palette-values` dentro de
`@container` são ignorados; escrita só horizontal; nomes até 64 bytes.
Unidades `cq*` em listas de trilhas do grid e no valor inicial de
`@property` caem nas `sv*`.

## Layout

### Limites de `border-image`

Sem `-webkit-border-image`; não é interpolável (transições trocam de uma
vez); `border: inherit`/`initial` não zera o `border-image` (o shorthand
`border` com valor comum zera); ladrilhos de `url()` alinhados a pixel
inteiro podem ficar 1px fora do navegador; um trecho com mais de 4096
ladrilhos não é desenhado; `border-radius` é ignorado sob a imagem.

### Recursos OpenType

Sem glifos coloridos (COLR/CPAL), `font-palette` e `@font-palette-values`
não mudam o desenho; sem `@font-feature-values`, as funções de
`font-variant-alternates` (`stylistic()`, `swash()`…) não têm efeito.
Limites: 64 tags distintas em `font-feature-settings` e nomes de paleta de
até 63 bytes. Sem HarfBuzz nada disso tem efeito.

### Limites das transformações

Extents da rolagem horizontal usam geometria de layout, sem projeção de
transformações rotacionadas/3D ou ink overflow. Barras continuam overlay;
scrollbar-gutter stable reserva somente a faixa vertical. A barra horizontal
usa min-width da parte, com mínimo padrão de 18px. Snap/overscroll funcionam
nos dois eixos, com intervalos para áreas grandes, filtragem pelo outro eixo
e reencaixe por identidade. A escolha simultânea de alvos incompatíveis nos
dois eixos e o modo experimental pair permanecem parciais. A busca por
intervalos tem custo quadrático no número de candidatos; otimizar após perfil.

Controles com geometria interna (cursor de texto, slider, barra de rolagem,
popups) não levam o ponteiro pela inversa da matriz; `backdrop-filter`
dentro de uma caixa transformada lê só a própria camada; listas de
`transform` com tipos diferentes trocam de uma vez (sem decomposição de
matriz); até 8 funções; a camada transformada é re-rasterizada a cada frame
em que suja; `rotate`/`translate` zero contam como `none` (sem contexto de
empilhamento).

### Limites do Grid

Contribuições de itens com span sobre trilhas flexíveis usam partes iguais,
sem todas as redistribuições do §11; até 128 trilhas por eixo, 256 nomes de
linha e 64 áreas; sem escapes CSS em nomes; `last baseline` vira a
primeira; sem `safe`/`unsafe`, `legacy`, subgrid nem fragmentação; itens
absolutos só usam áreas que cabem nas trilhas existentes; listas de trilhas
não interpolam.

### Blur de `box-shadow` e fundo do canvas

O blur de `box-shadow` sai mais largo e em faixas que no Firefox (visto ao
testar a T02, com ou sem transformação). O fundo do `body` não se propaga
para o canvas como no CSS (visto no antigo fixture 123, hoje
`cascade-supports.html`).

### Limites dos floats

Floats são pintados depois do texto dos blocos em fluxo (aparece quando
o texto cruza a área pintada fora da forma); a faixa de cada linha usa a
`line-height` do bloco, não a altura final da linha; absolutos dentro de
um float inline resolvem contra uma origem provisória; um BFC desvia de
floats pela margin box (a CSS pede a border box); `shape-margin` é
aproximado em `polygon()` e imagens; a geometria das formas está duplicada
entre render e layout; `text-wrap: balance` é desligado quando há floats;
formas não animam.

### Limites de `zoom` e `resize`

`zoom: reset` não existe e `zoom: inherit` vale 1; `zoom` não anima; partes
embutidas dos controles e barras de rolagem não ampliam; `list-style-image`
não escala. O tamanho arrastado com `resize` não tem API para ser zerado e
só vale enquanto o eixo continuar permitido; `block`/`inline` supõem escrita
horizontal.

### Limites da multicoluna

`column-span` só em filhos diretos; sem `orphans`/`widows`; `max-height`
com altura `auto` é aplicado depois de fragmentar; flex, tabelas, imagens
e multicolunas aninhadas são atômicos na fragmentação; até 4096 colunas.

### Máscara de propriedades animáveis

`tbox_style_animatable` usa uma máscara de 64 bits e está cheia (64
entradas, 8 delas as posições de `transform`); `paint-order` ficou de fora
por isso e não anima em `@keyframes` (troca na hora). A próxima propriedade
animável exige trocar a máscara pública por um conjunto maior.

### Limites do motion path

Sem `url()` em `offset-path` (não há SVG); `offset-path` não interpola;
expressões percentuais com limites em `offset-distance`/`-position`/
`-anchor` interpolam de forma discreta; dados de `path()` até 4095 bytes,
polígonos até 32 vértices, amostragem até 16384 segmentos.

### Limites do texto bidirecional

Edição horizontal de input/textarea, rótulos do select/popup e alinhamento
plaintext foram entregues em 2026-12-04. Continuam: reticências bidi,
edição vertical, seleção de texto comum,
mais de seis marcas inline por palavra e marcador de lista RTL à esquerda.
text-align-last start/end passou a conservar a semântica lógica em
2026-12-04. Mapas são privados e invalidados em mutação/início do frame; uma afinidade
mantém as duas posições de um offset sem alterar a API de valor lógico.

### Contorno em fontes bitmap

`-webkit-text-stroke` exige glifos vetoriais; fontes só bitmap ficam sem
contorno (falta um fallback por dilatação da máscara).

### Limites de máscara e `box-decoration-break`

Até quatro camadas de `mask`; `match-source` é alfa (sem SVG); `no-clip`
fica limitado ao viewport. `box-decoration-break` não dá continuidade entre
inlines aninhados de estilos diferentes, e o fundo de `slice` não é
contínuo entre fragmentos. O fragmento inline usa a altura da linha, não a
da área de conteúdo da fonte como no navegador (pré-existente).

### Limites de `::first-letter` e `initial-letter`

`::first-letter` não se propaga por blocos descendentes (aplique ao bloco
que contém o texto), não trata grafemas/dígrafos completos, e `::first-line`
continua sem estilo; `initial-letter` usa estilo uniforme no trecho e a
altura sujeita ao arredondamento da fonte; `hanging-punctuation` só em
escrita horizontal LTR.

### Limites da escrita vertical

Imagens, fundos com imagem ou gradiente, `border-image` e sombras dentro do
referencial giram junto com ele; `absolute`/`fixed` numa subárvore vertical
usam a caixa que inicia o modo como referência, e o ancorado pelo fim do
bloco cai na simplificação de altura `auto`; a medição intrínseca de uma
caixa ortogonal não conhece a altura da janela; sem `vmtx`/`VORG` nem as
features `vert`/`vrt2`; `text-combine-upright: digits` não existe;
`overflow` e rolagem não trocam de eixo; tabelas e controles só giram; a
tabela sobreposta copia os estilos da subárvore a cada frame.

### Algoritmo CSS 2.1 §10.3.7 completo

- **O que é:** `left`+`right` esticam a caixa, e sem um dos dois a largura
  `auto` é shrink-to-fit, limitada ao espaço depois do deslocamento. O resto
  do sistema de equações já distribui margens auto e respeita direção do
  containing block. Âncoras estáticas e shrink-to-fit do bloco comum já usam
  a distância disponível. Faltam a integração completa com dimensionamento
  intrínseco percentual dos descendentes e caminhos de imagem/aspect-ratio.
- **Quando revisitar:** ao ampliar os modelos intrínsecos/especializados.

### Fragmentos inline ao redor de blocos

- **Entregue:** divisão dos inlines, fluxo/margens comuns, cópias privadas
  de ligação e restauração da identidade original nas caixas, incluindo
  button/pre. O DOM permanece intacto.
- **Restante:** decoração/posicionamento relativo dos fragmentos inline
  complexos. Árvores mistas grandes têm cópias extras na arena do frame e
  buscas lineares nas tabelas sobrepostas; medir antes de otimizar.
- **Toca:** `tbox_layout_inline_split.c`, fluxo e pintura de fragmentos.

### Camadas entre folhas diferentes

- **Resolvido em 2026-12-03:** união por origem e ordem de fontes, inclusive
  nomes/hierarquias compartilhados, declarações vazias e camadas anônimas
  distintas. Mapas efetivos preservam os ranks locais das folhas reutilizáveis.
  O pipeline prepara uma vez por resolução de árvore; consultas avulsas usam
  sua arena temporária.
- **Complemento resolvido em 2026-12-03:** menções repetidas preservam
  condições globais e a ordem é reconstruída para o viewport/preferências,
  inclusive em uma única folha. Consultas por elemento (`@container`)
  participam globalmente mesmo sem casar; media externo continua valendo.
  `@supports` falso é descartado no parse.
- **Complemento de rollback em 2026-12-03:** histórico privado recupera
  origens/camadas, important e inline; a projeção cobre os campos do
  catálogo de keywords, shorthands/all, aliases por escrita e fallback var.
- **Restante:** completar o catálogo de campos das famílias ainda parciais
  (por exemplo zoom e longhands de listas de animação), conteúdo gerado e
  valores de keyframes. O caminho de rollback não compartilha estilo;
  medir antes de adicionar cache persistente.
- **Toca:** `tbox_css_layers.c`, metadados do parser e keywords de estilo.

### Estilo das caixas anônimas copiado campo a campo

- **O que é:** `tbox_layout_build_anonymous_box` monta o estilo do texto
  solto de um bloco copiando as propriedades herdáveis uma a uma. Um campo
  herdável novo que não entre nessa lista some do texto anônimo, embora
  funcione em `<span>`. Foi o que aconteceu com `text-emphasis`.
- **Quando revisitar:** na próxima propriedade herdável. O natural é partir
  de uma cópia do estilo do contêiner e zerar só os campos não herdáveis.
- **Toca:** `src/layout/tbox_layout_flow.c`.

### Fallback de fonte por glifo

- **Núcleo resolvido (2026-12-03):** seleção por grafema entre famílias,
  fallback instalado com charset, formato 14, decomposição em fontes
  diferentes quando nenhuma cobre o cluster inteiro e face por glifo.
  Medição, controles, raster, tinta e damage usam o mesmo resultado.
  Dados/resultado pertencem ao cache; geração invalida runs e matching.
- **Complementos de fontes:** normalização canônica, verificação de shaping
  obrigatório por script, unicode-range, métricas normais/size-adjust por
  fallback, bitmap/color/coleções. Shaping entre estilos é a pendência
  própria, mesmo quando o mapa de grafemas já preserva suas fronteiras.
- **Toca:** `tbox_font_face_cache.c`, `tbox_font_fallback.c`, shapers,
  linha tipográfica e raster.

### Layout automático de tabela aproximado

O colapso de tabelas vazias em quirks segue o critério de Quirks §3.10,
com caption como impedimento e padding preservado. O Firefox medido oculta
também essas áreas. O fixture html-quirks-empty-tables registra a divergência;
interoperabilidade desses casos continua pendente.

- **O que é:** as colunas usam min/max-content e `%`/px na ordem dos
  navegadores, mas não reproduzem cada regra de distribuição. Células que
  abrangem colunas dividem o excesso igualmente. `min-width` em célula é
  respeitado. Tabelas sem espaçamento nem
  outros recursos usam agora a mesma grade, com shrink-to-fit e min-width
  da própria tabela. `display: table` e os papéis CSS internos já usam a
  grade fora das tags HTML, incluindo wrappers anônimos. Ainda faltam
  detalhes de distribuição/fragmentação. Blockification e overrides de
  display nativos estão integrados ao Style e precedem a normalização.
- **Quando revisitar:** no complemento da etapa 5 e ao medir tabelas reais
  com larguras ou fragmentação diferentes das do navegador.
- **Toca:** `src/layout/tbox_layout_table_grid.c`, `tbox_layout_table.c`.

### Padrão de `dashed` medido no Firefox

- **O que é:** os segmentos dos lados tracejados reproduzem medidas do
  Firefox, mas não o algoritmo dele. Com cantos, o número de segmentos é o
  par mais próximo de (trecho + largura) / (3 × largura). Sem cantos, é o
  ímpar mínimo com segmento de até 3× a largura. Lados vizinhos com estilos
  diferentes, e o encontro de tracejado com raio pequeno, podem divergir.
- **Toca:** `tbox_render_push_box_side`, `tbox_render_push_border_side`.

### Quebra de linha do `<textarea>`

- **O que é:** o `<textarea>` quebra uma palavra longa em qualquer
  caractere. Não usa as oportunidades depois de `-` e de `/` que o texto
  comum ganhou. Confirmado na revalidação de paridade de 2026-10-19:
  mesmo igualando fonte, line-height, padding, borda e largura numa cópia
  temporária de `forms-textarea-wrapping`, a URL quebra em posições
  diferentes. O comparador deu EQUAL nessa prova, apesar do desvio visual.
- **Toca:** `src/layout/tbox_layout_textarea.c`,
  `src/context/tbox_context_textarea.c`.

### Finalização de containing blocks especializados

- **O que é:** o fluxo de bloco comum finaliza dependências verticais de
  absolutos/fixos de cima para baixo com padding boxes reais, inclusive
  tabelas e referências externas após centralização. Áreas de Grid,
  alinhamento de Flex e referenciais verticais ainda usam caminhos
  especializados e precisam integrar essa finalização. A reconstrução
  mantém caixas antigas na arena até o reset; cadeias de absolutos podem
  recomputar subárvores mais de uma vez.
- **Quando revisitar:** etapas 6/8;
  medir antes de introduzir armazenamento persistente de caixas diferidas.
- **Toca:** `tbox_layout_positioned.c`, layout especializado e arenas.

### Tabela de propriedades do `@supports`

- **O que é:** validação básica/especializada já é compartilhada entre
  supports, cascata e substituição de variáveis. A lista de nomes conhecidos
  ainda é própria de supports; famílias sem parser de validação completo
  podem aceitar valores que não produzem efeito. Rejeitar apenas um nome
  desconhecido não garante suporte à gramática completa.
- **Quando revisitar:** em cada família do roadmap, ampliando o validador
  compartilhado e seus casos positivos/negativos. O catálogo de funções
  separa esses limites de funcionalidades entregues.
- **Toca:** `src/css_parser/tbox_css_supports.c`, `src/style/`.

### Limites de variáveis CSS

- **O que é:** substituição por tokens, valores vazios e ciclos entre custom
  properties estão implementados. Resolução ainda limita a profundidade a
  16; faltam escapes completos, validação estrutural integral dos fallbacks
  e ciclos de propriedades registradas com dependências nativas de fonte.
- **Quando revisitar:** ao ampliar registros e unidades de fonte na etapa 6,
  preservando mascaramento de valores inválidos e limites contra expansão.
- **Toca:** `src/style/tbox_style_vars.c`, tokenizer CSS e registros.

### Keyframes resolvidos uma vez

- **O que é:** os valores de cada keyframe são resolvidos quando a animação
  começa; uma mudança depois disso em `font-size` (para `em`), no containing
  block (para `%`) ou em `color` (para `currentColor`) não chega à animação
  em curso.
- **Quando revisitar:** quando uma animação longa precisar acompanhar o
  layout (ex.: redimensionar a janela no meio).
- **Toca:** `tbox_animation_resolve_frames` em
  `src/context/tbox_context_animation.c`.

### Camadas refeitas a cada repintura

- **O que é:** uma camada de composição não é guardada entre frames: cada
  região suja que a toca refaz o buffer e os efeitos. Um blur grande custa
  proporcional à área (~0,1 s em tela cheia num build Release), então uma
  animação dentro de um elemento com blur grande, ou um `backdrop-filter`
  com blur sobre conteúdo que muda, pesa em todo frame.
- **Quando revisitar:** quando medido numa UI real; o caminho é guardar o
  buffer da camada e só refazê-lo quando um op de dentro mudar.
- **Toca:** `tbox_raster_paint_layer`, `tbox_raster_blur` em
  `src/output/tbox_raster.c`.

### Gradientes radiais degenerados

- **O que é:** raios nulos são substituídos por epsilon no raster. Elipses
  com um eixo nulo e a cor média de gradientes repetidos degenerados ainda
  não implementam as regras específicas de CSS Images.
- **Por que importa:** raios explícitos zero ou cálculos que chegam a zero
  tornam esses casos acessíveis diretamente pelo CSS.
- **Quando revisitar:** ao precisar de fidelidade nesses limites, junto dos
  casos de período nulo dos gradientes repetidos.
- **Toca:** `src/output/tbox_raster.c` (`tbox_raster_gradient`).

### `mask` com uma camada

- **O que é:** só a primeira camada de `mask`/`mask-image` vale, com
  `mask-origin`/`mask-clip` `border-box` e sem `mask-composite`;
  `mask-mode: match-source` é alfa (não há SVG). `box-shadow`/`text-shadow`
  com blur continuam em degraus, sem usar o blur gaussiano das camadas.
- **Quando revisitar:** quando um caso real pedir máscaras compostas, ou
  sombras mais fiéis.
- **Toca:** `tbox_style_resolve_mask`, `tbox_render_push_box_shadow`.

### Defeitos da medição de paridade de 2026-10-19

Achados ao comparar os fixtures com o Firefox
([paridade](../referencia/paridade-firefox.md#defeitos-encontrados)).
Reconfirmados na revalidação dos 114 fixtures em build Debug, com Firefox
158.0 e HarfBuzz. As causas internas ainda não foram isoladas; a comparação
visual não determina quando cada defeito foi introduzido.

- **Floats dentro de item de grid:** nas duas primeiras células de
  `layout-floats`, o float desce e o texto se espreme; em `inline-block`
  as mesmas células saem certas. Suspeita: estado de floats de uma passada
  de medida do grid. Toca `tbox_layout_grid.c`, `tbox_layout_float.c`.
- **Borda por linha no bloco partido entre colunas:** em `layout-multicol`,
  o bloco com fundo e borda dividido entre colunas ganha uma borda em volta
  de cada linha. O `tbox_cmp` retorna EQUAL apesar do defeito visual.
  Toca `tbox_layout_multicol.c`.
- **Fundo de inline com `line-height` grande:** fundo e borda de um `span`
  partido ocupam a altura da linha, não a área de conteúdo da fonte
  (`effects-masks-and-reflection`). Toca `tbox_layout_inline.c`.
- **Conteúdo do `<button>` de tamanho fixo:** fica no canto superior
  esquerdo; o Firefox centraliza nos dois eixos
  (`interaction-cursor-and-pointer`).
- **Altura da linha com `::marker` maior:** a caixa ainda não cresce para
  conter o marcador outside ampliado (`lists-markers`). O crescimento por
  vertical-align e a contribuição do bloco já foram corrigidos. Toca
  `tbox_layout_list.c`, `tbox_layout_inline.c`.
- **`font-size-adjust`:** a sans quase não cresce e a serif cresce demais
  em relação ao Firefox (`text-font-size`). Toca `tbox_layout_common.c`.

## HTML Parser

### Recuperação completa da árvore HTML

- **Resolvido em 2026-12-03:** fechamentos opcionais de linhas, células,
  grupos de tabela, opções, definições e anotações ruby; inserção de tbody,
  tr e colgroup em contexto de tabela; RCDATA em title/textarea.
- **Também resolvido em 2026-12-03:** foster parenting, formatação ativa,
  adoção, marcadores, modos de documento e fragmentos contextuais. APIs
  separadas e opção `html_document_mode` preservam o contrato legado.
- **Também resolvido:** estados escaped/double-escaped de script e NUL no
  texto bruto/RCDATA, com 22 casos dirigidos de script de `domjs.test`.
- **Também resolvido:** noscript no head com scripting desabilitado, sem
  alterar o contrato de fragmentos do modo legado.
- **Também resolvido:** tokenização de DOCTYPE, classificação dos três
  modos de compatibilidade e recuperação p/table em quirks, com herança
  por fragmentos contextuais e consulta pública do modo.
- **Restante:** recuperação genérica de comentários/atributos e NUL no
  texto comum; integração completa com namespaces/fragmentos de template.
  Os dois últimos grupos também tocam as etapas de SVG/DOM e templates.
- **Também resolvido:** comparação ASCII de id/class em seletores quirks,
  inclusive no índice de candidatos e nos pseudo-elementos da cascata.
- **Peculiaridades de quirks ainda ausentes:** cálculo de line boxes/células em quirks
  e limited-quirks. A ausência do strut nesses dois modos, a altura usada
  border-box de td/th, o preenchimento horizontal de html/body e a referência
  percentual através de ancestrais auto em quirks estão implementados.
  A escolha UA para células auto não resolve percentuais circulares; modos
  ortogonais e peculiaridades de inline vazio/tabelas ainda são parciais.
  Não é o box model legado de todos os blocos do IE.
  Detecção não implica compatibilidade visual com esses
  documentos; tratar nas etapas de seletores e layout.
- **Toca:** `src/html_parser/tbox_html_tree_*.c`, `tbox_html_tokenizer.c`.

### Shaping por palavra e a cada frame

- **O que é:** o layout molda cada palavra sozinha. Sem contexto através
  de um espaço ou de uma fronteira de elemento (`<b>f</b>i` não forma
  ligadura, kerning entre palavras não existe). O custo de refazer o
  shaping a cada frame foi resolvido em 2026-10-20 pelo cache de runs da
  face (ver [Texto e fontes](../09-texto-e-fontes.md#cache-de-runs)).
- **Por que importa:** só a fidelidade tipográfica entre palavras.
- **Quando revisitar:** quando kerning ou ligaduras entre palavras/elementos
  forem casos reais.
- **Toca:** `src/font/tbox_font_face.c`, `src/font/tbox_font_shaper_harfbuzz.c`,
  `src/layout/tbox_layout_inline.c`.

### Segmentação por grafema

- **Resolvido por trecho (2026-12-03):** tabelas próprias Unicode 18.0,
  grafemas estendidos UAX #29 e os 853 casos oficiais. Edição, clique,
  textarea, quebra de emergência/break-all, mínimo, inicial, reticências
  e máscara de senha respeitam as fronteiras. Inserção/exclusão normaliza
  o caret se os vizinhos se unirem.
- **Contexto entre estilos integrado:** mapas privados por sequência
  contígua preservam fronteiras em wrapping/min-content, inicial e
  reticências LTR; não são expostos ponteiros temporários na API de runs.
- **Pendente:** shaping conjunto através de estilos, tailoring tipográfico
  e UAX #14 para oportunidades comuns de quebra. Reticências bidi seguem
  na pendência própria de bidi dos controles.
  O lookbehind de RI pode percorrer toda uma sequência de indicadores;
  não há cache persistente de fronteiras nos campos.
- **Toca:** `src/base/tbox_grapheme.c`,
  `src/font/tbox_font_measure.h`,
  `src/context/tbox_context_text.c`, `src/context/tbox_context_events.c`,
  `src/layout/tbox_layout_inline.c`, `src/layout/tbox_layout_sizing.c`.

### Strings de tamanho fixo em `tbox_style`

- **O que é:** `text-overflow`, `hyphenate-character`, `text-emphasis`,
  `content` do marcador, `font-family`, `url()` e nome de animação vão para
  `char[N]` dentro de `tbox_style` (16 a 256 bytes). Um valor maior é
  cortado — sempre entre codepoints (`tbox_utf8_copy_truncated`), mas
  cortado.
- **Por que importa:** perde texto silenciosamente. O tamanho deixou de ser
  o problema principal: em 2026-10-20 os grupos grandes e raros saíram do
  struct (ver [Decisões](decisoes.md#css-e-estilo)), de ~39 KB para ~9,7 KB,
  e em 2026-10-27 para ~4 KB; os `char[256]` que restavam (`marker_urls`,
  `list_style_image`, `list_style_custom`, `background_image`) estão agora
  em grupos fora de linha.
- **Quando revisitar:** quando um valor real passar do limite, ou na próxima
  revisão do ABI de `tbox_style`. A troca natural é `tbox_string_view`
  apontando para a arena do frame/folha, ou mais grupos fora de linha.
- **Toca:** `include/tbox/style.h`, `src/style/tbox_style.c`,
  `src/layout/tbox_layout_flow.c` (cópia para caixas anônimas).

### Entidades HTML — resolvido em 2026-12-03

Todas as 2.231 grafias WHATWG, dois codepoints, nomes legados sem `;`,
contexto de atributo e remapeamento C1 são decodificados. Busca binária em
tabela imutável, com trabalho limitado pelo maior nome. Testes exercitam
cada grafia e os casos ambíguos de texto/atributos.

## Controles de formulário

### Pseudo-elementos com prefixo de navegador

- **O que é:** as partes dos controles só respondem aos nomes do rascunho
  W3C (`::slider-thumb`, `::step-up`…). CSS escrito para Firefox
  (`::-moz-range-thumb`) ou Chrome/Safari (`::-webkit-slider-thumb`) é
  ignorado. A equivalência está em
  [Formulários e controles](../10-formularios-e-controles.md#equivalentes-em-outros-navegadores).
- **Por que importa:** CSS existente não estiliza os controles do tbox sem
  ser reescrito; e a captura de um fixture no Firefox (referência do
  `tbox_cmp`) não mostra as partes com os nomes do rascunho.
- **Quando revisitar:** quando houver CSS real a portar. Seria uma tabela
  de apelidos na resolução das partes (`src/style/tbox_style_parts.c`),
  com cuidado onde não há correspondência 1:1 (o spin button único do
  Chrome; as três cores do meter).
- **Toca:** `src/style/tbox_style_parts.c`, `docs/10-formularios-e-controles.md`.

### Pseudo-classes nas demais partes

- **O que é:** só `::-tbox-scrollbar-thumb` aceita `:hover`/`:active`
  depois do pseudo-elemento. `::slider-thumb:hover`, `::step-up:active`
  etc. ainda não: use o estado do controle (`input:hover::slider-thumb`).
- **Quando revisitar:** quando um controle pedir estado por parte. O
  mecanismo existe (`state` na cascata e variantes da parte); falta saber
  que parte está sob o ponteiro em cada controle.
- **Toca:** `src/style/tbox_style_parts.c`, os pintores em `src/context/`.

## SVG inline básico

- **Limites:** seletores das instâncias de `use` casam na árvore de origem;
  sem shadow DOM/eventos de instâncias. Dimensionamento automático não cobre
  todo o algoritmo de elementos substituídos de navegador. Propriedades
  de pintura novas não interpolam em transições/animações.
- **Traços:** a emenda de um tracejado fechado pode ter caps separados;
  dashes de comprimento zero não geram pontos. Curvas usam amostragem
  adaptativa com limites de segmentos e profundidade.
- **Quando revisitar:** SVGs além dos ícones/medidor do explorer exigirem
  esses comportamentos, ou medições justificarem cache persistente de
  geometria/instâncias. Estado FreeType é local a cada rasterização.
- **Toca:** `src/svg/`, `src/render/tbox_render_svg.c`,
  `src/output/tbox_raster_path.c`, `src/layout/tbox_layout_svg.c`.
