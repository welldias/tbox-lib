# Organização do código

> - **Escopo:** onde cada coisa mora em `src/`, `include/`, `tests/` e `example/`; headers internos.
> - **Código relacionado:** `src/`, `include/tbox/`, `src/CMakeLists.txt`
> - **Veja também:** [Arquitetura](../02-arquitetura.md), [Convenções](convencoes.md)

O mapa conceitual dos módulos está em [Arquitetura](../02-arquitetura.md).
Este arquivo é o mapa físico, para quem vai editar o código.

## Raiz

| Caminho | Conteúdo |
|---|---|
| `include/tbox/` | API pública. `tbox.h` inclui todos os outros headers. |
| `src/<módulo>/` | Implementação; um diretório por módulo. Os `.c` entram no build pelo glob de `src/CMakeLists.txt`. |
| `tests/<módulo>/` | Testes unitários/integração, todos no binário `tbox_tests` (`tests/main.c`). |
| `tests/assets/` | Fixtures visuais `<categoria>-<tema>.html` (veja `docs/referencia/fixtures.md`), com textos em inglês; a referência é capturada no Firefox pelo `tbox_cmp`. |
| `tests/tbox_cmp.cpp` | Ferramenta opcional de comparação visual (C++/OpenCV). |
| `example/` | Programas de exemplo e demos (ver [Exemplos](../04-exemplos.md)). |
| `external/` | Código vendorizado: `utf8.h`, `stb_image`, fonte Liberation Sans. |
| `docs/` | Esta documentação. |

## Módulos em `src/`

| Diretório | Header público | Arquivos principais |
|---|---|---|
| `base/` | `callback.h` (`tbox_destroy_notify`) | `tbox_arena`, `tbox_vector`, `tbox_list`, `tbox_string` (UTF-8, ASCII, string builder, colapso de espaços), `tbox_number` (números sem locale), `tbox_debug`, `tbox_mutex.h` (fila de `tbox_app_post`), `tbox_release` (liberação de `userdata` adiada durante callbacks) |
| `html_parser/` | `html_parser.h` | tokenizer (inclui estados de script), `tbox_html_doctype.c` (DOCTYPE/compatibilidade), `tbox_html_tree_builder.c` (despacho/escopos), `tbox_html_tree_insert.c` (foster parenting), `tbox_html_tree_formatting.c` (reconstrução/adoção), `tbox_html_tree_document.c` (modos de documento/noscript), `tbox_html_entities.c` (tabela WHATWG gerada) |
| `html_xpath/` | `html_xpath.h` | lexer, parser, avaliador de XPath sobre `tbox_html_node` |
| `css_parser/` | `css_parser.h` | tokenizer, parser (listas funcionais e CSS nesting), `tbox_css_nesting.c` (referências de pai e especificidade compartilhada), `tbox_css_anb.c` (An+B), stylesheet (incl. `@media`, `@font-face`, `@keyframes`), `tbox_css_supports.c` (condições de `@supports` e validação compartilhada de pseudo-classes) |
| `css_selector/` | `css_selector.h` | parse e match de seletores; contextos de `:hover`/`:focus`/`:active` |
| `css_cascade/` | `css_cascade.h` | cascata por origem/especificidade, `tbox_css_layers.c` (união de camadas entre folhas), parsing e conversão de cores |
| `style/` | `style.h` | `tbox_style.c` (resolução), `tbox_style_values.c` (valores), `tbox_style_validate.c` (validação comum), `tbox_style_functions.c` (funções), `tbox_style_keywords.c` (keywords e projeção de rollback), `tbox_style_vars.c` (tokens/ciclos de var), `tbox_style_generated.c` (conteúdo gerado), `tbox_style_animate.c` (interpolação e curvas de tempo) |
| `font/` | `font.h` | `tbox_font_source*` (fontconfig/embedded), `tbox_font_face`, `tbox_font_face_cache` |
| `image/` | `image.h` | `tbox_image_cache` (decodificação via `stb_image`) |
| `layout/` | `layout.h` | ver abaixo |
| `render/` | `render.h` | `tbox_render.c` (display list), `tbox_render_internal.h` (`tbox_render_paint_order`) |
| `output/` | `output.h` | `tbox_raster.c`, `tbox_raster_damage.c`, `tbox_window_backend.*`, `tbox_backend_wayland.*` |
| `context/` | `context.h` | ver abaixo |
| `app/` | `app.h` | `tbox_app.c` (janela, documento e loop); `tbox_app_events.c` (registros, adaptadores e notificações); `tbox_app_internal.h` (estado e slots de ciclo de vida); `tbox_app_unavailable.c` (stubs quando falta Fontconfig) |

O teste geométrico de polígonos fica em `src/base/tbox_polygon.h`, compartilhado
por raster e hit-test. A resolução para pixels fica em Render, inclusive para
barras de rolagem acrescentadas pelo contexto; parsing de `polygon()` e dos
gradientes cônicos continua centralizado em `tbox_style_functions.c`.

## `src/style/`

`tbox_style.c` coordena a resolução das propriedades e monta o estilo final.
`tbox_style_functions.c` interpreta funções de cálculo, gradientes, filtros,
formas, transformações e funções de tempo, produzindo os tipos existentes.
`tbox_style_values.c` reúne os utilitários compartilhados de números, unidades,
comprimentos, ângulos, posições, raios e argumentos. Os contratos entre esses
arquivos ficam em `tbox_style_internal.h`, sem ampliar a API pública.

Cascata, supports e valores substituídos consultam
`tbox_style_validate.c` e os validadores das famílias. Keywords e projeção
de rollback compartilham o catálogo de campos em `tbox_style_keywords.c`.
Cores continuam em `css_cascade/tbox_css_color_parse.c`; substituições
`var()`/`light-dark()` em `tbox_style_vars.c`; funções dependentes do DOM e
contadores em `tbox_style_generated.c`. Layout e pintura consomem os valores
resolvidos sem interpretar a sintaxe das funções.

## `src/layout/`

`tbox_layout.c` é a entrada e classifica os nós. Operações compartilhadas:
`tbox_layout_box.c`, `tbox_layout_common.c`, `tbox_layout_geometry.c`,
`tbox_layout_flow.c` (fluxo de bloco e caixas anônimas),
`tbox_layout_margins.c` (extremos dos conjuntos de collapsing),
`tbox_layout_positioned.c` (finalização com containing blocks de altura final),
`tbox_layout_sizing.c` (tamanhos intrínsecos). Texto em linha:
`tbox_layout_inline_words.c` (coleta de palavras) e `tbox_layout_inline.c`
(quebra de linha, runs). Casos específicos: `tbox_layout_text.c`,
`tbox_layout_input.c`, `tbox_layout_select.c`, `tbox_layout_textarea.c`,
`tbox_layout_image.c`, `tbox_layout_list.c`, `tbox_layout_table.c`,
`tbox_layout_table_grid.c`, `tbox_layout_table_roles.c` (papéis CSS e fallback
HTML legado), `tbox_layout_table_fixup.c` (wrappers privados e restauração
dos nós), `tbox_layout_flex.c`. Tipos e protótipos
compartilhados: `tbox_layout_internal.h`.

## `src/context/`

`tbox_context.c` abre/fecha o contexto e coordena cada frame. Estado
compartilhado e declarações entre arquivos: `tbox_context_internal.h`. Hooks privados de registro ficam em
`tbox_context_callbacks.h`; os adaptadores públicos e tipos de callback
pertencem a `app.h`/`src/app/tbox_app_events.c`.

| Arquivo | Responsabilidade |
|---|---|
| `tbox_context_common.c`, `tbox_context_hit_test.c` | utilitários e localização de elementos na árvore de layout |
| `tbox_context_scroll.c`, `tbox_context_snap.c`, `tbox_context_focus.c`, `tbox_context_events.c` | rolagem, candidatos/reencaixe de snap, foco, despacho de eventos |
| `tbox_context_input.c`, `tbox_context_range.c`, `tbox_context_text.c`, `tbox_context_textarea.c`, `tbox_context_text_bidi.c` | controles de entrada, edição, mapas visuais e seleção bidi |
| `tbox_context_select.c`, `tbox_context_color.c`, `tbox_context_calendar.c`, `tbox_context_file.c` | controles com popup próprio |
| `tbox_context_forms.c` | valores iniciais, submit e reset de formulários |
| `tbox_context_controls.c` | implementação privada de `controls.h` (`tbox_context_control_*`; as buscas `tbox_context_query*` ficam em `tbox_context.c`, declarada em `tbox_context_controls.h`); as `tbox_context_table_*` de tabelas também ficam aqui; as `tbox_context_select_*` de opções ficam em `tbox_context_select.c`. Os adaptadores públicos, que recebem o `tbox_app`, ficam em `src/app/tbox_app_controls.c` |
| `tbox_context_control_theme.c` | CSS dos popups (`tbox-popup`/`tbox-part`) |
| `tbox_context_transition.c` | `transition` (toda propriedade animável, `@starting-style`) |
| `tbox_context_animation.c` | `animation` + `@keyframes` |
| `tbox_context_font.c` | `@font-face` |
| `tbox_ua_style.c` | folha user-agent gerada a partir de regras tipadas + `tbox_ua_style_config` |

Geometria e pintura próprias de cada controle ficam no módulo de layout ou
render correspondente; o contexto as chama durante o frame e o despacho de
eventos.

## Fronteira de plataforma

`src/output/tbox_window_backend.h` é a interface privada que `tbox_app` usa
para abrir janela, ler eventos (`tbox_input_event`), clipboard, cursor e
apresentar quadros. Tipos nativos (Wayland, keymap, compositor) não podem
aparecer acima dela. O único backend hoje é `tbox_backend_wayland.c`.

## SVG inline

`src/svg/tbox_svg.c` prepara instâncias e referências locais; `tbox_svg_geometry.c`
lê coordenadas, formas, transformações e viewports. `base/tbox_path.*` é o
parser de caminhos compartilhado com motion path. Pintura CSS em
`style/tbox_style_svg.c`, caixa externa em `layout/tbox_layout_svg.c`, display
list em `render/tbox_render_svg.c` e contornos FreeType em
`output/tbox_raster_path.c`. `tbox_svg_internal.h` contém só tipos internos;
a representação de pintura consumível por backends está em `render.h`.

O teste independente `tests/test_app_lifecycle.c` fornece um backend
simulado por instância e usa o mesmo construtor interno e loop da aplicação.
`example/lifecycle_demo.c` demonstra todos os registros de ciclo de vida.

## `src/app/`

`tbox_app.c` coordena a criação, a troca de documento, o loop e a destruição
da aplicação. `tbox_app_events.c` reúne todos os registros `on_*`, o
unbind de clique, os adaptadores de callbacks do contexto, a emissão de
eventos de ciclo de vida/teclado e a liberação dos registros. O loop informa
os momentos de emissão; os contratos entre os dois arquivos ficam em
`tbox_app_internal.h`, inclusive a proteção da vida do app durante callbacks.
Sem Fontconfig, `tbox_app_unavailable.c` continua fornecendo os stubs;
sem backend de janela, os stubs de eventos ficam em `tbox_app_events.c`.
