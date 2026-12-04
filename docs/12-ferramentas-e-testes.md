# 12. Ferramentas e testes

> - **Escopo:** testes automáticos, fixtures visuais, screenshot headless, comparação contra referências, análise estática e ajudas de depuração.
> - **Código relacionado:** `tests/`, `tests/assets/`, `tests/tbox_cmp.cpp`, `tests/tbox_bench.c`, `tests/tbox_frame_dump.c`, `example/assets_showrun.c`, `example/tbox_app.c`, `include/tbox/debug.h`, `tbox.cppcheck.in`, `cmake/tbox_cppcheck_compile_db.cmake`
> - **Veja também:** [Primeiros passos](01-primeiros-passos.md), [Atualização da tela](05-atualizacao-da-tela.md#ver-o-que-está-sendo-repintado)

## Testes automáticos

Fallback tem fontes OFL reduzidas e renomeadas em external/liberation-sans,
geradas por script, sem depender das fontes da máquina. O grupo font cobre
ordem CSS, cluster inteiro/dividido, cmap 14, RTL, pixels, campos/caret,
senha, geração e matching positivo/negativo. `fontconfig_fallback` é um
executável separado, incluído somente com o backend, e confere charset e
substituição instalada. O total padrão passa a 30 grupos.

O pacote de dados bidi acrescenta `unicode_bidi_characters` e
`unicode_bidi_classes`: são amostras Unicode 18.0 geradas de corpora com
SHA-256 fixado, elevando o total padrão a 32. O teste `bidi` também cobre
classes adicionadas depois da versão 16. Para executar os corpora inteiros:

```sh
build/tests/tbox_bidi_conformance /tmp/tbox-unicode18/BidiCharacterTest.txt
build/tests/tbox_bidi_conformance --classes /tmp/tbox-unicode18/BidiTest.txt
```

Os arquivos são baixados explicitamente das URLs em
`external/unicode/README.md`; CMake/ctest não usam rede. A ferramenta valida
níveis, nível de parágrafo quando fornecido e ordem visual filtrando X9,
com limite explícito de 1024 codepoints por caso. Unicode 18.0: 91.707 e
770.241 execuções sem falhas, também em ASan/UBSan. L3/L4 e rendering não
fazem parte desses corpora.

O grupo `grapheme` executa os 853 casos oficiais Unicode 18.0.0, em ambas
as direções e consultando cada fronteira. O grupo context verifica oito
tipos de grafema em input/senha/textarea, clique, seleção, exclusão,
união após mutação, wrapping e reticências. O fixture `text-graphemes`
cobre os exemplos visuais latinos sem depender de fontes de emoji.
Há também oito estruturas com grafemas atravessando estilos, nos dois
modos de quebra; incluem RI com paridade dependente do trecho anterior,
ZWJ, Hangul, indic, vazio e absoluto entre as partes. A inicial, o mínimo
de uma bandeira e 60 larguras de reticências têm regressões próprias.
Os 29 grupos passam também com `TBOX_ENABLE_HARFBUZZ=OFF`.

```sh
ctest --test-dir build --output-on-failure
```

Um único binário, `tbox_tests`, com um grupo por módulo (arena, vector,
string, parsers HTML/CSS, seletores, cascata, cores, style, font, image,
layout, render, raster, context). `ctest` roda cada grupo como um teste;
para rodar um só: `build/tests/tbox_tests layout`.

Asserções vêm de `tests/test_support.h`. `TBOX_TEST_ASSERT` conta a falha
e segue. `TBOX_TEST_REQUIRE` conta e encerra o grupo: use-o quando as
linhas seguintes dependem da condição (tipicamente um ponteiro que será
desreferenciado), para a regressão aparecer como falha e não como segfault
do binário inteiro.

O grupo `html_parser_tree` também percorre as 2.231 grafias de referências
WHATWG e verifica seus codepoints, além de casos de atributos ambíguos,
RCDATA e fechamentos opcionais. A tabela está em
`src/html_parser/tbox_html_entities.inc`; para regenerá-la, salve
[entities.json](https://html.spec.whatwg.org/entities.json) localmente e
rode `python3 tools/generate_html_entities.py /caminho/entities.json`.
Build e testes normais não consultam a rede.

`tests/html_parser/test_recovery.c` verifica árvores completas de adoção,
foster parenting, documento e fragmentos contextuais, incluindo vínculos
pai/irmãos, atributos copiados e independência de memória do contexto. Um
gerador determinístico local exercita 256 entradas em ambos os modos
(512 parses), sem novos globals. O teste de contexto também confirma que
`html_document_mode` desenha múltiplos elementos de topo e coleta CSS do
head implícito, enquanto o padrão conserva o contrato anterior.

`test_script.c` cobre escape/escape duplo, falsos fechamentos, EOF, aspas
e NUL em script. `test_compat.c` cobre classificação DOCTYPE, herança de
compatibilidade em fragmentos e recuperação p/table; `test_recovery.c`
também cobre o modo noscript no head. Na validação dirigida de 2026-12-03,
22 casos de script de `domjs.test` e 854 casos DOCTYPE de `test1.test` a
`test4.test` do [html5lib-tests](https://github.com/html5lib/html5lib-tests/tree/master/tokenizer)
passaram, além de 116 variantes dos identificadores quirks do HTML Standard.
A comparação de DOCTYPE preserva a escolha interna de nome literal,
normalizando caixa apenas no comparador; erros de parse não são expostos.
São recortes de corpus, sem certificação geral de conformidade. Os 28
grupos CTest passaram no build normal e com ASan/UBSan; cppcheck dirigido
às dez unidades de HTML/contexto passou sem achados neste incremento.

No incremento de recuperação HTML, cppcheck dirigido às nove unidades de
tradução de HTML/contexto passou sem achados. A análise global apontou
pendências anteriores e foi interrompida; sua triagem está no débito
técnico. Isso não substitui uma aprovação do target global `cppcheck`.

O incremento de seletores inclui `tests/css_selector/test_functional.c`
(listas, has relativo, of em nth, erros, supports, especificidade, limite
64/65 e posse dos argumentos), `test_quirks.c` (matching/índice por modo) e
`tests/context/test_functional_selectors.c` (linhas com atributos idênticos,
guardas e mudança de descendente entre frames). A validação dirigida de
sintaxe usou `parse-is.html`, `parse-where.html`, `parse-not.html` e
`parse-has.html` de [WPT](https://github.com/web-platform-tests/wpt/tree/master/css/selectors/parsing):
58 casos aplicáveis passaram; nove casos de namespaces/Shadow DOM foram
excluídos. Essa verificação compara aceitação/rejeição, sem serialização,
execução completa do harness WPT ou certificação geral de seletores.
Os 28 grupos passaram também com ASan/UBSan. Cppcheck dirigido às 13
unidades de parser/seletores/cascata passou sem achados; não é aprovação
do target global anteriormente interrompido.

O incremento de nesting/camadas usa `tests/css_cascade/test_nesting.c`:
ordem intercalada, referências explícitas/implícitas, grupos condicionais,
pseudo-elementos e DAG com 48 níveis de `&&`, além de descarte de blocos
que ultrapassam o limite. `test_layers_sources.c` verifica nomes,
hierarquias, anônimas, camadas vazias, origens, inversão important,
reutilização de folhas e caminho de preparação por frame. A integração
de contexto mistura CSS da aplicação e CSS do documento durante três
frames, inclusive redimensionamento 400→800→400 no complemento condicional.
Os fixtures `cascade-nesting` e `cascade-layers-sources` passaram
no comparador visual; isso não representa certificação completa dos módulos.
Os 28 grupos passaram no build normal e com ASan/UBSan. Cppcheck dirigido
às 16 unidades de parser/seletores/cascata e à entrada de resolução de
estilo passou sem achados; o target global não foi revalidado.

O complemento de camadas condicionais usa `test_layers_conditional.c`:
menções repetidas, uma/várias fontes, hierarquias, anônimas, important,
media encadeado, tamanho, movimento reduzido e reutilização de mapas. Também
verifica que container participa sem casar, que pseudo-elementos recebem a
ordem efetiva e que resultados não emprestam mapas temporários. Cppcheck
dirigido às mesmas 16 unidades passou sem achados; não substitui o global.

O complemento de scope em nesting exercita início relativo ao pai, `&`
da raiz no limite/corpo, declarações diretas de especificidade zero,
combinadores iniciais, saída/restauração e `:has()` entre frames. Os 28
grupos passaram no build normal e em ASan/UBSan. O fixture de nesting
acrescenta uma raiz verde e um limite que mantém a cor externa.


`test_math_types.c` verifica preservação/distinção de tipos angulares,
funções compostas, unidades vi/vb por eixo da raiz, overflow de dimensões e
rejeição de iniciais registrados dependentes de viewport.

`test_validation.c` compara a mesma matriz de valores na cascata, no estilo
e em supports, incluindo declarações inválidas posteriores e invalidação
após var. Também cobre ciclos (inclusive fallbacks não usados), propriedades
registradas, valor vazio, strings/URLs literais, fronteiras de tokens e
rollback de custom properties durante projeção de margens.
Neste complemento, 28 grupos passaram no build normal e em ASan/UBSan;
cppcheck dirigido a 23 unidades passou sem achados. O target global não
foi revalidado. O fixture supports conserva divergências conhecidas de
impressão/3D, detalhadas na referência de paridade.

`tests/css_cascade/test_rollback.c` exercita origens, inline, important e
encadeamento. `tests/style/test_rollback.c` cobre componentes de shorthand,
all/var, RTL/escrita vertical, fonte/em, currentColor, custom properties e
mais de 64 keywords. Os 28 grupos passaram também com ASan/UBSan;
cppcheck dirigido a 19 unidades passou sem achados, sem revalidar o global.
Testes de contexto verificam blocos semânticos, guardas
has entre frames e preservação dos campos não revertidos.

Os testes de medição de texto e layout usam a fonte embutida (Liberation
Sans), então dão o mesmo resultado em qualquer máquina, inclusive sem
fontes instaladas.

`tests/layout/test_flow.c` verifica linhas vazias/colapsadas, espaços
preservados, br, controles e descendentes posicionados. Também confirma que
um span colapsado entre blocos não interrompe as margens adjacentes.
O mesmo arquivo cobre conjuntos de margens com sinais mistos, pai/filho,
blocos vazios aninhados, barreiras de BFC/borda/altura/min-height, clearance
e absolutos que continuam ancorados fora de uma subárvore reposicionada.
Após conjuntos de margens, os 28 grupos passam também com ASan/UBSan.
Os três fixtures dirigidos de fluxo/margens passam; layout-floats conserva
o resultado anterior DIFFERENT (SSIM 0,7520, 29 checagens locais), já
registrado no inventário de paridade.
`tests/layout/test_positioned.c` verifica as equações dos eixos, margens
auto, espaço livre negativo, direção do containing block, max-width, fixed
e bottom com altura auto, incluindo descendentes fixed que não se movem.
O complemento de altura final cobre intermediário inline, percentuais,
absolutos aninhados e fixed no viewport ou ancestral transformado.
Nesse complemento, 28 grupos passam no build normal; cppcheck dirigido às
28 unidades de layout passou sem achados. Não substitui o target global.
Posição estática de bloco tem regressão com conteúdo anterior, padding,
margens, direção oposta e altura percentual que exige a passada final.
Âncoras inline têm regressões com espaço, ausência de espaço, alinhamento,
wrapping, RTL, âncora block e conteúdo somente fora do fluxo. O teste de
contexto também verifica que medições de células não eliminam seus absolutos.
O complemento de largura cobre a distância da âncora ao containing block,
percentuais do exterior e min/max, inclusive após a finalização. Strut tem
casos de caixas atômicas menores, inlines menores, br, line-height zero e
vertical-align positivo/negativo; o superscript mais alto fragmenta para
uma coluna adicional em vez de ultrapassar a coluna de quatro linhas.
`test_table_flow.c` cobre centralização após medir colunas, largura auto,
percentual, um auto, relativo/absolute, caption e os dois modelos de borda.
Também verifica absolutos/fixos em células, ancorados na tabela ou fora dela.
O mínimo da tabela cobre px/percentual, conflito min/max, box-sizing com
bordas/padding e equivalência entre linhas diretas do DOM e tbody implícito.
A altura verifica distribuição nas linhas e rowspans, alinhamento do conteúdo,
px/percentual definido, box-sizing e conteúdo maior que height/max-height.
Caption verifica wrapper separado da grade, mínimo intrínseco, largura com
bordas/padding, top/bottom, tabela absoluta, avanço de fluxo e containing block.
Também há múltiplos captions intercalados, thead/tfoot fora de ordem, seções
extras e ocultas, rowspan=0 limitado ao grupo e links originais conservados.
Baseline compara as linhas de fontes distintas, padding, bloco interno,
célula vazia e rowspan, ignorando um descendente absoluto acima do conteúdo.
`test_table_defaults.c` cobre alinhamento UA, herança por grupos/linhas,
override em célula e rollback do autor para inherit da UA; line_y acompanha
o deslocamento vertical do conteúdo.
Também verifica box-sizing border-box da tabela, content-box do autor e
revert, com borda e padding na largura declarada.
`test_scroll_axes.c` cobre deltas independentes, limites LTR/RTL, pintura
das duas barras, arrasto, clique na trilha, clipping, texto sem quebra e
revelação de foco com espaçamento horizontal. Absolutos/fixos com referência
externa conservam sua posição. O teste do loop entrega delta_x/delta_y no
mesmo evento e verifica estado e pedido de frame.
Partes das barras verificam min-width percentual, min-height em pixels,
troca de hover entre eixos do mesmo nó e active restrito ao eixo arrastado.
`test_scroll_snap_axes.c` cobre snap horizontal/inline, proximidade, always,
RTL, dois alinhamentos, scroll-spacing, cadeia de rolagem e projeção de
rollback nos dois eixos. Áreas grandes e subáreas, candidatos fora do outro eixo, offsets
cruzados, fixed externo e preservação/remoção do alvo após mutação têm
regressões de geometria no contexto. A validação compartilhada cobre gramática
inválida de snap, scroll-behavior e overscroll antes da cascata e em supports.
`test_sticky_axes.c` cobre os dois eixos, right em RTL, limite da seção,
ancestral hidden e view rectangle menor que a caixa, com line_y consistente.
Itens Grid têm regressões de contenção de floats e isolamento de margens.
O complemento de overflow verifica foco em hidden sem roda e barras scroll
sem excesso, incluindo arrasto sem distância útil. O fixture de barras
contrasta scroll/auto com pouco conteúdo.
`test_overflow_axes.c` cobre pares computados visible/clip/auto/scroll,
CSS-wide após var, pintura e hit testing no eixo aberto, ausência de BFC e
de revelação de foco em clip. `test_clip_axis.c` verifica recorte público
X/Y, invalidação e igualdade entre pintura completa e por damage, inclusive
em camadas com opacidade e transformação.
`test_empty_inline.c` compara 126 alturas de inlines vazios/whitespace/texto,
com margens, bordas e padding em blocos/parágrafos/células nos três modos,
mais seis medidas shrink-to-fit/posições LTR e RTL.
`test_table_roles.c` compara caixas nativas/genéricas com grupos, caption,
coluna CSS, layouts auto/fixo e inline-table; conserva links/identidade DOM
e compara a baseline da primeira linha à do texto vizinho. Os dez novos
valores display também passam pela matriz supports/cascata de validação.
`test_table_fixup.c` cobre 12 estruturas em documento/fragmento e dois
frames, verificando geometria, espaços e links originais. Há ainda foco e
hit testing de controles sob wrappers, conteúdo gerado e raiz table-cell
isolada com pais sintéticos.
`test_display.c` verifica 18 valores de display em nove contextos (162
casos), incluindo o tipo anterior à blockification. Table-defaults cobre
os defaults UA tipados, override block em table/td e revert para a UA;
os testes existentes de âncora inline/LTR/bidi continuam passando.
`test_table_rtl.c` compara oito caixas LTR/RTL em quatro combinações de
auto/fixo e collapse/separate; conserva DOM e hit testing, e verifica a cor
da aresta compartilhada na prioridade de cada direção.
Mais 64 estilos verificam os oito papéis internos em img/input-image,
nos contextos normal, float, absoluto e item Flex. Seis casos de contexto
verificam imagem pintada 40x30, margem auto e hit testing de input-image.
`test_quirks_layout.c` usa o modo de documento para verificar height,
min-height e max-height de células nos três modos de compatibilidade,
sem alterar largura ou box-sizing computado.
Também verifica 27 combinações de imagens inline/células nos três modos:
wrappers, larguras auto/zero/definida e BR/WBR, incluindo a quebra final
independente da medição min-content.
Mais 45 combinações verificam nowrap/width, min-width, percentuais,
wrapping explícito, dimensões lógicas e keywords nos três modos; 24
combinações de atributos de dimensão verificam prefixos decimais, frações,
zero/negativo e precedência do CSS, incluindo a altura usada da célula.
Também cobre ausência do strut em quirks/limited-quirks, com texto direto,
inline menor, caixa atômica e sequência anônima dentro de div.
O preenchimento de html/body em quirks tem matriz com margens, padding,
bordas, altura explícita, float, body absoluto e filho ancorado por bottom.
Height percentual tem matriz dos três modos, cadeias auto/definidas,
bordas/padding, inline-block, imagens, barreiras absolute/Flex/célula e
separação de min/max-height percentuais.
Tabelas vazias verificam a regra de colapso em quirks, seus impedimentos,
display:none, padding, estilo computado preservado e ausência de borda pintada.
A propagação de decoração para na tabela somente em quirks e conserva
decoração própria da tabela; os três modos são comparados.
`test_quirks_color.c` compara a cor padrão da tabela nos três modos,
initial/inherit/unset/currentColor, var, all e rollback, além de mover a
tabela para antes de body e remover/reinserir/mudar a cor de body.
`test_inline_split.c` cobre trechos antes/depois de blocos, aninhamento,
margens, p/button/pre, controle focável, identidade/links originais e
absolutos com referência externa ao bloco em duas construções de frame.
`test_inline_breaks.c` verifica palavra repartida entre estilos, overflow
indivisível, quebras ao redor de caixas atômicas e lookahead junto a floats.
Também verifica wbr isolado/consecutivo/aninhado, hidden, nowrap, espaços
colapsados e br após wbr, sem caracteres adicionais nas runs.

A edição bidi acrescenta test_font_bidi.c e test_text_bidi.c: ordem física,
afinidade, clique, seleção descontínua e cor por lote de glifos, partes de
ligaduras, senha por grafema, rolagem RTL negativa, Home/End e coluna visual
em Up/Down. Quebras suaves compartilham o parágrafo; linhas numéricas/vazias
plaintext conservam a direção inline sem alterar o nível UBA. Select e
popup cobrem reordenação e espaço de ícone RTL com largura CSS própria.

A matriz de text-align-last verifica seis valores em quatro combinações de
direction/plaintext e duas linhas terminadas por br/fim do parágrafo (48
posições), incluindo herança do valor lógico. Fixture específico EQUAL
0,9852 no Firefox; 32 grupos CTest continuam passando.

### Testes do ciclo de vida

`ctest --test-dir build -R app_lifecycle --output-on-failure` executa
`build/tests/tbox_app_lifecycle_tests`, um binário separado que compila o
loop real (`tbox_app.c`) e o módulo de eventos (`tbox_app_events.c`) contra
um backend simulado por instância. Verifica load após o
primeiro frame, foco, resize, reload, fechamento por Escape/backend/API,
limpeza dos seis registros e callbacks reentrantes, inclusive close. Também
verifica a API app de clique/input/select/submit com navegação por teclado,
valores dos controles, unbind no próprio callback, troca/limpeza de slots,
reload e liberação de userdata. Não
abre janela e não depende de fontes do sistema. É construído quando há
Fontconfig e biblioteca estática; o resto da suíte continua disponível nas
configurações mínimas. Eventos de janela não têm fixture de paridade
estática com Firefox; o exemplo interativo é `tbox_lifecycle_demo`.

## Fixtures visuais — `tests/assets/`

O comparador aceita --document-mode para passar html_document_mode ao contexto
da captura. Use-o em fixtures de DOCTYPE/quirks: o caminho legado da API de
screenshot preserva fragmentos em no-quirks e não testa esses modos. O padrão
do comparador continua preservando as medições históricas em modo legado.

Arquivos `<categoria>-<tema>.html` (`layout-grid-tracks.html`,
`forms-select.html`...) agrupados por recurso: cada propriedade ou elemento
é exercitado em um só fixture, e cada fixture cabe em 800x600. O mapa
recurso → fixture, e a numeração antiga, estão em
[fixtures](referencia/fixtures.md). Os textos são em inglês. Não há imagens de referência guardadas: o `tbox_cmp` captura cada
fixture no Firefox a cada execução. Os PNGs que ficam em `tests/assets/`
(`bird.png`, `mask-star.png`...) são imagens usadas pelos próprios
fixtures.

O exemplo `tests/assets/html-tables-styled.html` reúne uma tabela de pedidos
com legenda, cabeçalho, corpo e rodapé de totais. Demonstra bordas colapsadas,
linhas alternadas, destaque ao passar o mouse, alinhamento de valores,
status coloridos e uma célula de total com `colspan`, em 800x600.

```sh
build/example/tbox_assets_showrun            # abre o primeiro; ← → navegam, Esc fecha
build/example/tbox_assets_showrun --list     # só lista a ordem
build/example/tbox_assets_showrun outro/dir  # outro diretório
```

## Screenshot headless

```c
tbox_app_screenshot_from_files("pagina.html", "pagina.css", 1024, 768, "saida.png");
```

ou, com o demo, `build/example/tbox_app_demo --screenshot saida.png`.
Não abre janela nem depende de compositor: é o frame que a janela
mostraria, escrito num PNG — já assentado: se o primeiro frame inicia uma
animação de entrada (`@starting-style`), o relógio é avançado até o fim
antes de capturar. Útil em CI e para inspecionar uma
mudança visual sem risco de capturar outra coisa da tela.

## Comparação com referências — `tbox_cmp`

```sh
build/tests/tbox_cmp tests/assets                     # todos os fixtures
build/tests/tbox_cmp --output /tmp/cmp tests/assets units-lengths cascade-layers
build/tests/tbox_cmp --size 1024x768 --firefox /opt/firefox/firefox tests/assets
```

Para cada `.html` (ou só os nomeados), o `tbox_cmp`:
1. Captura o fixture no Firefox headless (`--screenshot`), que é a referência. Usa um perfil temporário próprio, então não mexe num Firefox aberto nem no perfil do usuário, e desiste em 90 s.
2. Renderiza o fixture com `tbox_app_screenshot_from_files` no mesmo tamanho, 800x600 por padrão (`--size`).
3. Compara as duas imagens. O veredito usa checagens locais de conteúdo, bordas e cor, tolerando pequenas diferenças de glifo e posição; o SSIM é impresso para diagnóstico.

As três imagens de cada fixture ficam no diretório de saída
(`--output DIR`, ou um temporário mostrado no início):
`<nome>_firefox.png`, `<nome>_render.png` e `<nome>_diff.png`, com as diferenças
anotadas.

O Firefox vem do PATH, de `--firefox` ou de `TBOX_CMP_FIREFOX`. Sem ele,
cada fixture conta como falha operacional. O resultado da última
comparação completa está em
[Paridade com o Firefox](referencia/paridade-firefox.md).

Esse relatório lista cada HTML atual uma vez, com veredito, SSIM,
checagens locais reprovadas e observação da revisão visual. Registre também
o ambiente (build, Firefox, fontes e tamanho): os números dependem dele.
`EQUAL` admite diferenças dentro das tolerâncias e pode deixar passar um
defeito localizado; uma captura inicial não valida hover, foco, popups,
rolagem nem a evolução das animações.

- Opcional: só é construído com OpenCV (C++) e Fontconfig, e só roda com
  o Firefox instalado.
- Não faz parte do `ctest`. Vários fixtures usam features ainda não
  implementadas, e a fonte nunca é idêntica à do navegador que gerou a
  referência; `DIFFERENT` é diagnóstico, não falha. O código de saída só é
  diferente de zero em erro operacional (arquivo ausente, falha de render).

## Análise estática — cppcheck

- `cmake --build build --target cppcheck`; o target só existe se o
  cppcheck for encontrado no configure. O relatório vai para
  `build/cppcheck-report.txt`, e qualquer achado faz o target falhar.
- Configuração em `tbox.cppcheck.in`, gerado como `build/tbox.cppcheck`.
  Ele lê `build/cppcheck-compile_commands.json`, cópia do banco de
  compilação com uma entrada por fonte: o teste `app_lifecycle` compila de
  novo `src/app/tbox_app.c` e `tbox_app_events.c` (que a biblioteca já
  compila em `tbox_objects`), e sem o filtro esses arquivos seriam
  analisados duas vezes. Para rodar o cppcheck à mão, gere esse arquivo com
  o target antes. O target só existe no build do próprio tbox, não quando
  ele é subprojeto de outro.
- O addon `threadsafety` (precisa de Python 3) acusa `static` locais não
  `const` e funções da libc que não são seguras entre threads. Ele é
  desligado em `tests/` e `example/`, que são programas de uma thread só.
- Em `tests/`, `constVariablePointer` e `redundantAssignment` são
  suprimidos: a montagem dos casos sobrescreve campos de propósito.
- O relatório está zerado; mantenha assim. Falso positivo:
  `// cppcheck-suppress <id>` na linha anterior à do achado, com o motivo
  num comentário.

## Medição de desempenho — `tbox_bench`

```sh
build/tests/tbox_bench --table 1000                 # tabela sintética de 1000 linhas
build/tests/tbox_bench --table 1000 --scroll 40     # rolando 40px entre frames
build/tests/tbox_bench --virtual-table 1000000 --scroll 150  # a mesma tabela, virtual
build/tests/tbox_bench example/file-explorer/index.html example/file-explorer/styles.css
build/tests/tbox_bench --frames 50 --size 1024x768 pagina.html
```

Mede um frame com `tbox_context_run_frame`, depois de um frame de
aquecimento, e imprime a média de `--frames` frames (20 por padrão):

- **frame:** o `tbox_context_run_frame` inteiro.
- **style, layout, display list:** as três etapas medidas à parte, numa
  arena própria, com o tempo e a memória de cada uma. Ficam sem o que o
  `run_frame` faz em volta (transições, rolagem, controles), então somam
  um pouco menos que o frame.
- **damage diff e raster:** o diff do damage tracking e a repintura só das
  regiões alteradas (zero quando nada muda entre frames); entre parênteses,
  uma repintura completa da janela.
- **frame arena e resident:** a memória da `frame_arena` depois do frame e
  a residente do processo (só no Linux), com a de antes de abrir a página.

`--table N` gera uma tabela de 5 colunas com cabeçalho, zebra
(`:nth-child`), regra de `:hover`, algumas linhas com classe e a primeira
coluna em negrito, dentro de um contêiner rolável da altura da janela.
`--virtual-table N` é a mesma página com a tabela virtual
(`tbox_table_virtualize`), preenchida por um handler; para ela a linha
**document arena** mostra quanto a arena do documento cresceu durante os
frames medidos (com `--scroll`, deve ficar estável). Uma
página recebe a CSS da aplicação como segundo argumento e resolve
`<link>`, imagens e `@font-face` a partir do diretório do HTML.

O texto usa a Liberation Sans embutida, então o resultado não depende das
fontes instaladas. Os números dependem da máquina e do tipo de build:
compare só medições feitas no mesmo build (em Debug tudo fica 1,5–2×
mais lento). O `ctest` só confere que a ferramenta roda (`tool_bench`).

## Comparação entre builds — `tbox_frame_dump`

Para conferir que uma otimização não muda o resultado: gere a assinatura
de cada frame com o build de antes e com o de depois, e compare.

```sh
# antes da mudança (por exemplo, numa worktree do commit base)
git worktree add ../tbox-ref HEAD
cmake -S ../tbox-ref -B ../tbox-ref/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ../tbox-ref/build --target tbox_frame_dump
../tbox-ref/build/tests/tbox_frame_dump tests/assets/*.html example/*.html > antes.txt

# depois
build/tests/tbox_frame_dump tests/assets/*.html example/*.html > depois.txt
build/tests/tbox_frame_dump --compare antes.txt depois.txt
```

Para cada documento, uma linha com uma assinatura de 64 bits por frame: o
primeiro sem ponteiro, e um por ponto de uma grade de hover (`--hover-step`,
80px por padrão), rolando o centro da janela em `--scroll` px (90) a cada
`--scroll-every` frames (9). A assinatura cobre a geometria de toda caixa e
de todo run de texto (posição e texto), cada op da display list (tipo,
retângulo e cor) e os pixels pintados. `--compare` aponta cada documento
que difere (e o primeiro frame diferente) ou que só existe de um lado; sai
com 0 quando tudo é igual, 1 quando algo difere e 2 em erro.

- A ferramenta lê campos internos do contexto (a árvore de caixas), então
  é compilada em cada árvore que se quer medir; para um commit anterior a
  ela, copie `tests/tbox_frame_dump.c` e `tests/tbox_tool_support.h` para lá.
- Como no `tbox_bench`, usa a Liberation Sans embutida e resolve
  `<link>`, imagens e `@font-face` a partir do diretório de cada HTML.
- Fixtures e exemplos (~130 documentos, ~9600 frames) levam cerca de um
  minuto em Release. Documentos que exercitam o que mudou valem mais que
  muitos documentos: ao validar o compartilhamento de estilo e o índice de
  regras (ver [Histórico](dev/historico.md)), foram usadas também tabelas
  grandes e páginas com seletores e casos de borda.
- Antes de confiar numa comparação "idêntica", vale introduzir de
  propósito o defeito que se quer evitar e ver a ferramenta acusá-lo.

## Depuração

- **Repintura parcial:** `tbox_app_set_debug_damage(app, true)` (no demo,
  `TBOX_DEBUG_DAMAGE=1`) contorna em magenta cada região repintada.
- **Log:** `include/tbox/debug.h` oferece `tbox_log_init`/`tbox_log` e
  leitura de variáveis de ambiente (`tbox_env_bool`, `tbox_env_long`) para
  os exemplos. A biblioteca em si não lê o ambiente.
- **Encerramento automático do demo:** `TBOX_WAYLAND_CLOSE_DELAY_MS=<ms>`
  fecha `tbox_app_demo` depois do tempo dado (smoke test sem pessoa).
- **Sanitizers:** `-DTBOX_ENABLE_SANITIZERS=ON`.
