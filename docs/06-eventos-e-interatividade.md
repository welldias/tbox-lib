# 6. Eventos e interatividade

> - **Escopo:** como cliques, ponteiro, teclado e texto chegam ao documento; hit-test, delegação por seletor, bubbling, foco, pseudo-classes dinâmicas, rolagem e redimensionamento (`resize`).
> - **Código relacionado:** `include/tbox/app.h`, `include/tbox/context.h`, `include/tbox/input.h`, `src/context/tbox_context_events.c`, `tbox_context_focus.c`, `tbox_context_hit_test.c`, `tbox_context_scroll.c`, `tbox_context_resize.c`, `src/app/tbox_app.c`, `src/app/tbox_app_events.c`
> - **Veja também:** [Atualização da tela](05-atualizacao-da-tela.md), [Formulários e controles](10-formularios-e-controles.md), [Guia da API](03-guia-da-api.md)

Polígonos de `clip-path` são testados no elemento e em todos os ancestrais,
com a mesma regra `nonzero`/`evenodd` da pintura. Um descendente fora do recorte
não recebe eventos, mesmo se sua border box contiver o ponto. Barras de rolagem
respeitam esses recortes tanto na pintura quanto ao iniciar um arrasto.

Wrappers anônimos de tabela têm node=NULL; controles e demais elementos
conservam o nó original para foco, hit testing e bubbling. Elementos com
display table-column/table-column-group e seus descendentes não recebem
foco: esses papéis não produzem conteúdo interativo visível.

## Caminho de um evento

### Ciclo de vida da aplicação

Os registros C `tbox_app_on_load`, `on_unload`, `on_pagehide`, `on_pageshow`,
`on_resize` e `on_error` pertencem à janela/aplicação, sem seletor. Cada um
tem um callback e seu `userdata`/`destroy`; substituir ou limpar libera o
registro anterior após eventuais callbacks em execução. Os registros
sobrevivem à troca do documento. Não há execução de atributos HTML com
código de script.

`load` ocorre uma vez por documento, depois do primeiro frame aceito pelo
backend, a partir de `step`/`wait`/`run`, permitindo registrar após `create`.
Uma troca de documento bem-sucedida agenda outro load; uma falha preserva o
documento e não emite evento. `unload` é uma notificação não cancelável,
uma única vez no fechamento da janela (inclusive Escape, desconexão ou
`tbox_app_close`), antes de liberar o contexto. Não ocorre ao trocar HTML.

Neste contrato, `pagehide` e `pageshow` significam perda e ganho de foco da
janela, conforme solicitado pelo projeto; não têm a semântica de navegação
ou cache de páginas dos navegadores. O backend entrega transições de foco
de teclado, independentemente da posição do ponteiro. O foco inicial é
notificado após load. Resize informa dimensões anterior e nova, sem contar
o tamanho inicial como redimensionamento. Error pode ser registrado, mas
nenhum caminho o emite nesta etapa, inclusive falhas de arquivo/backend.

Esses callbacks podem substituir registros, carregar outro documento ou fechar a
aplicação; destruição pedida durante despacho é adiada até sair da operação
externa. Chamadas aninhadas do loop são ignoradas. Esses eventos não usam
estado global novo. Testes exercitam o loop real com backend simulado para
funcionarem sem compositor.

```mermaid
flowchart LR
    OS[Compositor / SO] --> BE[Backend<br/>traduz para tbox_input_event]
    BE --> APP[tbox_app_wait]
    APP -->|tecla| KH{tbox_app_on_key<br/>consumiu?}
    KH -- não --> CTX
    APP -->|clique, arrasto, scroll, texto| CTX[tbox_context]
    CTX --> HT[hit-test no último layout]
    HT --> CTRL[comportamento do controle<br/>foco, checkbox, popups, edição]
    CTRL --> H[handlers da aplicação<br/>on_click / on_input / on_select / on_submit]
    H --> DOM[(DOM mutado)]
    CTX -->|true = frame sujo| APP
```

O backend só entrega eventos lógicos: posição de clique/arrasto/scroll,
teclas como `tbox_key` (com `shift`/`control`) e texto UTF-8 já composto.
Foco, ativação de botões e edição de texto são decididos no `tbox_context`,
o que mantém o comportamento igual em qualquer plataforma.

## Hit-test

`tbox_context_hit_test(ctx, x, y)` procura, no layout do último frame, a
caixa mais profunda que contém o ponto. Segue a **ordem de pintura**: entre
caixas sobrepostas (posicionadas, `z-index`, margens negativas) vence a que
está desenhada por cima. Caixas com `visibility: hidden` ou
`pointer-events: none` são ignoradas (descendentes podem voltar com
`pointer-events: auto`), e o recorte de containers roláveis é respeitado.

> **Atenção — elementos inline não são alvo próprio.** Texto inline não
> tem caixa (ver [Arquitetura](02-arquitetura.md)). Um clique ou hover sobre
> um `<a>`, `<span>` ou `<b>` dentro de um parágrafo atinge a caixa do
> **parágrafo**; `on_click("a", …)` não dispara para ele. Para um link ou
> trecho clicável, dê ao elemento `display: inline-block` (ou `block`): aí
> ele ganha caixa própria e vira alvo. Botões e inputs já são
> `inline-block` por padrão.

## Registro de eventos pela aplicação

A implementação dos registros, dos adaptadores do contexto e das
notificações de ciclo de vida/teclado fica em `src/app/tbox_app_events.c`.
`tbox_app.c` coordena o loop e chama os helpers privados de emissão nos
mesmos pontos de antes; os contratos públicos permanecem em `app.h`.

Os registros públicos de clique, input, submit e select pertencem a
`app.h`: `tbox_app_on_click`, `tbox_app_on_input`, `tbox_app_on_submit` e
`tbox_app_on_select`. Recebem `tbox_app *`; seus callbacks também recebem o
app e obtêm o contexto com `tbox_app_context(app)` quando precisam do DOM.
`tbox_app_unbind_click(app, id)` remove um registro de clique.

O app resolve seu contexto internamente. O contexto mantém apenas os hooks
privados necessários ao despacho e aos testes dos controles. Os registros
continuam ligados ao documento atual: trocar o documento com sucesso libera
seu userdata e exige novo registro (por exemplo, no callback de load). Os
handlers de ciclo de vida e teclado continuam ligados ao app.

A propagação, os valores enviados e a liberação adiada de userdata mantêm
os contratos anteriores. `NULL` app não transfere posse; clique retorna
`-1` e unbind retorna `false`. Nos slots únicos, `NULL` handler limpa o
registro sem assumir a posse do novo userdata. Para trocar o documento a
partir de um callback de controle, agende `load_from_files` com
`tbox_app_post`, depois do despacho atual.

## Cliques: delegação por seletor

```c
int id = tbox_app_on_click(app, ".item button", 12, on_item_click, userdata, destroy);
/* ... */
tbox_app_unbind_click(app, id);   /* chama destroy(userdata), se houver */
```

- O handler é associado a um **seletor CSS**, não a um nó. Vale para
  elementos que já existem e para os criados depois. Remover um nó não deixa
  handler pendurado.
- Seletor inválido retorna `-1` e nada é registrado.
- O id retornado é monotônico e nunca reutilizado.
- `destroy` (pode ser `NULL`) libera o `userdata` no `unbind` ou no
  `tbox_context_close`; se o próprio handler fizer o `unbind`, a liberação
  espera ele retornar.

### Bubbling e `stopPropagation`

No clique, o tbox parte do nó atingido e sobe pelos ancestrais (árvore DOM).
Em cada nível, **todos** os registros cujo seletor casa com aquele nó
disparam, na ordem de registro, recebendo o nó do nível (não
necessariamente o atingido). Se algum handler retornar `false`, a subida
para ali.

```mermaid
flowchart BT
    T["#60;span#62; clicado"] --> B["#60;button class=#34;add#34;#62;<br/>on_click('.add') → true"]
    B --> L["#60;li class=#34;item#34;#62;<br/>on_click('.item') → false"]
    L --> U["#60;ul#62;<br/>on_click('ul') — não dispara"]
```

Não há fase de captura nem `preventDefault` (não existe ação "padrão do
navegador" a prevenir).

### O que acontece antes dos handlers

O próprio contexto trata o clique antes de chamar a aplicação: muda o
foco, alterna `checked` de checkbox/radio, abre popups (cor, data, arquivo,
select), restaura formulários (`reset`), envia (`submit`). Controles
`disabled` não disparam handlers.

## Teclado e foco

O foco pertence ao `tbox_context`.

`:focus-visible` combina o foco atual com a modalidade de entrada guardada
no contexto. Tab e teclas sem Control ativam o destaque; pressionar o
ponteiro ou clicar o desativa para botões e outros controles. Campos que
aceitam texto continuam correspondendo ao seletor mesmo quando focados
pelo ponteiro. Soltar teclas, mover o ponteiro e atalhos com Control não
trocam a modalidade. O nó focado guarda apenas o resultado booleano dessa
decisão; não há novo estado global. `:focus` e `:focus-within` mantêm seu
comportamento independente da modalidade.

- **Tab / Shift+Tab** percorrem botões, inputs (inclusive `type=button`,
  checkbox, cor, data, arquivo, imagem), campos de texto e selects visíveis e
  habilitados. O próximo frame rola os ancestrais para mostrar o elemento
  focado.
- **Destaque de foco:** a folha UA dá a `button`, `input`, `select` e
  `textarea` em `:focus` um anel `outline: 2px solid #808080` com
  `outline-offset: -1px` (cobre a borda de 1px e passa 1px para fora). O
  cinza é o da borda padrão; mudar `border-color` no documento não muda o
  anel, só `outline-color` muda.
  Como `outline` não ocupa espaço, focar um controle não move nada; o anel
  acompanha o `border-radius` (redondo no radio). Todo controle focado
  mostra o anel, inclusive `input type=range` e `type=image`, para a
  navegação por Tab sempre indicar o foco. Troque ou remova com
  `:focus { outline: … }`. Veja `tests/assets/forms-checkbox-radio-and-focus.html`.
- **Enter / Espaço** ativam o botão focado pelos mesmos handlers do clique;
  Espaço alterna checkbox; Enter num campo de linha única envia o formulário.
- **`<summary>`** (primeiro filho `<summary>` de `<details>`) recebe foco e
  abre ou fecha o conteúdo com Enter, Espaço ou clique. O estado é o atributo
  `open` no DOM. Sem `open`, só o primeiro `<summary>` ocupa espaço e recebe
  eventos; não há título automático quando ele falta nem agrupamento pelo
  atributo `name`. Veja `tests/assets/forms-grouping.html`.
- Filhos de `audio`, `video`, `object`, `embed` e `track` não recebem foco:
  esses elementos mostram somente o placeholder de recurso não suportado.
- **`<map>`/`<area>`** associam regiões `rect`, `circle`, `poly` ou `default`
  a um `<img usemap="#nome">`. O clique usa coordenadas proporcionais ao
  tamanho desenhado e entrega o nó `<area>` aos handlers C; áreas com `href`
  também recebem foco e Enter. A biblioteca não navega automaticamente para
  o `href`. `object-fit` não altera o cálculo das regiões. Veja
  `tests/assets/html-picture-and-map.html`.
- **Teclas de edição** agem no campo focado (setas, Home/End, Backspace,
  Delete, Shift para selecionar, Ctrl+A).
- **Ctrl+C / Ctrl+X / Ctrl+V** usam o clipboard do sistema (no `tbox_app`).
  Senhas não são copiadas.
- **Esc** fecha um popup aberto ou limpa um `type=search`; se nenhum
  controle consumir, o `tbox_app` fecha a janela.
- A repetição de tecla segue a configuração do compositor.

Use `tbox_app_on_key` para atalhos da aplicação: ele roda antes do contexto
e pode consumir a tecla.

`tbox_context_focused_node(ctx)` informa o elemento focado.

## Texto

Texto chega separado das teclas, por `tbox_context_dispatch_text`, como
UTF-8 já composto. UTF-8 inválido e caracteres de controle são descartados
(exceto nova linha e tab em `<textarea>`). Sequências XKB Compose
funcionam; composição por IME ainda não (ver
[Débito técnico](dev/debito-tecnico.md#composição-de-texto-ime)).

Setas horizontais e clique de input/textarea percorrem posições visuais
bidi, conservando fronteiras de grafemas estendidos Unicode 18.0. Seleção
por Shift/arrasto guarda um intervalo lógico que pode aparecer em várias
áreas separadas. Uma afinidade distingue as duas posições visuais do mesmo
offset e as duas linhas de uma quebra suave. Home/End vão ao início/fim
lógico da linha; Ctrl+Home/End, do documento. Up/Down conservam a coluna
visual desejada, mesmo ao atravessar uma linha curta. Backspace/Delete
removem grafemas em ordem lógica. Mutações que unem grafemas vizinhos
normalizam o caret e invalidam mapas anteriores. Escrita vertical e IME
continuam como extensões separadas.

## Pseudo-classes dinâmicas

| Pseudo-classe | Atualizada por |
|---|---|
| `:hover` | posição do ponteiro a cada volta do loop e depois de cada frame, porque o layout pode ter mudado sob o ponteiro parado (casa o elemento e seus ancestrais) |
| `:active` | botão pressionado até soltar (elemento e ancestrais) |
| `:focus`, `:focus-within` | foco do contexto |
| `:checked`, `:disabled`, `:enabled`, `:required`, `:optional` | atributos do DOM |

Qualquer mudança nelas suja o frame. O estado fica fora do DOM (é do
contexto) e é aplicado aos seletores no início de cada frame.

## Rolagem

overflow:scroll conserva um valor computado próprio e mostra a barra mesmo
sem excesso; o polegar ocupa o trilho quando não há deslocamento possível.
hidden permite revelação de foco e offsets internos, mas não roda/barra;
auto mostra a barra quando o conteúdo excede o port. clip recorta sem
rolagem, revelação de foco ou scrollport para sticky. Recortes com um eixo
visible preservam esse eixo aberto na pintura e no hit testing.

A extensão horizontal usa dois estados independentes por nó no contexto:
offset, animação e gesto de snap pertencem ao eixo. O layout mede os limites
antes da rolagem, incluindo overflow à esquerda em RTL; offsets horizontais
negativos deslocam o conteúdo para a direita. Um único algoritmo de barra
é orientado pelo eixo, com trilhos encurtados no canto quando há duas barras.
Foco e tradução atualizam retângulos, line_y, bordas de tabela, regras de
coluna e matrizes; fixed com referência externa não acompanha o conteúdo.
A API scroll_axes recebe deltas físicos x/y, e scroll preserva o contrato
vertical anterior. O backend encaminha ambos os eixos de entrada.
Snap e overscroll passam a escolher o eixo físico a partir do valor CSS e
do writing-mode. O alinhamento de snap preserva os dois valores, block e
inline; start/end seguem a direção do contêiner. Tempos, proximidade e
scroll-snap-stop continuam por eixo, com offsets negativos em RTL.

O complemento de snap reúne candidatos na arena temporária da consulta.
Áreas fora do snapport no outro eixo são descartadas. Áreas maiores que o
port permitem posições intermediárias nos intervalos sem pontos próximos;
subáreas ainda fornecem encaixes locais. Cada eixo conserva a identidade
do alvo, sem dereferenciar nós antigos, e recalcula seu offset quando o
layout muda. A tradução de conteúdo ocorre depois de resolver ambos os
eixos. Geometria projetada de transforms e escrita ortogonal fica na família
correspondente. Referência: [CSS Scroll Snap, §4–5](https://drafts.csswg.org/css-scroll-snap-1/).

Blocos com `overflow-y: auto` (ou `scroll`) rolam com a roda do mouse e
mostram barras de rolagem com polegar arrastável e clique na trilha
(página a página). `scrollbar-width` e `scrollbar-color` estilizam a barra;
`scrollbar-width: none` mantém a rolagem sem desenhar a barra. Rolagem
horizontal de container usa scroll_axes, eventos do backend e a barra inferior.
`position: sticky` (dois eixos)
segura a caixa contra a borda do scrollport.
Em cada eixo, sticky usa os insets e o scrollport ancestral correspondente;
hidden também estabelece esse limite. A view rectangle cresce para caber
na border box quando os dois insets a deixam menor. O deslocamento fica
limitado pelo containing block e usa a mesma translação de geometria que
atualiza as decorações. Referência: [CSS Position — Sticky](https://drafts.csswg.org/css-position-3/#sticky-pos).

### Partes da barra

As partes usam min-width para o mínimo do polegar horizontal e min-height
para o vertical. O contexto conserva o eixo do polegar sob o ponteiro;
hover/active alteram apenas esse polegar, mesmo quando o nó tem duas barras.

O CSS padrão só tem `scrollbar-width` (`auto`/`thin`/`none`) e
`scrollbar-color`. Para o resto, o tbox tem duas partes próprias, com
prefixo `-tbox-` por não existir nome padrão:

```css
.lista::-tbox-scrollbar-track { width: 14px; background-color: #f1f5f9; border-left: 1px solid #cbd5e1; }
.lista::-tbox-scrollbar-thumb { background-color: #94a3b8; border-radius: 6px; margin: 3px; min-height: 30px; }
.lista::-tbox-scrollbar-thumb:hover  { background-color: #64748b; }  /* ponteiro sobre o polegar */
.lista::-tbox-scrollbar-thumb:active { background-color: #334155; }  /* arrastando */
```

| Parte | O que muda | Padrão |
|---|---|---|
| `::-tbox-scrollbar-track` | `width` (a largura da barra), fundo, borda, raio | 6px (`thin`; 10px com `scrollbar-width: auto`); cor de `scrollbar-color` ou transparente |
| `::-tbox-scrollbar-thumb` | fundo, borda, raio, `margin` (recuo dentro do trilho), `min-width` horizontal e `min-height` vertical | cor de `scrollbar-color` ou `#646e7a`; pílula (raio 50%); recuo de 1px; mínimo 18px |

O padrão é discreto: a folha UA dá `* { scrollbar-width: thin }`, o trilho
é transparente e o polegar é uma pílula de 4px visíveis. Para a barra
clássica, use `scrollbar-width: auto` e, se quiser o trilho visível,
`scrollbar-color`.

- A largura do trilho vale para a pintura, o clique, o arraste e a faixa
  reservada por `scrollbar-gutter: stable`.
- O polegar percorre o trilho menos a sua `margin` e segue o ponteiro 1:1
  no arraste.
- `:hover` e `:active` só existem depois de `::-tbox-scrollbar-thumb`
  (`:active` inclui `:hover`). As outras partes ainda não aceitam
  pseudo-classe própria.
- `scrollbar-width` e `scrollbar-color` continuam valendo onde as partes
  não declaram largura ou cor. A barra não tem setas, e a do `<textarea>`
  não é desenhada. Veja `tests/assets/layout-scrollbars.html`.

Com `scroll-behavior: smooth` no bloco rolável, as rolagens que a tbox
faz por conta própria — revelar o controle focado e o clique na trilha da
barra (uma página) — são animadas em 0,3 s (ease-in-out), pelo mesmo
relógio das transições. A roda e o arrasto do polegar continuam imediatos
(são manipulação direta) e interrompem uma animação em curso; com
`prefers_reduced_motion` tudo é imediato.

**Scroll snap**: num bloco com `scroll-snap-type: x | y | block | inline | both`
(`mandatory` ou `proximity`, o padrão), os filhos com
`scroll-snap-align: none | start | center | end` são pontos de encaixe.
Dois valores definem block e inline; um valor se repete nos dois eixos.
O cálculo conta `scroll-margin` do filho e
`scroll-padding` do bloco. Quando a roda fica parada por 0,15 s — ou ao
soltar o polegar da barra, ou depois de um clique na trilha — o bloco
desliza (0,3 s, imediato com `prefers_reduced_motion`) até o ponto mais
próximo; com `proximity`, só se ele estiver a até um terço da dimensão
visível. Um ponto com `scroll-snap-stop: always` entre o início e o fim do
gesto o segura. Revelar o controle focado não encaixa, e um layout que muda
(redimensionar a janela) não reencaixa. Eixos de both escolhem pontos
independentes. Caixas maiores que o snapport, visibilidade no outro eixo,
resnapping e a forma experimental pair ainda requerem complemento.

Quando uma rolagem pela roda chega ao limite de um bloco, ela passa para o
ancestral rolável; `overscroll-behavior: contain` ou `none` (ou as formas
`-x`/`-y`/`-block`/`-inline`) interrompe essa passagem por eixo. Ao revelar o controle focado, o
`scroll-padding` do bloco rolável encolhe a área visível e o
`scroll-margin` do controle aumenta a caixa a manter visível; as formas
lógicas e os lados de cada uma são aceitos nos dois eixos. Isso inclui
offset negativo no scrollport RTL. A integração completa dos referenciais
ortogonais continua no pacote de escrita vertical.

## Redimensionar (`resize`)

`resize: both | horizontal | vertical | block | inline | none` vale em
caixas cujo `overflow` não é `visible` e no `<textarea>` (`block`/`inline`
equivalem a `vertical`/`horizontal`, já que só há escrita horizontal). Essas
caixas ganham uma alça no canto inferior direito da padding box (inferior
esquerdo com `direction: rtl`): duas linhas diagonais cinza de 12px, por
cima do conteúdo e das barras (a barra vertical encurta para não passar
sob ela).

O arrasto passa pelas mesmas funções da barra:
`tbox_context_scrollbar_press` sobre a alça a captura (e não gera clique),
`tbox_context_scrollbar_drag` muda o tamanho e
`tbox_context_scrollbar_release` encerra. O tamanho arrastado fica no
contexto (`ctx->resize_states`, uma entrada por nó, como os offsets de
rolagem — nada global) e, a cada frame, substitui `width`/`height` do
estilo resolvido (na medida do `box-sizing` do elemento) antes do layout.
Assim ele sobrevive a re-estilizações, e `min-`/`max-width`/`height`
continuam limitando. Se o elemento deixar de permitir aquele eixo, o
estilo da folha volta a valer; nó removido do documento descarta a
entrada.

A alça é a parte `::-tbox-resizer`:

```css
.painel::-tbox-resizer { width: 16px; height: 16px; color: #2563eb; background-color: #eff6ff; border-radius: 3px; }
```

| Parte | O que muda | Padrão |
|---|---|---|
| `::-tbox-resizer` | `width`/`height` (tamanho da alça, que também é a área de clique), `color` (as linhas), fundo, borda, raio | 12×12, linhas `#808080`, sem fundo |

O `<textarea>` tem `resize: none` por padrão, como os campos de texto de
aplicativos nativos (os navegadores usam `both`); declare `resize` para
ativar. Sobre a alça, `tbox_context_cursor_at` devolve `nwse-resize`
(`nesw-resize` em rtl), `ew-resize` ou `ns-resize` conforme os eixos.
Veja `tests/assets/interaction-zoom-and-resize.html`.

## Cursor

`tbox_context_cursor_at(ctx, x, y)` devolve o `cursor` CSS do elemento sob o
ponteiro; com `auto`, é texto (I-beam) sobre campos editáveis, mão sobre
`<a href>` e seta no resto — inclusive sobre texto comum, já que a tbox
desenha interfaces de aplicação, não documentos. Para o I-beam sobre um
texto, declare `cursor: text`. O `tbox_app` repassa ao backend (Wayland usa
`wayland-cursor` quando disponível).

## Sem `tbox_app`

Quem integra com outra plataforma chama as mesmas funções do contexto com
seus próprios eventos e usa o retorno `bool` para decidir quando gerar um
frame. A ordem que o `tbox_app` usa, por evento:

- **clique:** `scrollbar_press` → (se não consumido) `set_active_at(true)` →
  `dispatch_click` (duplo clique também envia Ctrl+A ao campo);
- **arrasto:** `scrollbar_drag` → `color_drag` → `range_drag` →
  `datetime_drag` → `drag_select_at` (o primeiro que retornar `true`);
- **soltar:** `scrollbar_release`, `range_release`, `set_active_at(false)`;
- **a cada passo:** `update_hover` com a posição do ponteiro.

Ver `tbox_app_wait` em `src/app/tbox_app.c` como referência.
