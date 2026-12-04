# 8. Layout e pintura

> - **Escopo:** quais modelos de layout CSS o tbox implementa, onde ele simplifica, e como a árvore de caixas vira comandos de desenho.
> - **Código relacionado:** `include/tbox/layout.h`, `src/layout/` (escrita vertical: `tbox_layout_writing.c`), `include/tbox/render.h`, `src/render/tbox_render.c`, `src/output/tbox_raster.c`
> - **Veja também:** [HTML e CSS](07-html-e-css.md), [Texto e fontes](09-texto-e-fontes.md), [CSS suportado](referencia/css-suportado.md), [Débito técnico](dev/debito-tecnico.md#layout)

O contexto de unidades usado para tracks de Grid também carrega os eixos
da raiz para `vi`/`vb`; o frame do próprio elemento continua responsável
pelos seus lados lógicos. Essa informação acompanha o estilo, sem global.

## A árvore de caixas

Quebras `break-all`/`line-break:anywhere`, emergência de `overflow-wrap`,
mínimo intrínseco e reticências preservam grafemas estendidos dentro de
cada trecho. O mesmo limite inclui a inicial de `::first-letter`.
A segmentação comum e suas limitações entre elementos estão no
[capítulo de texto](09-texto-e-fontes.md#grafemas-estendidos).

Um run pode conter glifos de fontes de fallback: `glyph.font` escolhe a
face de rasterização daquele glifo (NULL usa `run.font`). O cluster continua
referido aos bytes do texto original; trocar de fonte não separa palavras.
Medição/caret usam os mesmos avanços, bounds de tinta consultam a face do
glifo, e damage inclui sua identidade e considera as métricas de fallback
na margem conservadora dos bounds. O cache de fontes deve viver mais que
a árvore e a lista de pintura.

### Execução do fluxo fundamental

A etapa 5 eliminou a altura de linhas anônimas que contêm somente espaços
colapsáveis. Elas não interrompem margens adjacentes. Quebras explícitas,
espaços preservados, marcadores e controles conservam sua altura; pre vazio
e EOF depois da última quebra não inventam linha. A execução inclui espaços
entre caixas atômicas e collapsing; segue por posicionamento, tabelas e rolagem, com
regressões de geometria e comparação visual antes de avançar cada atividade.
Um br sozinho entre blocos inicia uma linha anônima; display:none e
posicionamento fora do fluxo impedem sua contribuição à linha.
Espaços colapsados entre nós conservam a largura da primeira ocorrência e
seu estilo de origem, inclusive antes de inline-blocks. A mesma medida
alimenta quebra de linha, tamanhos intrínsecos e posicionamento dos runs.
O collapsing usa a maior margem positiva somada à
menor margem negativa em cada par adjacente; a dupla negativa deixa de
somar ambos os módulos. Collapsing pai/filho e conjuntos através de blocos
vazios propagam margens efetivas. O layout de bloco devolve um resultado privado por
chamada com os extremos positivo/negativo antes e depois da caixa e a
possibilidade de atravessá-la. Não basta propagar a soma: 20px e -10px ainda
precisam colapsar corretamente com um terceiro valor. Bordas, padding,
linhas, clearance, altura definida e limites de BFC encerram os conjuntos.
Esse resultado vive na pilha, sem alterar tbox_layout_box ou a API pública.

No incremento de posicionamento, um resolvedor por eixo aplica a equação de
insets, tamanho final e margens. Margens auto dividem o espaço livre; na
horizontal, excesso com duas auto respeita a direção do containing block.
A coordenada vertical é finalizada depois do conteúdo, permitindo bottom
com altura auto. A tradução dessa caixa preserva descendentes fixed ligados
ao viewport. Containing blocks de altura auto e posição estática são as
atividades seguintes, ainda separadas desse resolvedor.

Para alturas finais de containing blocks, uma passada antes da pintura
percorre caixas de cima para baixo. Ela reconstrói os absolutos/fixos que
dependem do eixo vertical usando a padding box final, e só então visita
seus descendentes. Isso evita finalizar recursivamente durante a construção
de cada ancestral. Caixas antigas ficam na arena do frame até o reset.
Grid/Flex e referenciais verticais conservam seus caminhos próprios
até a integração nas etapas correspondentes.

Posição estática em fluxo de bloco usa o content box do pai imediato e o
cursor após o conteúdo anterior, sem ocupar espaço. Em eixos com os dois
insets auto, aplica essa âncora depois de medir a caixa; a passada de altura
final preserva a âncora. Dentro de linhas, usa um marcador atômico de tamanho zero por nó fora do
fluxo: não mede, não cria oportunidade de quebra nem aumenta a linha. A
montagem visual registra sua âncora e a construção de texto cria a caixa
real depois, com o contexto posicionado correto. A mesma sequência permite
acompanhar alinhamento e reordenação bidi sem desenhar o marcador.

O complemento de blocos resolve margens horizontais auto após as restrições
de largura. Divide a sobra positiva, zera autos quando há excesso e usa a
direção do pai para resolver overconstraint. Itens de Grid/Flex, floats e
caixas inline atômicas mantêm seus próprios algoritmos de distribuição.
No relativo com left e right definidos, a direção do containing block
escolhe o lado que prevalece; a direção oposta no próprio filho não muda
essa escolha. O deslocamento continua apenas visual, sem alterar irmãos.

O dimensionamento de absoluto com width auto e ambos os insets horizontais
auto usa a distância da âncora estática à borda oposta do containing block.
Um construtor privado compartilha esse shrink-to-fit entre fluxo, linhas e
finalização. Imagens, textarea e tamanhos determinados por aspect-ratio
continuam em seus caminhos de dimensionamento próprios.

O layout aplica a contribuição mínima da fonte/line-height do
bloco à linha (strut). Ascendentes e descendentes são combinados em torno
da baseline, incluindo deslocamentos de vertical-align. Linhas sem conteúdo
em fluxo conservam altura zero; uma quebra explícita cria a contribuição.

Tabelas resolvem margens horizontais depois que o algoritmo de colunas
determina a largura efetiva, incluindo encolhimento auto. O reposicionamento
move conteúdo, bordas colapsadas e caption juntos. A finalização posicional
reconstrói os absolutos da subárvore com seus containing blocks reais, para
que uma referência externa à tabela não acompanhe essa tradução indevidamente.
Na folha UA, os grupos da tabela usam middle, enquanto linhas/células
herdam explicitamente esse alinhamento; tr diretamente em table também usa
middle. Assim overrides do autor no grupo, linha ou célula continuam
funcionando, inclusive após rollback. A translação do conteúdo conserva
rect e line_y coerentes. Regras de referência: [HTML Rendering — Tables](https://html.spec.whatwg.org/multipage/rendering.html#tables-2).
O padrão UA de table é box-sizing: border-box: uma largura declarada inclui
padding e bordas da tabela. A declaração participa normalmente da cascata,
portanto content-box do autor e revert são resolvidos pelo Style, antes
do cálculo das colunas; o layout não impõe esse padrão por fora da cascata.

O dimensionamento usa uma única grade também para tabelas sem spacing,
seções ou spans. O limite mínimo da própria tabela é resolvido no containing
block e passado ao algoritmo de colunas; o encolhimento auto respeita esse
limite depois de medir o conteúdo. Isso evita depender de um recurso visual
para escolher entre algoritmos de largura distintos. Larguras intrínsecas
maiores que max-width ainda podem fazer a grade exceder o limite, como no
modelo de tabelas CSS; distribuição detalhada de spans continua aproximada.

Direction da tabela determina a posição física das colunas: a coluna
inicial fica à direita em RTL. Ocupação, índices de spans e ordem DOM
continuam na ordem lógica. Colspan e colgroup calculam seus bounds pelas
extremidades físicas; arestas colapsadas mapeiam vizinhos/lados da mesma
forma. Em empate de largura/estilo de células com bordas equivalentes, a
célula no início da direção da tabela tem prioridade. Referência:
[CSS 2.2 §17.5/17.6.2](https://www.w3.org/TR/CSS22/tables.html#table-layout).

A altura declarada da tabela é um mínimo da grade, sem incluir caption.
Após medir células/rowspans, a grade distribui altura excedente em proporção
às alturas das linhas (igualmente se todas forem zero), antes de posicionar
células e alinhar seu conteúdo. Bordas/padding/box-sizing e height percentual
com containing block definido são resolvidos antes dessa distribuição.
Conteúdo maior conserva sua altura mesmo com height/max-height menores.
Essa política de distribuição preenche a liberdade deixada pelo
[CSS 2.2 §17.5.3](https://www.w3.org/TR/CSS22/tables.html#height-layout);
percentuais de linhas/células ainda pertencem ao complemento de tabelas.

Caption ocupa o wrapper de fluxo, fora da border box da grade. A margin box
da tabela inclui caption e margens; content/padding/border boxes descrevem
apenas a grade. Isso permite pintar fundo/bordas e resolver o containing
block sem incluir a legenda. A grade devolve os espaços de caption acima e
abaixo em um resultado privado por chamada; não há um nó DOM sintético.
No fluxo de blocos, o avanço inclui todo o wrapper. Caption usa a largura
externa final da tabela e seu mínimo intrínseco restringe a largura da grade.
Integrações de fragmentação e sizing de itens Grid/Flex permanecem nessas
famílias. Referência: [CSS 2.2 §17.4–17.5](https://www.w3.org/TR/CSS22/tables.html#model).

Todos os captions visíveis participam do wrapper, na ordem de origem de
cada lado. O primeiro thead visível precede as linhas comuns e o primeiro
tfoot visível as sucede, independentemente da posição no DOM; grupos
adicionais conservam sua posição entre os grupos comuns. A preparação só
reordena registros privados e conserva nós/links do documento.

Células alinhadas por baseline compartilham a referência da primeira linha
em fluxo, ou a borda inferior do conteúdo quando não há linha. A linha da
tabela reserva espaço acima/abaixo dessa referência antes de distribuir
altura; rowspan usa a baseline de sua primeira linha. Conteúdo posicionado
ou flutuante não fornece baseline. Fontes/padding distintos deixam de ser
tratados como top. Casos com deslocamentos tipográficos aninhados continuam
dependentes da representação de linhas da família de texto.
O construtor devolve a altura intrínseca do conteúdo da célula por um
resultado privado da chamada. Height CSS restringe a altura mínima da linha,
sem tornar uma célula vazia um conteúdo alto que empurre a baseline comum.
Essa separação também preserva conteúdo quando height da célula é zero.

### Papéis CSS de tabela

Display table/inline-table e os papéis table-cell/row, grupos, colunas e
caption usam a mesma grade das tabelas HTML. A classificação consulta o
estilo resolvido, sem trocar tags, links ou identidade do DOM. O caminho
legado sem declaração display conserva a interpretação das tags de tabela
com display block; defaults UA tipados, overrides explícitos e conversões
computadas têm prioridade nessa classificação.
Inline-table entra como caixa atômica com shrink-to-fit e baseline da
primeira linha, excluindo captions. Os atributos de
span/nowrap continuam restritos aos elementos HTML correspondentes.
Hierarquias explícitas e incompletas recebem a mesma grade. Fragmentação
e os demais limites de tabelas continuam separados; aceitação
sintática não certifica combinações não verificadas. Referências:
[CSS 2.2 §17.2](https://www.w3.org/TR/CSS22/tables.html#table-display)
e [CSS Display 3](https://www.w3.org/TR/css-display-3/#layout-specific-display).

Os wrappers anônimos são preparados antes da construção de caixas, em
uma árvore privada do frame quando a classificação detectar estrutura
incompleta. O passe remove filhos irrelevantes de colunas, conserva espaços
significativos e agrupa sequências em linhas/células/tabelas ausentes.
Os estilos anônimos herdam do pai e reiniciam propriedades não herdadas;
não recebem seletores nem atributos HTML. Cópias usam uma tabela de estilo
indexada e um mapa de identidade locais. Após o layout, cada caixa volta
ao nó original; caixas sintéticas passam a node=NULL. A restauração ocorre
antes de expor o resultado ao contexto. Não há links temporários no DOM do
chamador nem estado global. Referência:
[CSS 2.2 §17.2.1](https://www.w3.org/TR/CSS22/tables.html#anonymous-boxes).

Blockification é concluída no Style depois da cascata/rollback, antes de
normalizar tabelas. A posição estática de um absoluto conserva o tipo
anterior à conversão para escolher a âncora inline ou de bloco, em LTR e
bidi. Um override block em table/td deixa de ser reclassificado pela tag;
eventuais filhos de tabela geram seus wrappers próprios.

### Compatibilidade de layout em quirks

Inlines vazios com borda, padding ou margem horizontal entram na sequência
como contribuições sem texto e sem espaço sintético. Suas extremidades
ocupam largura; padding/borda vertical isolados não criam linha. Em quirks
e limited-quirks, um inline sem texto e sem borda/padding horizontal não
contribui line-height, mesmo que suas margens horizontais ocupem largura.
Standards conserva o line-height nesse caso. A contribuição pertence ao
frame e não altera o estilo computado. Bidi preserva o fragmento vazio e
suas extremidades; medidas min/max-content incluem essas extremidades.
A propagação de métricas através de todos os ancestrais inline continua
na família de texto. O Firefox medido conserva a altura quando há margem
horizontal; a divergência com §3.3 e seus casos WPT está registrada no
fixture específico. Referência:
[Quirks §3.3](https://quirks.spec.whatwg.org/#the-line-height-calculation-quirk).

No layout automático, width de célula é uma preferência de coluna, que
pode encolher até o mínimo do conteúdo; min-width continua sendo mínimo.
No layout fixo a largura declarada continua dimensionando a coluna. A
exceção quirks para td/th com atributo nowrap e width de comprimento não
zero promove essa preferência a mínimo, sem afetar percentuais nem células
sem o atributo. Col/colgroup preservam seus mínimos próprios.
Referências: [Quirks §3.9](https://quirks.spec.whatwg.org/#the-table-cell-nowrap-minimum-width-calculation-quirk)
e [CSS Tables 3, medidas de células](https://drafts.csswg.org/css-tables-3/#computing-cell-measures)
(rascunho; a distribuição completa de spans permanece parcial).

Na medição min-content de uma célula HTML auto em quirks, imagens img
inline não introduzem quebras antes/depois de si. A exceção se restringe
ao contexto inline cujo containing block é a própria célula; um bloco
descendente faz sua medição normal. BR e WBR explícitos conservam suas
fronteiras, e o layout final conserva as oportunidades normais de quebra.
Os registros de palavras carregam a identificação da imagem, sem alterar
a sequência reutilizada pelo layout. Outros modos, largura não auto e
outros elementos substituídos ficam fora dessa regra. Imagens sem recurso
decodificado continuam no caminho parcial de texto alternativo.
Referência: [Quirks §3.8](https://quirks.spec.whatwg.org/#the-table-cell-width-calculation-quirk).

Uma tabela vazia elegível em quirks tem height usado zero e bordas usadas
none. Grupos de linhas, caption e colgroup com coluna visível impedem essa
regra; caixas display:none não contam. Padding e largura conservam seus
valores e o estilo computado não é reescrito. A decisão é local ao layout,
com o indicador de supressão de borda já consumido pela pintura. Referência:
[Quirks §3.10](https://quirks.spec.whatwg.org/#the-collapsing-table-quirk).

Em quirks, height percentual de uma caixa em fluxo pode atravessar ancestrais
de altura auto até encontrar uma referência definida ou o viewport. A base
é carregada no contexto privado de layout, separada da altura normal do
containing block: min/max-height, insets e CSS fora de quirks conservam suas
regras. Células e captions interrompem essa procura; a escolha UA para
percentuais em células auto é não resolver a referência circular. Containers
Flex/Grid de altura indefinida também interrompem a procura. O incremento
cobre o referencial horizontal; escrita ortogonal continua na família de
writing-mode. Referência: [Quirks §3.5](https://quirks.spec.whatwg.org/#the-percentage-height-calculation-quirk).

O modo quirks faz height/min-height/max-height de células HTML usarem
border-box no tamanho usado. A largura e o box-sizing computado permanecem
os do CSS do autor. No-quirks e limited-quirks conservam o caminho normal.
O cálculo passa um indicador local ao resolvedor de altura, sem clonar
estilos por célula nem acrescentar estado global. Referência:
[Quirks — table cell height](https://quirks.spec.whatwg.org/#the-table-cell-height-box-sizing-quirk).
No modo quirks ou limited-quirks, linhas de conteúdo inline não criam o
strut do bloco. Fontes de texto, imagens e caixas atômicas continuam
contribuindo suas próprias métricas. O indicador é local à quebra de linhas,
derivado do documento do nó ou do início da sequência anônima, e também
vale ao testar larguras de text-wrap:balance.
No quirks horizontal, html auto cresce no mínimo até o viewport descontadas
suas margens. Body auto em fluxo, sem float, inline-level ou column-span,
cresce até o conteúdo de html descontadas as próprias margens. A passada
privada acontece antes de finalizar os absolutos, para que bottom e altura
percentual usem as padding boxes ampliadas. Referenciais ortogonais ficam
para o complemento de escrita vertical.

### Fronteiras de quebra no fluxo inline

Trechos unidos sem espaço entre nós não criam uma oportunidade de quebra.
O algoritmo olha o próximo trecho indivisível antes de decidir a quebra,
para mover a palavra inteira à próxima linha. Imagens e caixas atômicas
oferecem oportunidades antes/depois, conservando a ausência de espaço no
desenho. O cálculo intrínseco usa as mesmas fronteiras. Regras Unicode de
GL/WJ/ZWJ, grafemas e a seleção por ancestrais em white-space aninhado
continuam na família de texto. Referência: [CSS Text 3, §5.1](https://drafts.csswg.org/css-text-3/#line-break-details).

Wbr registra uma oportunidade explícita para o próximo trecho sem criar
palavra, espaço, hífen ou linha por conta própria. Hidden e nowrap do
contexto são respeitados. Essa origem explícita é preservada na sequência
privada para distingui-la das oportunidades normais ao redor de imagens.

### Blocos dentro de inline

Um bloco em fluxo dentro de inline divide os ancestrais inline em trechos
antes/depois, para que o construtor comum de filhos receba a sequência real
inline/bloco/inline. A preparação usa cópias rasas dos nós de ligação na
arena do frame e uma tabela de estilos que referencia os estilos originais.
Filhos atômicos/blocos conservam suas subárvores. Depois do layout, as
referências das caixas às cópias voltam aos nós originais. O DOM e sua
revisão não mudam; foco e eventos continuam usando a identidade original.
O caminho só é ativado quando há esse aninhamento. Margens e floats seguem
o construtor de fluxo existente, em vez de simular um bloco como palavra
atômica. Decoração de fragmentos inline complexos continua na família de
pintura/texto.

### Placeholders de elementos adiados

`audio`, `video`, `object`, `embed` e `track` usam uma caixa de texto
atômica com a mensagem `"<tag> is not supported yet."`. O texto pertence ao
layout, sem mutar o DOM. Filhos, inclusive conteúdo de fallback e elementos
posicionados, não são desenhados. A folha UA fornece `inline-block`, borda,
padding e fundo; CSS do autor pode alterar a aparência e ocultar a caixa.
Não há reprodução, decodificação nem carregamento desses recursos.

### Rascunho do layout

A árvore de caixas, os runs, os glifos e as bordas colapsadas da tabela vivem
na arena do frame. O trabalho intermediário não: `tbox_layout_build_text_runs`
abre uma arena de rascunho por caixa (palavras, linhas, níveis bidi, saída do
shaping e os runs enquanto são montados) e a destrói ao retornar;
`tbox_layout_build_table_extended` faz o mesmo com a grade (linhas, células,
colunas e as bordas colapsadas ainda em construção), e cada medida de tamanho
intrínseco com as palavras que mede. Ao sair, runs, glifos e bordas são
copiados para a arena do frame no tamanho exato. Uma caixa aninhada
(inline-block, tabela dentro de célula) abre o próprio rascunho, então a
memória intermediária nunca passa da profundidade da árvore. O que vai para
a árvore precisa ser alocado com a arena do frame (`arena`), nunca com a de
um vetor de rascunho (`vector->arena`).

As palavras de uma célula de tabela são coletadas e medidas uma vez só: a
medida intrínseca das colunas (`tbox_layout_intrinsic_content_keep`) as
guarda no rascunho da tabela, e o layout da célula as recebe por
`tbox_layout_positioned_context.premeasured` em vez de coletar de novo. O
reaproveitamento vale só para o próprio nó, com o mesmo estilo e o
conteúdo inteiro, e só quando todas as palavras são texto: inline-block,
float e imagem dependem da largura que a célula recebe e são medidos de
outro jeito na medida intrínseca (`has_min_width`), então a célula coleta
de novo.

### SVG inline

O SVG externo ocupa uma caixa atômica no layout HTML. Seu conteúdo usa
coordenadas vetoriais, sem caixas HTML para cada forma. A resolução de estilo
prepara instâncias de `use` na arena do frame, herdando do elemento que as
referencia, sem alterar o DOM. `defs` e `symbol` são definições não pintadas.
O Render emite caminhos preenchidos e traçados; o Output usa o rasterizador
de contornos e o stroker do FreeType já obrigatório, com estado local e
destruição explícita. Geometria e estilo entram por conteúdo no damage.
O primeiro recorte inclui formas básicas, referências locais, `viewBox`,
transformações afins, cores sólidas e tracejado com `pathLength`. SVG externo,
texto SVG, paint servers, filtros SVG e `foreignObject` ficam fora do recorte.

São suportados `svg`, `g`, `defs`, `symbol`, `use`, `path`, `rect` (com
`rx`/`ry`), `circle`, `ellipse`, `line`, `polyline` e `polygon`. `use` aceita
`href="#id"` e o alias `xlink:href`, apenas no mesmo documento. As definições
podem estar num SVG de tamanho zero; não ocupam espaço quando instanciadas.
Cada instância recalcula a herança a partir de `use`, incluindo `currentColor`
e custom properties. Os seletores casam na árvore original das definições;
não há implementação geral de shadow DOM nem seus eventos.

A caixa externa aceita dimensões CSS, atributos `width`/`height`, percentuais
com containing block definido, min/max, flex/grid e participação atômica em
linhas. A dimensão automática usa a proporção de `viewBox` quando possível;
sem tamanho, o fallback é 300px de largura e 150px de altura (ou a altura da
proporção). Não implementa todos os casos de tamanho intrínseco de navegador.
`viewBox` e `preserveAspectRatio` (`none`, alinhamentos e `meet`/`slice`)
mapeiam o desenho ao content box. Viewports internos são recortados por
padrão; `overflow:visible` libera a pintura. SVG não ganha caixas HTML para
cada forma; o hit-test continua sendo da caixa externa, não da geometria.

Os comandos `M/L/H/V/C/S/Q/T/A/Z`, absolutos e relativos, são amostrados por
subdivisão adaptativa. Subcaminhos preservam movimentos e fechamento explícito;
o preenchimento fecha contornos abertos implicitamente, o traço não.
`fill-rule` aceita `nonzero` e `evenodd`. Os traços têm pontas
`butt`/`round`/`square`, junções `miter`/`round`/`bevel`, limite de miter,
tracejado e deslocamento. `pathLength` positivo ajusta as distâncias de
tracejado. O traço é construído nas coordenadas do desenho e depois
transformado, preservando a escala não uniforme. Opacidade de grupo compõe
as sobreposições uma vez, usando as camadas existentes.

Limites: 64 níveis de instanciação, 16384 nós por SVG externo, 16384
segmentos amostrados por geometria, 32 entradas de tracejado e 1024 pontos
em `polyline`/`polygon`. Valores não finitos, referências ausentes/cíclicas
e geometrias inválidas são ignorados. Tracejados fechados ainda podem mostrar
pontas separadas na emenda; tracejados de comprimento zero não produzem pontos.
Não há gradientes/patterns SVG, `clipPath`, máscaras/filtros SVG, marcadores,
texto, SMIL, `foreignObject`, SVG externo nem namespaces XML completos.
As novas propriedades de pintura não interpolam em transições/keyframes.

Fixtures: `svg-basic-shapes`, `svg-paths`, `svg-strokes`, `svg-symbols`,
`svg-compositing` e `svg-style-layout`. Nenhum exige backend de janela.


`tbox_layout_build` transforma DOM + estilos em uma árvore de
`tbox_layout_box`. Cada caixa tem os quatro retângulos do modelo de caixa
CSS (`margin_box`, `border_box`, `padding_box`, `content_box`), em pixels,
relativos à janela. Caixas de texto carregam também `text_runs`: trechos de
uma linha com a mesma fonte e o mesmo estilo.

```mermaid
flowchart TB
    P["#60;p#62; texto #60;b#62;negrito#60;/b#62; #60;a#62;link#60;/a#62;"] --> BOX["tbox_layout_box (p)"]
    BOX --> R1["run: 'texto ' (estilo do p)"]
    BOX --> R2["run: 'negrito' (estilo do b)"]
    BOX --> R3["run: 'link' (estilo do a)"]
```

Regras que explicam a maior parte do comportamento:

- **Elementos inline não ganham caixa**; contribuem runs para o bloco que os
  contém, cada um com o próprio estilo (cor, fonte, fundo, decoração,
  `vertical-align`), em qualquer profundidade de aninhamento.
- **Conteúdo inline solto** num container de bloco (texto direto em
  `<body>`, um `<span>` entre dois `<div>`) ganha uma **caixa anônima**
  (`node == NULL`) com só as propriedades herdáveis do pai.
- **`text-decoration` se propaga** para o texto dos descendentes e para
  o texto anônimo do bloco, menos para inline atômico (`inline-block`,
  `inline-flex`, `inline-grid`), float ou caixa fora do fluxo
  (`tbox_style.decoration_propagated`). O run desenha as próprias linhas e
  as herdadas, estas com estilo, cor e espessura do ancestral decorado mais
  próximo.
- **`<p>`, `<h1>`–`<h6>`, `<li>`, `<td>`/`<th>`, `<caption>`, `<summary>`, `<button>` e `<pre>`**
  são um único contexto inline, a menos que tenham um filho de bloco
  em fluxo (`display: block`/`flex`/`grid`, não `absolute`/`fixed`): aí viram
  container de bloco, com o texto antes e depois do bloco em caixas
  anônimas (`tbox_layout_is_inline_box`). Num `<li>` assim, o marcador vai
  para a primeira caixa anônima; se o item começa com um bloco, o marcador
  fica ao lado do topo desse bloco. Um bloco dentro de inline divide os
  ancestrais inline em trechos antes/depois, usando cópias de ligação no
  frame e restaurando a identidade dos nós nas caixas.
- **`::before`/`::after`** são nós sintéticos (tag `::before`/`::after`,
  um filho de texto) que a Style cria; `tbox_layout_build` os encaixa como
  primeiro/último filho do elemento enquanto monta a árvore e os retira no
  fim — o documento do chamador não muda. A partir daí seguem as mesmas
  regras de qualquer filho (inline, bloco, inline-block…).
- **`inline-block`/`inline-flex`/`inline-grid`** viram uma "palavra atômica" na linha:
  a caixa é medida (largura declarada ou shrink-to-fit), entra na quebra de
  linha e se alinha pela baseline da sua última linha.
- `display: none` não gera caixa; `visibility: hidden` gera caixa e não
  pinta.
- Em `<details>` fechado, somente o primeiro `<summary>` gera caixa. Em
  `<fieldset>`, o primeiro `<legend>` começa no topo da caixa. A borda
  superior passa pelo meio dela, e o conteúdo vem depois da legenda. Ela é
  `display: block` na folha UA, mas com largura automática encolhe até o
  conteúdo (regra de renderização do HTML), e nunca divide linha com o
  conteúdo que vem depois.
- Um `input type=color` se alinha na linha como uma linha de texto
  centralizada sobre a amostra, e não pela borda de baixo; assim fica
  alinhado com campos de texto e botões de outra altura.
- Em `<picture>`, o primeiro `<source>` anterior ao `<img>` com `srcset` e
  tipo de imagem aceito fornece o arquivo desenhado. Usa a primeira URL do
  `srcset`; fontes com `media` são ignoradas e o `<img src>` serve de fallback.
  Veja `tests/assets/html-picture-and-map.html`.
- `<ruby>` participa da linha como uma unidade indivisível. Cada `<rt>` fica
  acima e centralizado no texto-base correspondente; sua altura aumenta a
  linha ao redor. Os caracteres de `<rp>` não são desenhados.

**Inline fora do fluxo:** `absolute`/`fixed` dentro de um contexto de
texto ganham caixas próprias e não contribuem palavras, largura ou altura
à linha. A caixa usa o contexto posicionado do bloco e os mesmos recortes
dos demais elementos. Isso inclui spans aninhados e texto auxiliar
`.visually-hidden` em células, sem exigir `display: block` no autor.

## O que está implementado

| Área | Situação |
|---|---|
| **Fluxo de bloco** | Largura do pai, `width`/`height`, min/max, `box-sizing`, `aspect-ratio`, `min-content`/`max-content`/`fit-content`. |
| **Margens** | Autos horizontais após min/max-width, com distribuição da sobra e excesso por direção do pai. Collapsing entre irmãos, pai/filho e através de blocos vazios: maior positiva + menor negativa. Bordas, padding, linhas, BFC e clearance delimitam os conjuntos; altura/min-height controlam a propagação inferior. |
| **Texto em linha** | Quebra por palavra, `white-space` (normal, nowrap, pre, pre-wrap, pre-line, break-spaces), `overflow-wrap`, `word-break`, hifenização por soft hyphen (o traço mostrado vem de `hyphenate-character`), `line-break: anywhere`, `text-align` (incl. justify, desligável com `text-justify: none`), `text-align-last`, `text-indent` (hanging, each-line), `text-wrap: balance`, `line-height`, `letter-`/`word-spacing`, `text-overflow`, `line-clamp`, `tab-size`. |
| **Posicionamento** | `relative`, `absolute` (contra o ancestral posicionado mais próximo), `fixed` (contra a janela), `sticky` (dois eixos, insets limitados pelo scrollport e containing block), `z-index`, `inset`. Com `width: auto`, `absolute`/`fixed` com `left` e `right` estica entre eles; com um só, é shrink-to-fit. Insets definidos distribuem espaço livre entre margens auto; excesso/overconstraint horizontal usa a direção do containing block. Bottom com altura de conteúdo é finalizado após medir a caixa. |
| **Listas** | Marcadores `outside`/`inside`, `list-style-type` (disc, circle, square, decimal, letras, romanos, grego, disclosure…), `list-style-image`, `::marker` (cor, fonte, `content`). |
| **Tabelas** | `caption`, `colgroup`/`col`, `thead`/`tbody`/`tfoot`, `colspan`/`rowspan`, `border-collapse`, `border-spacing`, `table-layout: fixed`, `empty-cells`, `vertical-align` em células, blocos dentro de células. Layout automático como nos navegadores: cada coluna tem min/max-content e talvez largura em `px` ou `%`. Tabela com `width: auto` encolhe até o conteúdo. A sobra vai primeiro às colunas `%`, depois às fixas, depois às automáticas até o max-content, e o resto na proporção dele. Linhas com `visibility: collapse` dimensionam as colunas. O `height` em px de um `<tr>` é a altura mínima da linha, também numa linha sem células. A folha UA dá `border-spacing: 2px` e `padding: 1px` às células. |
| **Multicolunas** | `column-count`, `column-width`, `columns`, `column-gap`, `column-fill`, `column-rule` e longhands, `column-span: all`; fragmentação de blocos e linhas. |
| **Flexbox** | CSS Flexbox Level 1 §9: direção (incl. reversa), wrap, `justify-content`, `align-*`, `place-*`, `gap`, `flex-grow/shrink/basis`, `order`, margens auto, mínimo automático, min/max. |
| **Grid** | `grid`/`inline-grid`, trilhas explícitas e implícitas, áreas e linhas nomeadas, spans, auto-placement por linha/coluna com `dense`, alinhamento e `order`; ver [CSS Grid](#css-grid-nível-1). |
| **Escrita vertical** | `writing-mode` (`vertical-rl`/`-lr`, `sideways-rl`/`-lr`), `text-orientation`, `text-combine-upright: all`, propriedades lógicas no modo, fluxos ortogonais (ver [Escrita vertical](#escrita-vertical)). |
| **`direction`** | `ltr`/`rtl` (CSS ou atributo HTML `dir`, que perde para qualquer CSS), herdado: troca o lado de `*-inline-start`/`-end` (margens, paddings, `inset`, bordas e cantos lógicos), resolve `text-align: start`/`end` (e o `start` inicial), faz uma linha flex (`row`) começar na direita e é a direção base do texto [bidirecional](09-texto-e-fontes.md#texto-bidirecional). |
| **`unicode-bidi`** | `normal`, `embed`, `isolate`, `bidi-override`, `isolate-override`, `plaintext` (não herdado; `<bdo>`, `<bdi>` e `dir` dão o valor padrão): ver [Texto bidirecional](09-texto-e-fontes.md#texto-bidirecional). |
| **Imagens** | `<img>` inline ou como caixa (block/flex item), proporção preservada, `object-fit`, `object-position`, `image-rendering`. PNG/JPEG etc. via `stb_image`. `<img>` inline ocupa na linha a caixa de margem inteira, com padding, borda e margem, e pinta fundo e borda como uma caixa. A imagem preenche o content box. Escala em luz linear: filtro triangular (bilinear) ao ampliar, como nos navegadores, e Mitchell ao reduzir. `pixelated`/`crisp-edges` usam o pixel mais próximo. |
| **Overflow** | `overflow-y: auto/scroll/hidden/clip`, `overflow-x` com recorte; rolagem nos dois eixos com barras. Limites horizontais medidos antes da translação, inclusive à esquerda em RTL; overflow de descendentes recortados não se propaga. |
| **Unidades de viewport e `@media`** | Resolvidas contra o tamanho atual da janela. |
| **`zoom`** | `normal`, `<number>`, `<percentage>` (ver [abaixo](#zoom)). Afeta o layout, não é transformação. |
| **`resize`** | Alça no canto da caixa que muda `width`/`height` arrastando (ver [Redimensionar](06-eventos-e-interatividade.md#redimensionar-resize)). |

## zoom

`zoom` segue o comportamento padronizado (CSS Viewport; Firefox 126+ e
Chrome): o fator efetivo de um elemento é o produto do seu `zoom` pelo dos
ancestrais (`tbox_style.zoom`, lido por `tbox_style_zoom()`, que trata o 0
de um estilo montado à mão como 1). O Style aplica o fator onde resolve os
comprimentos — `tbox_style_units.zoom` multiplica as unidades absolutas
(`px`, `pt`, `cm`, `in`…), os tamanhos de fonte nomeados (`medium`…) e
`thin`/`medium`/`thick` de borda — e os atributos `width`/`height` de
`<img>`. `em` segue o `font-size` já ampliado e `rem` usa o tamanho da raiz
sem zoom vezes o fator do elemento, então nada é aplicado duas vezes;
percentuais e unidades de viewport não mudam. Valores herdados em px
(`font-size`, `line-height`, `letter-`/`word-spacing`, `text-indent`)
são multiplicados só pelo fator próprio do filho, para que pai `zoom: 2` e
filho `zoom: .5` deem o tamanho normal. O Layout multiplica o tamanho
natural das imagens (`<img>`, `input type=image`, `object-fit: none`/
`scale-down` e `background-image` em `auto`).

Limitações: `reset` não existe; `zoom: inherit` vale 1; não anima; tamanhos
embutidos dos controles (caixa do checkbox, setas, barras de rolagem, a
alça de `resize`) não ampliam; propriedades registradas por `@property`
são substituídas sem zoom e ampliadas pela propriedade que as usa. Veja
`tests/assets/interaction-zoom-and-resize.html`.

text-align start/end em plaintext usa a direção inline do parágrafo; linhas
neutras conservam a direção anterior para alinhamento, separada dos níveis
UBA. O fallback de justify na última linha também usa esse início lógico.
Input/textarea/select horizontais têm sincronização visual no contexto;
a área do rótulo do select é compartilhada com o recorte no render.

## Escrita vertical

`writing-mode` (herdado; `horizontal-tb`, `vertical-rl`, `vertical-lr`,
`sideways-rl`, `sideways-lr`, e os legados `tb`/`tb-rl` como
`vertical-rl`, `lr`/`lr-tb`/`rl`/`rl-tb` como `horizontal-tb`) não é
um segundo algoritmo de layout: uma subárvore vertical é **diagramada como
se fosse horizontal, num referencial próprio**, e uma transformação a leva
para a tela (`src/layout/tbox_layout_writing.c`).

- **Referenciais** (`tbox_style_frame`): `vertical-rl` e `sideways-rl`
  giram 90° no sentido horário (o topo do referencial é a direita da
  tela: blocos fluem da direita para a esquerda, a linha de cima para
  baixo); `vertical-lr` transpõe x e y (o topo é a esquerda); `sideways-lr`
  gira no sentido anti-horário (o topo é a esquerda, a linha corre de baixo
  para cima). Em todos, a borda de cima do referencial é *block-start* e a
  da esquerda é *inline-start* (com `direction: rtl`, a da direita).
- **Estilo**: as propriedades lógicas já saem do Style nos lados físicos
  certos (`tbox_style_logical_side`: `margin-block-start` é a margem
  direita em `vertical-rl`; `inline-size` é a altura; cantos
  `border-start-end-radius` etc.). `tbox_style_frame_side` dá o lado
  físico de cada lado do referencial.
- **Mudança de referencial**: `tbox_layout_build_element_sized` compara o
  referencial do `writing-mode` do elemento com `tbox_style.layout_frame`
  (o referencial em que o estilo está escrito, `NONE` para tudo o que vem
  do Style). Se diferem, `tbox_layout_build_orthogonal` cria uma
  `tbox_style_table` com os estilos da subárvore convertidos para o novo
  referencial (lados e tamanhos permutados, `layout_frame` marcado),
  apoiada na tabela original por `tbox_style_table.fallback`, e diagrama o
  elemento nela, na origem. Documentos sem escrita vertical só pagam uma
  comparação por caixa.
- **Tamanho** (CSS Writing Modes 3 §7.3): o tamanho inline de uma caixa
  ortogonal é *fit-content* dentro da altura do bloco de contenção, se
  definida, ou da janela; o tamanho de bloco vem do conteúdo (as colunas).
  A raiz (`<html>`) vertical ocupa a janela inteira. Na medição intrínseca
  (`tbox_layout_intrinsic_outer`), a caixa é diagramada para medir.
- **Resultado**: a caixa do elemento fica nas coordenadas do pai (com o
  estilo do pai, que pinta fundo e borda na tela) e tem um único filho
  anônimo (`style == NULL`, mesmo `node`) com `has_transform` e a matriz
  do referencial: dentro dele ficam os filhos e as linhas, no referencial.
  Pintura, repintura parcial, hit testing e `tbox_layout_translate` usam o
  caminho das [Transformações](#transformações) sem nada novo. Um
  `transform` CSS dentro do referencial é conjugado para continuar físico
  (`tbox_layout_frame_transform`); `offset-path` é amostrado com a caixa
  e a referência na orientação da tela (`tbox_layout_frame_upright`), e o
  bloco de contenção de um movimento logo abaixo da caixa que inicia o
  modo é ela mesma, no referencial. `::first-letter` é convertido para o
  referencial do bloco. A folha UA usa `margin-block`/
  `padding-inline-start` em parágrafos, títulos e listas, então eles
  também seguem o modo.
- **Texto**: as linhas são moldadas por uma variante vertical da face;
  glifos em pé, `text-orientation` e `text-combine-upright` estão em
  [Texto e fontes](09-texto-e-fontes.md#escrita-vertical).
- Floats, flex, grid, multicolunas, `text-align` e alinhamentos funcionam
  no referencial, então seguem os eixos lógicos: `float: left` é o lado
  *line-left* (o topo), uma linha flex (`row`) corre na direção inline.
  Uma subárvore horizontal dentro de uma vertical (ou `vertical-lr` dentro
  de `vertical-rl`) é outra mudança de referencial.

Limitações (status X*): imagens (`<img>`, `background-image`, gradientes,
`border-image`, sombras) de caixas *dentro* do referencial giram junto com
ele (a caixa que inicia o modo vertical pinta as suas na tela); caixas
`absolute`/`fixed` dentro de uma subárvore vertical usam a caixa que a
inicia como bloco de contenção, e as ancoradas pelo lado que vira o fim do
bloco (`left` em `vertical-rl`) caem na simplificação de altura `auto`
acima; `overflow` não troca de eixo e não há rolagem horizontal;
tabelas e controles de formulário verticais não são suportados (giram como
qualquer conteúdo); percentuais de margem/padding resolvem contra a
largura do referencial. Veja `tests/assets/text-vertical-writing.html`.

## Floats

`float` (`left`, `right`, `inline-start`/`inline-end` pela `direction` do
bloco que contém), `clear` e `shape-outside` seguem CSS 2.1 §9.5 e CSS
Shapes 1 (`src/layout/tbox_layout_float.c`). O estilo bloqueifica o
`display` de um float e zera `float` em caixas `absolute`/`fixed` e em
itens flex (`tbox_style_finish_float`).

Cada contexto de formatação de bloco (BFC) tem um `tbox_layout_floats`,
criado pela caixa que o estabelece (raiz, float, `absolute`/`fixed`,
`inline-block`, flex/grid e seus itens, `display: flow-root`, `overflow` ≠
`visible`, tabelas e células, imagens e controles) e passado aos
descendentes em `tbox_layout_positioned_context.floats` — nada global. Ele
guarda os floats já postos, em coordenadas absolutas, e responde quanto
espaço horizontal sobra numa faixa de y:

- **Float entre blocos** (`tbox_layout_build_children`): construído com
  largura shrink-to-fit e posto a partir de onde o próximo bloco em fluxo
  começaria (regras 1–9: nunca acima de um float anterior, lado a lado,
  descendo até caber). Não move o cursor do fluxo e suas margens não
  colapsam.
- **Float no meio do texto**: vira uma "palavra" de largura zero que leva a
  caixa já construída; `tbox_layout_break_lines` a posiciona no topo da
  linha em que aparece (ou da seguinte, se não couber ao lado das palavras
  já na linha). A caixa vira filha da caixa de texto.
- **Linhas** (`tbox_layout_line_space`): cada linha pergunta a faixa
  `[topo, topo + line-height do bloco)` e ganha `left`/`width`/`y_offset`;
  se a primeira palavra não cabe ao lado dos floats a linha desce até a
  borda inferior deles. Blocos comuns passam por baixo do float (o fundo
  fica sob ele); só as linhas desviam.
- **Blocos que estabelecem BFC** não sobrepõem a margin box dos floats:
  são construídos no espaço que sobra (largura `auto` encolhe) e descem
  quando não cabem (`tbox_layout_build_beside_floats`). Com altura `auto`,
  contêm os próprios floats.
- **`clear`** põe a borda superior do bloco (ou o topo do float) abaixo
  dos floats dos lados pedidos; a margem superior não colapsa através da
  clearance.
- **`shape-outside`**: `circle()`, `ellipse()`, `inset()` (com `round`),
  `polygon()` — o mesmo parser e a mesma geometria do `clip-path` —,
  `margin-box`/`border-box`/`padding-box`/`content-box` (sozinhas, com os
  cantos de `border-radius`) como caixa de referência, `shape-margin` e
  `url()` de imagem com `shape-image-threshold` (o alfa da imagem esticada
  sobre a content box). A linha desvia pela extensão horizontal da forma na
  sua faixa, recortada pela margin box; a posição dos floats continua pela
  margin box.

Render pinta os floats não posicionados depois do conteúdo em fluxo do
seu contexto de empilhamento e antes das caixas posicionadas
(`tbox_render_is_float`); o hit testing segue a mesma ordem.

## Multicolunas

O layout multicoluna mede o fluxo na largura de uma coluna e o fragmenta
entre blocos e caixas de linha. Cada fragmento é uma `tbox_layout_box` na
arena do frame, com o mesmo nó DOM e estilo de origem: pintura e hit testing
usam diretamente sua geometria. A decoração é fatiada nas quebras (sem
repetir as bordas superior/inferior). Os conjuntos separados por
`column-span: all` têm balanceamento próprio; as linhas de `column-rule`
ficam na caixa do contêiner e reutilizam a pintura de bordas.

- `column-count: auto | <inteiro positivo>` e
  `column-width: auto | <comprimento positivo>` seguem o
  [pseudo-algoritmo de CSS Multi-column 1 §3.4](https://www.w3.org/TR/css-multicol-1/#pseudo-algorithm):
  quando ambos são definidos, o count limita a quantidade que cabe pela
  largura preferida. A largura usada distribui o espaço restante igualmente.
  `columns` aceita as duas componentes em qualquer ordem e reinicia as omitidas.
- `column-gap: normal` é `1em` aqui (continua zero em flex); comprimentos e
  percentuais usam a largura do contêiner. A ordem das colunas segue `direction`.
- `column-fill: balance | auto | balance-all`: altura auto sempre equilibra;
  com altura definida, `auto` enche sequencialmente e cria colunas adicionais
  para o lado. `balance`/`balance-all` têm o mesmo efeito nesta tela sem
  paginação. Conjuntos anteriores a um span sempre equilibram.
- `column-rule` aceita largura, estilo de borda e cor, incluindo `currentColor`;
  longhands seguem a prioridade da cascata. A regra fica no centro do gap,
  somente entre colunas ocupadas; não consome espaço nem recebe cliques.
  Inclui estilos sólidos, tracejados, pontilhados, duplos e 3D.
- `column-span: all` em um **filho direto de bloco** atravessa a largura útil,
  encerrando o conjunto anterior e iniciando outro depois. `none` é o padrão.
- Blocos comuns e texto fragmentam entre caixas de linha, inclusive com
  fontes diferentes e `vertical-align`; nenhum glifo determina sozinho a
  quebra. Fundos sólidos e bordas laterais continuam nas duas partes.
  `break-inside: avoid | avoid-column` mantém inteiro um bloco que cabe numa
  coluna; se for maior, a restrição relaxa. `break-before/after: column`
  força a próxima coluna, inclusive dentro de blocos aninhados.
  Marcadores `outside` acompanham a primeira caixa de linha do item, mesmo
  quando a fonte ou o leading deslocam o glifo. Nas quebras automáticas
  entre blocos, as margens adjacentes são truncadas: o fragmento anterior
  termina antes da margem e o seguinte começa depois dela, sem deslocar o
  topo da coluna. O espaço de bordas e padding continua preservado.
- O contêiner estabelece um contexto de formatação independente (sem
  collapsing entre a margem do contêiner e a dos filhos). Os fragmentos compartilham nó DOM, mas têm retângulos e runs
  próprios; hit testing funciona também nas colunas que transbordam.
- Transições/animações interpolam count (inteiro), width, gap, largura e cor
  da regra; trocas com `auto`/`normal` são discretas.

Limitações: spans em descendentes indiretos ainda não saem do fluxo da
coluna. Flex, tabelas, imagens substituídas e multicolunas aninhadas são
atômicos na fragmentação externa. `orphans`/`widows`, `break-before/after:
avoid` e paginação não são aplicados. Fundos com imagens,
gradientes, raios e `border-image` são resolvidos por fragmento; não há
continuidade de imagem nem tratamento completo de cantos na emenda.
O balanceamento usa a altura definida; `max-height` de um contêiner com
altura auto ainda só limita sua caixa depois de fragmentar. Há um limite
operacional de 4096 colunas por conjunto; além dele o conteúdo restante
transborda verticalmente na última coluna, preservando o texto.

Fixture: `tests/assets/layout-multicol.html` (seis variantes em três fileiras; body com
margens ocupa 760×526px, com folga na janela 800×600).

## Gradientes cônicos e polígonos

Gradientes cônicos reutilizam stops e cores dos demais gradientes, amostrando
o ângulo horário em torno do centro. Stops angulares são percentuais de uma
volta no estilo, sem depender do tamanho da imagem. Polígonos de `clip-path`
formam uma camada composta: Render resolve seus vértices na arena do frame e
Output testa a regra `nonzero` ou `evenodd` ao compor. Os pontos ficam locais
à border box, com origem separada para buffers temporários. Recortes de
ancestrais são preservados por camadas aninhadas; damage conserva os bounds
do conteúdo e compara toda a geometria do polígono.

## Raios de gradientes radiais

O estilo preserva raios explícitos em `tbox_style_gradient.radius`. Com
`AUTO`, o raster usa a extensão automática (`closest-*`/`farthest-*`); com
comprimentos/percentuais, resolve o raio horizontal pela largura e o vertical
pela altura da imagem do gradiente. Círculos usam um comprimento nos dois
eixos. As mesmas regras atendem fundos, máscaras e gradientes repetidos.
Raios zero usam a aproximação por epsilon já existente; elipses degeneradas
e a média dos repetidos ainda não seguem todas as regras CSS.

## Estilos de borda

Os estilos seguem o desenho do Firefox:
- **`dashed` com bordas nos dois vizinhos:** cada canto é um quadrado que continua em meio traço. O trecho entre os cantos é dividido num número par de segmentos iguais, o par mais próximo de (trecho + largura) / (3 × largura).
- **`dashed` sem vizinhos:** o lado é dividido num número ímpar de segmentos de até 3× a largura, com traço nas duas pontas.
- **`dotted`:** pontos redondos com espaçamento de 1× a largura.
- **Caixa arredondada:** o traço percorre a linha central com traço e intervalo de 3×. Os traços são carimbados com quadrados e os pontos com círculos.
- **Bordas 3D:** `groove`, `ridge`, `inset` e `outset` usam a própria cor e a cor × 2/3. Os lados são trapézios com emenda diagonal nos cantos, pintados em faixas de 1px.

## border-image

`border-image` e seus longhands (`-source`, `-slice`, `-width`, `-outset`,
`-repeat`) seguem CSS Backgrounds 3 §6. O estilo guarda tudo em
`tbox_style.border_image`, fora de linha (leia com `tbox_style_border_image_of`;
resolvido em `src/style/tbox_style_border_image.c`,
com `border` zerando o `border-image` como pede a spec); o Layout decodifica
o `url()` pelo cache de imagens em `tbox_layout_box.border_image`.

Render (`tbox_render_push_border_image`) corta a fonte em nove fatias pelo
`slice` (números são pixels da imagem; percentuais, do tamanho dela) e as
desenha na *border image area* — a border box crescida por `outset`
(comprimento ou múltiplo de `border-width`). `border-image-width` aceita
comprimento, percentual da área, número (múltiplo de `border-width`) ou
`auto` (o tamanho da fatia); larguras opostas que não cabem encolhem
juntas. Cantos são esticados; as bordas são escaladas para a largura e
repetidas com `stretch`/`repeat` (centrado)/`round`/`space`; o meio só com
`fill`, escalado pelos fatores das bordas de cima e da esquerda. A imagem
substitui só o desenho do `border-style` — a largura continua vindo de
`border-width`/`border-style` — e ignora `border-radius`. Se o `url()` não
carrega, a borda comum é desenhada.

Cada pedaço vira um op por ladrilho, recortado (`clip`) ao seu pedaço.
Imagens usam `source_rect` no op `IMAGE` (só aquela parte da imagem é
escalada, sem vazar pixels vizinhos) e ladrilhos alinhados a pixels
inteiros, para não deixar frestas. Gradientes não têm tamanho intrínseco:
são dispostos no tamanho da área e o op `GRADIENT` com `source_rect` leva
essa caixa (escalada de forma não uniforme) até o ladrilho, de modo que um
`radial-gradient(circle …)` continua contínuo entre as fatias. Como o
damage tracking usa os limites de cada op, o `outset` já entra na região
repintada.

## Simplificações que você pode notar

- **Oportunidades de quebra** dentro de uma palavra seguem um subconjunto
  do UAX #14, o que os navegadores usam em texto latino. A quebra pode
  acontecer depois de um hífen entre letras (`ease-|out`), depois de uma
  barra (`exemplo.com/|caminho`) e no hífen suave. Não quebra antes de
  dígito (`-5`, `1/2`) nem entre barras seguidas (`http://`). Valem também
  para o `min-content`. Não há o algoritmo completo: CJK, pontuação e
  aspas usam só espaços.
- **`text-justify`** só distribui espaço entre palavras: `inter-character`
  age como `auto`. **`line-break`** só tem efeito com `anywhere` (quebra como
  `word-break: break-all` e reduz o min-content a um caractere); `loose`,
  `normal` e `strict` só diferem em pontuação CJK.
- **`hyphenate-character: ""`** equivale a `auto` (mostra `-`), e a largura
  do caractere não entra na decisão de quebra de linha (o mesmo vale para o
  `-` padrão).
- **`clip-path`** aceita `circle()`, `ellipse()`, `inset()`, `xywh()` e
  `rect()`, referidos à border box. `rect()` recebe top/right/bottom/left
  e um `round` opcional. `xywh()`/`rect()`
  são convertidos para o mesmo recorte de `inset()`. `rect()` usa espaços,
  aceita `auto` e produz dimensão zero se as arestas se cruzarem.
  Raios de `round` preservam pixels e percentuais (incluindo eixos distintos com `/`); percentuais
  usam largura/altura da border box e os raios compartilham uma escala de
  redução para caber no retângulo. `polygon()` aceita três a 32 vértices,
  com `nonzero`/`evenodd`; sem cantos arredondados ou caixa explícita.
- **`clip`** só aceita `rect()` (com vírgulas ou espaços, lados `auto`) em
  caixas `absolute`/`fixed`; perde para `clip-path` quando os dois existem e
  não aceita `inherit`/`initial`/`unset`.
- **Posição estática** usa âncoras no fluxo e nas linhas; percentuais de
  descendentes em medidas intrínsecas e caminhos de aspect-ratio/replaced
  ainda conservam os limites de dimensionamento especializado.
- **Finalização de containing blocks**: alturas finais já são usadas por
  absolutos/fixos no fluxo de bloco comum. A integração com áreas de Grid,
  alinhamento de Flex e referenciais verticais continua parcial.
- **`box-shadow` e `text-shadow` com blur** continuam aproximados em
  degraus; o blur de `filter`, `drop-shadow()` e `backdrop-filter` é
  gaussiano (três box blurs), numa [camada](#camadas-de-composição).
- **`filter`**: `url()` é ignorado. Em `backdrop-filter`, `drop-shadow()`
  também.
- **`mask`** compõe até quatro camadas, como os fundos. `mask-mode`
  `match-source` é alfa (não há SVG `<mask>`).
- **Blur tem custo proporcional à área**: refeito a cada frame em que a
  região dele suja (uma animação dentro dele, por exemplo). Em tela cheia,
  ~0,1 s por blur num build Release.
- **`direction: rtl`** reordena o texto ([bidi](09-texto-e-fontes.md#texto-bidirecional)),
  mas não move o marcador de lista, a barra de rolagem ou o eixo cruzado de um flex em
  coluna. `text-align-last: start`/`end` usam a direção inline de cada linha,
  inclusive após herança e em plaintext.
- **`transform`** é 2D: as funções 3D são achatadas por projeção
  ortográfica, sem `perspective`; ver [Transformações](#transformações).
- **`border-image`** não tem prefixo `-webkit-`, não anima e com `repeat`
  /`space` os ladrilhos de imagem são alinhados a pixels inteiros (podem
  diferir 1px do navegador). Um pedaço que daria mais de 4096 ladrilhos
  não é desenhado.

- **Floats** são pintados depois também do *texto* dos blocos em fluxo
  (CSS os pinta antes): só se nota quando um texto cruza a área pintada
  do float, fora da sua `shape-outside`. Um float no meio do texto com
  descendentes `absolute` que escapam dele resolve-os contra a origem
  provisória (como `inline-block`). A faixa de uma linha usa a
  `line-height` do bloco, não a altura final da linha. `shape-margin` em
  `polygon()`/imagem cresce a faixa e a extensão, não a forma exata.
  `shape-outside` com gradiente é ignorado e nada disso anima.

Detalhes e o motivo de cada um: [Débito técnico](dev/debito-tecnico.md#layout).

## Recorte de overflow por eixo

O incremento de recorte independente distingue clip de hidden. Clip não
estabelece scrollport nem BFC; visible/clip permanecem não roláveis, enquanto
visible/clip pareados com um valor rolável computam para auto/hidden.
Internamente o recorte pode deixar um eixo aberto. Na display list essa
informação é explícita em clip_axis; o valor zero preserva o recorte comum
nos dois eixos. O raster limita o eixo aberto à região finita de trabalho,
inclusive em camadas e damage, sem coordenadas infinitas nem casts fora de
faixa. Hit testing usa os mesmos eixos. Overflow-clip-margin e geometria
ortogonal/3D continuam em seus complementos de família.

## Não implementado

Overflow-clip-margin e transformações 3D (perspectiva, `preserve-3d`).

## Da caixa ao desenho

`tbox_render_build_display_list` percorre as caixas na **ordem de pintura**
do CSS e emite comandos (`tbox_paint_op`):

| Op | Uso |
|---|---|
| `PATH` | Caminho vetorial preenchido ou traçado; geometria e matriz na arena do frame |
| `FILL_RECT` | Fundos, bordas, decorações de texto, destaque de `<mark>` (com raio, para cantos arredondados) |
| `TEXT_RUN` | Um trecho de texto com uma face, uma cor e seus [glifos posicionados](#texto-como-glifos-posicionados) |
| `IMAGE` | Imagens e `background-image` |
| `GRADIENT` | Gradientes lineares/radiais/cônicos (e `repeating-`) |
| `FILL_RING` | Retângulo arredondado menos outro (bordas e contornos arredondados, sombras `inset`). Um `outline` sólido numa caixa com `border-radius` circular vira um anel que acompanha os cantos (raio da borda + `outline-offset`, mais a largura por fora); com cantos elípticos ou outros estilos, segue reto |
| `WAVY_LINE` | `text-decoration-style: wavy` |
| `BACKDROP_FILTER` | `backdrop-filter`: aplica a lista de `filters` aos pixels já pintados na forma |
| `LAYER_BEGIN` / `LAYER_MASK` / `LAYER_END` | [camada de composição](#camadas-de-composição) |

Cada op carrega retângulo, cor, `clip` (recorte de overflow) e, se preciso,
`rounded_clip` (cantos arredondados, `clip-path`; o `clip: rect()` legado
de caixas `absolute`/`fixed` vira um `clip-path: inset()` equivalente na
Style) e matriz de cor (`filter` só de cor); `IMAGE`/`GRADIENT` levam
também o `background-blend-mode` da camada. `opacity` e os filtros que
espalham vão no `LAYER_BEGIN` da [camada](#camadas-de-composição).

A lista cresce num rascunho, como o [do layout](#rascunho-do-layout), junto
dos vetores de cada contexto de empilhamento, e é copiada para a arena do
frame no tamanho exato ao final. O que uma op aponta (glifos, gradientes,
estilos de decoração) vai direto para a arena do frame. Barras de rolagem,
alças de `resize` e os desenhos dos controles de formulário e popups vêm
depois, num vetor à parte que o contexto junta à lista numa cópia só, e
nenhuma quando não há nada a juntar. Cada op tem 608 bytes (ver
[Débito técnico](dev/debito-tecnico.md#tabelas-grandes)).

### Texto como glifos posicionados

Um `TEXT_RUN` carrega, além de `text`/`face`/`letter_spacing`, o vetor
`glyphs`/`glyph_count` (`tbox_glyph`, em `<tbox/font.h>`): para cada glifo,
o índice na fonte (`id`), a posição `x`/`y` relativa a `rect.x` e à linha
de base, o `advance` (avanço + `letter-spacing`) e o `cluster` — offset em
bytes, em `text`, do caractere que o originou. Os glifos vivem na arena do
frame, como o resto da display list.

```mermaid
flowchart LR
    W[palavras medidas<br/>tbox_text_measurer] --> R[run da linha<br/>tbox_layout_text_run.glyphs]
    R --> O[TEXT_RUN.glyphs]
    O --> P[raster: só pinta<br/>id em x, y]
```

- **Quem posiciona é o layout.** `tbox_layout_build_line_runs` gera os
  glifos de cada palavra na posição em que a própria linha a colocou, com o
  mesmo shaper que mediu a palavra (`tbox_font_shape`, sobre
  `tbox_text_measurer`). Por isso o desenho coincide com o que o layout
  mediu, inclusive nos espaços.
- **O raster não decodifica UTF-8 nem calcula kerning.** Para cada glifo,
  rasteriza o `id` (`tbox_font_rasterize_glyph_id`) em
  `rect.x + x`, `linha de base + y`. Um `TEXT_RUN` sem glifos (montado à
  mão por uma aplicação ou por um teste) é moldado na hora pelo mesmo
  shaper — mesma regra, só fora da arena.
- **`word-spacing` e `text-align: justify`** viram deslocamento dos glifos;
  uma linha não é mais partida em um `TEXT_RUN` por palavra.
- **Reticências** cortam o vetor de glifos (e `text`, pelo `cluster`), e a
  marca (`…` ou a string de `text-overflow`) vem logo depois do último glifo
  mantido, sem vão até a borda; marcas de `text-emphasis` ficam centradas em cada glifo.
- **Damage tracking:** o hash do op inclui `id` e `x` de cada glifo, então
  mudar só o espaçamento de uma linha justificada repinta a linha.

Edição de texto (cursor, seleção, clique em `<input>`/`<textarea>`)
continua no `tbox_text_measurer` sobre o valor do campo, que não é o texto
pintado (máscara de senha, linhas do textarea); como medidor e shaper são o
mesmo código, os dois não divergem. O shaping (HarfBuzz, quando presente)
mora só no shaper; fallback de fonte entraria no mesmo lugar. Linhas com
texto bidirecional são reordenadas antes, no layout
(`src/layout/tbox_layout_bidi.c`): cada trecho de mesmo nível é moldado
com a direção do nível, e um run junta trechos vizinhos na tela, com os
glifos na ordem visual e `text` na lógica — ver
[Texto e fontes](09-texto-e-fontes.md#shaping-do-texto-aos-glifos).

### Ordem de pintura

```mermaid
flowchart LR
    A[fundo e borda<br/>do contexto] --> B[filhos com<br/>z-index negativo]
    B --> C[conteúdo em fluxo<br/>ordem da árvore]
    C --> D[posicionados com<br/>z-index auto/0]
    D --> E[z-index positivo<br/>em ordem crescente]
```

Criam contexto de empilhamento: a raiz, caixas posicionadas com `z-index`
e caixas com camada de composição (`opacity` < 1, `filter`,
`mix-blend-mode`, `mask`, `box-reflect`, `isolation: isolate`, `clip-path: polygon(...)`), com `backdrop-filter`
ou com uma transformação (inclusive só translação). Dentro de um contexto, empate é resolvido pela
ordem da árvore. O hit-test usa a mesma ordem
([Eventos](06-eventos-e-interatividade.md#hit-test)).

Num fundo, a ordem é: `backdrop-filter` → cor → camadas de
imagem/gradiente (da última para a primeira, posicionadas na área de
`background-origin`, recortadas por `background-clip`, misturadas pelo
`background-blend-mode`) → sombras `inset` → borda.

### Culling

Dentro de um contêiner com `overflow` diferente de `visible`, todo op da
subárvore carrega o clip do contêiner, então o que fica inteiramente fora
dele não pinta nada. O Render não emite esses ops: um filho em fluxo cuja
pintura não alcança o clip é pulado com toda a subárvore. Com isso, uma
lista longa ou uma tabela de milhares de linhas num contêiner rolável gera
uma display list do tamanho do que está visível.

- **Decisão por limite conservador.** Primeiro o `border_box` do filho:
  se toca o clip (encostar na borda conta), a subárvore é pintada. Se não,
  o limite da subárvore é a união dos `border_box`, das sombras de caixa,
  do `outline` (largura + `outline-offset`), de cada run de texto com uma
  folga de uma altura de linha (glifos, decorações, ênfase), mais
  `text-shadow`, `-webkit-text-stroke` e o padding, a borda e as sombras de
  um elemento inline, das regras de coluna e das bordas de tabela. Os
  descendentes posicionados entram no limite, embora o contexto de
  empilhamento os pinte à parte.
- **O que não se limita não é cortado.** Transformação, `filter`, máscara,
  `box-reflect`, `border-image` (o `outset` estende a borda) e SVG fazem a
  subárvore ser sempre pintada.
- **Bordas colapsadas** (`border-collapse`) são pintadas pela própria
  tabela; cada aresta fora do clip é descartada.
- **Só há culling sob um clip de `overflow`.** O viewport não é usado: a
  página não rola fora dos contêineres, e
  `tbox_render_build_display_list` sem viewport continua emitindo tudo.
  Posicionados que o contexto de empilhamento pinta (`z-index`, floats)
  também não passam pelo culling.

O resultado em pixels é idêntico ao da lista completa (conferido nas
fixtures e num documento de casos de borda rolado quadro a quadro, ver
[Histórico](dev/historico.md)); `tests/render/test_composition.c` cobre
linhas cortadas, a que encosta no clip, uma sombra e um filho relativo que
alcançam o clip vindos de baixo e as bordas colapsadas.

### Rasterização

O Output rasteriza a display list em software num buffer XRGB8888
(`uint32_t` por pixel, sempre opaco), com antialiasing de glifos e cantos.
Não há GPU. A repintura de um frame pode ser parcial; ver
[Atualização da tela](05-atualizacao-da-tela.md).

### Camadas de composição

A `opacity` usada aqui já foi calculada em Style, inclusive para expressões
como `calc(pow(.5, 2))`; o resultado é limitado a 0–1 antes de gerar a camada.

Alguns efeitos só existem sobre o elemento **inteiro**, já pintado: o blur
espalha pixels vizinhos, a sombra de `drop-shadow()` segue a forma alfa do
conteúdo, `opacity` funde o grupo antes de deixá-lo transparente,
`mix-blend-mode` e `mask-image` combinam o grupo com o fundo.
`clip-path: polygon(...)` também usa uma camada para recortar o conjunto,
com interseção correta de polígonos aninhados. Para eles o
Render embrulha os ops do elemento (sombras, fundo, borda, texto, filhos e
os posicionados do seu contexto) entre dois marcadores:

```
LAYER_BEGIN (efeitos, recorte de composição)
  ...ops do elemento e da subárvore...
  [LAYER_MASK  ...ops da camada inferior da máscara...
   LAYER_MASK  ...ops da próxima camada...]
LAYER_END
```

No `LAYER_BEGIN`, o Output aloca um buffer transparente (RGBA
pré-multiplicado, o mesmo `uint32_t`, com o alfa no byte de cima) do
tamanho dos ops contidos mais o alcance dos efeitos, e desenha neles com
um deslocamento inteiro, então cada op sai igual ao que sairia na tela. Em cada
`LAYER_MASK`, os ops seguintes vão para um segundo buffer; as coberturas são
combinadas conforme `mask-composite`. No
`LAYER_END`, aplica na ordem do CSS: filtros (`filter`, na ordem das
funções: matriz de cor, `blur()`, `drop-shadow()`), máscara, `opacity` e,
na composição com o buffer de baixo, o `mix-blend-mode` e o recorte
(`clip-path` e o overflow dos ancestrais). Camadas aninham; a tela é a
camada de baixo de todas, sempre opaca.

Quem ganha camada (`tbox_style_needs_layer`): `opacity` < 1, `filter` com
`blur()` ou `drop-shadow()`, `mix-blend-mode` diferente de `normal`,
`mask-image`, `box-reflect` e `isolation: isolate`. Um `filter` só de funções de cor
continua aplicado op a op, sem buffer. Todo elemento com camada é um
contexto de empilhamento, para que a subárvore inteira caia entre os
marcadores. O fundo de um elemento com `background-blend-mode` também vai
para uma camada própria, só dele (o grupo isolado do CSS).

`backdrop-filter` não precisa de camada: o op `BACKDROP_FILTER` aplica a
mesma lista de filtros aos pixels já pintados do buffer atual — a tela ou
a camada do ancestral mais próximo, que é a raiz de backdrop do CSS.

**Repintura parcial.** O damage tracker dá ao `LAYER_BEGIN` o retângulo de
tudo o que a camada pode tocar, e infla os ops de dentro pelo alcance dos
efeitos que espalham (blur, sombra): mudar um op dentro de um blur suja
também a vizinhança. Ao repintar uma região, a camada é refeita sobre a
região inflada pelo alcance e composta só dentro da região. Um
`backdrop-filter` com blur lê pixels fora do próprio retângulo: se a região
suja o toca, ela cresce até cobrir tudo o que ele lê.

### Máscaras em várias camadas

`mask` e `mask-image` aceitam até quatro imagens/gradientes, em ordem da
frente para trás. As listas `mask-size`, `mask-position`, `mask-repeat`,
`mask-mode`, `mask-origin`, `mask-clip` e `mask-composite` repetem seus valores
para cobrir a lista de imagens. Cada camada tem origem e recorte próprios:
`border-box` (inicial), `padding-box` ou `content-box`; `mask-clip: no-clip`
usa a área de pintura do viewport. Os aliases `-webkit-mask-*` participam
da mesma precedência da cascata.

O Render emite um `LAYER_MASK` por camada, da última para a primeira.
O Output pinta cada fonte num buffer transparente, converte alfa ou luminância
em cobertura e combina com o resultado das camadas abaixo. Para cobertura
fonte S e destino D, `add` usa S + D(1−S), `subtract` usa S(1−D),
`intersect` usa SD e `exclude` usa S(1−D) + D(1−S). A última camada
não tem destino: seu operador é ignorado. Os operadores legados
`-webkit-mask-composite: source-over | source-out | source-in | xor`
correspondem, nessa ordem, aos quatro operadores. Uma imagem ausente/falha
é transparente; ela mantém sua posição na lista. Só após compor as máscaras
o Output multiplica os pixels do elemento pela cobertura final.

### Reflexos e decoração de fragmentos inline

`box-reflect` e `-webkit-box-reflect` aceitam `none` ou uma direção
`above | below | left | right`, deslocamento opcional (inclusive negativo
ou percentual do eixo refletido) e uma imagem/gradiente opcional. O Render duplica
os ops já pintados do elemento e de seus filhos dentro de um grupo
espelhado, com máscara independente para o gradiente. O reflexo participa
dos recortes dos ancestrais e da transformação do elemento. Não altera
as medidas, a área rolável ou o hit-test. Os bounds transformados do grupo
ampliam o damage, inclusive quando só muda o conteúdo refletido.
A máscara opcional do reflexo aceita imagens locais e gradientes; a sintaxe
de máscara com recortes de border-image nesse argumento não é implementada.

`box-decoration-break: slice | clone` (também com `-webkit-`) é discreto e
não herdável. No contexto inline, padding e bordas horizontais entram na
medição da linha. Com `clone`, cada fragmento recebe os dois extremos,
raios, fundo e sombras próprios; com `slice`, apenas o primeiro/último
fragmento recebe a borda e o padding do respectivo extremo. Padding vertical
não aumenta a altura da linha. A pintura reutiliza caixas de decoração
sem texto, mantendo as mesmas rotinas de fundo, borda e sombra dos blocos.
A fragmentação aqui é por estilo de run; decorações de ancestrais inline
atravessando descendentes com outro estilo ainda não formam um único
fragmento. O fundo de `slice` reinicia em cada fragmento. Multicolunas e
fragmentação de página não participam deste caminho.

A reserva horizontal dos fragmentos é compartilhada pela quebra de linha,
pela justificação e pelos caminhos de pintura LTR/bidi. Com floats, o teste
de encaixe usa `left`/`width` da faixa disponível, incluindo padding e borda:
a primeira palavra decorada desce quando não cabe ao lado do float. Palavras
que representam floats não abrem nem fecham a decoração do texto. Padding
percentual continua relativo à largura do bloco, não à faixa estreitada.
Nas linhas bidi, os trechos são reordenados antes de reservar os extremos de
cada fragmento visual; o shaping e os clusters lógicos permanecem os mesmos.
Em `slice`, a direção RTL troca o extremo físico inicial/final da decoração.


O fixture `effects-masks-and-reflection.html` mostra os quatro operadores, `slice`/`clone` e um
reflexo com gradiente. `@supports` reconhece as propriedades e os aliases,
validando os valores novos de composição. Declarações inválidas são descartadas
antes da cascata, preservando uma declaração válida anterior da mesma
propriedade. As estruturas públicas `tbox_style`, `tbox_layout_box`,
`tbox_layout_text_run` e `tbox_paint_op` ganharam campos; consumidores
binários devem ser recompilados. Não há nova dependência nem estado global.

### Transformações

`transform`, `translate`, `rotate`, `scale`, as propriedades `offset-*`
e `transform-origin` viram uma matriz afim 2D por elemento
(`tbox_style_transform_matrix`), composta na ordem do CSS Transforms 2:
origem, `translate`, `rotate`, `scale`, **offset**, as funções de `transform`
na ordem escrita, menos a origem. Percentuais de translação e da origem
são da border box. A função recebe o termo `offset` já resolvido pelo layout
relativo a `transform-origin`; `NULL` usa identidade.

**Motion Path 1** ([especificação](https://www.w3.org/TR/motion-1/)):

- `offset-path`: `none`, `path("...")`, `ray()`, `circle()`, `ellipse()`,
  `inset()`, `polygon()`, `rect()` e `xywh()`. As formas usam o mesmo
  parser de `clip-path`. `path()` aceita `M/L/H/V/C/S/Q/T/A/Z`, absolutos
  e relativos, argumentos repetidos, subcaminhos e fill-rule opcional;
  arcos SVG são convertidos em curvas cúbicas.
- `ray(<angle> [closest-side|closest-corner|farthest-side|farthest-corner|sides]
  [contain] [at <position>])`: ângulo de rumo (0deg para cima, positivo
  horário), tamanho padrão `closest-side`. `contain` reduz o comprimento
  pela metade da maior dimensão da border box e limita a distância ao
  segmento; sem ele, a distância pode ultrapassar os extremos do raio.
- `<coord-box>` opcional antes/depois da função: `border-box` (padrão),
  `padding-box`, `content-box`, `margin-box`; `fill-box` equivale a
  `content-box`, `stroke-box`/`view-box` a `border-box` em caixas CSS.
  A referência é a caixa do bloco de contenção, incluindo o ancestral
  posicionado dos `absolute` e o viewport ou ancestral transformado dos
  `fixed`. Uma caixa sem função segue seu contorno arredondado.
- `offset-distance`: comprimento ou percentual do comprimento do caminho,
  inclusive `calc()`. Caminhos abertos limitam aos extremos; fechados
  aplicam módulo não negativo. Movimentos entre subcaminhos SVG não
  acrescentam comprimento. `offset-position: normal` usa o centro padrão
  das formas e raios; `auto` fornece o topo esquerdo do próprio elemento;
  `<position>` fornece um ponto do bloco de contenção. Uma posição explícita
  na forma/raio prevalece. `path()` já define suas coordenadas.
- `offset-anchor: auto` usa `transform-origin`; `<position>` resolve sobre
  a border box do elemento. `offset-rotate` aceita `auto`, `reverse`,
  ângulo e combinações: `auto` segue a tangente, `reverse` soma 180deg.
  O shorthand `offset` recebe posição, caminho, distância/rotação e
  `/ anchor`; reinicia as longhands omitidas e respeita a cascata.
- O layout constrói uma tabela de segmentos e comprimentos acumulados
  por elemento na arena do frame, com subdivisão de curvas a tolerância
  fixa de 0,125px. Derivadas nas pontas preservam a tangente das curvas.
  A mesma tabela determina ponto e direção. A matriz resultante usa a
  composição, o damage tracking e o hit test das outras transformações;
  o caminho não altera o fluxo normal.
- `offset-distance` anima/interpola px + percentual, inclusive entre
  unidades diferentes; `offset-rotate` interpola ângulos quando ambas as
  pontas têm o mesmo modo auto/fixo (`reverse` é auto + 180deg).
  Posições explícitas de `offset-anchor`/`offset-position` também interpolam;
  trocas entre posições e palavras-chave são discretas.

Limites do Motion Path: sem `url()`/referências SVG; `@supports` rejeita
esses valores e os inválidos, e reconhece `ray()`. Dados SVG copiados no
estilo têm até 4095 bytes após escapes CSS; polígonos têm até 32 vértices,
como em `clip-path`. A tabela tem até 16384 segmentos e a subdivisão até
16 níveis; esgotar esses limites descarta o termo offset daquele frame.
Não há interpolação de `offset-path`; distâncias e posições com limites percentuais
não resolvidos (`min()`/`max()`/`clamp()`) permanecem discretas. Fixture:
`tests/assets/effects-motion-path.html` (curva em 0/50/100%, círculo, raio e âncoras).

- **Funções 2D**: `translate`/`translateX`/`translateY`, `rotate`/`rotateZ`,
  `scale`/`scaleX`/`scaleY` (números ou percentuais), `skew`/`skewX`/
  `skewY` e `matrix()`. Cada uma ocupa uma posição da lista (até oito; mais
  que isso invalida o valor), guardada como a primitiva do CSS
  (`translateX` é um `translate`), o que permite interpolar função a
  função ([HTML e CSS](07-html-e-css.md#transições-e-animações)).
- **Funções 3D** (`rotateX/Y`, `rotate3d`, `matrix3d`, `translateZ`,
  `translate3d`, `scaleZ`, `scale3d`, `perspective`): uma sequência delas é
  multiplicada como matrizes 4x4 e guardada como uma `matrix()` com a parte
  2D afim do produto — a projeção ortográfica do 3D. `rotateX(60deg)` só
  achata a altura pela metade, como num navegador sem `perspective`;
  `perspective()` não tem efeito (mexe só no `w`, que a projeção
  descarta). A propriedade `rotate` com eixo (`x 45deg`, `1 1 0 30deg`) é
  achatada do mesmo jeito.
- **Layout não vê a transformação**: a caixa ocupa o lugar de antes. Uma
  translação pura (o caso comum) só desloca a caixa e a subárvore depois do
  layout, sem camada. Qualquer outra matriz fica na caixa
  (`tbox_layout_box.has_transform`/`transform`), relativa às coordenadas
  não transformadas dela; rolagem e `sticky` que movem a caixa depois
  corrigem a matriz junto.
- **Pintura**: a caixa transformada embrulha seus ops num `LAYER_BEGIN`
  com `has_transform`, fora da camada de efeitos (se houver): a subárvore é
  rasterizada sem transformação num buffer do tamanho do que a região
  pedida precisa dela, e a composição percorre os pixels de destino pela
  inversa da matriz, com amostragem bilinear (bordas suavizadas contra o
  transparente). O recorte dos ancestrais fica no `LAYER_BEGIN`, nas
  coordenadas de fora; os ops de dentro não o carregam. O
  `mix-blend-mode` da caixa passa para a camada da transformação, que é a
  que compõe com o fundo.
- **Repintura parcial**: dentro de uma camada transformada os ops são
  medidos sem os limites da tela e o retângulo sujo é o bounding box deles
  mapeado por todas as transformações acima; mudar a matriz repinta o
  conteúdo velho e o novo.
- **Hit test**: o ponteiro é levado às coordenadas não transformadas de
  cada caixa pela inversa das matrizes da raiz até ela
  (`tbox_context_box_point`), para a border box, o recorte de overflow e
  `clip-path: polygon()`. Uma matriz singular (`scale(0)`) não é atingida.
- **Contexto e bloco de contenção**: qualquer transformação cria contexto
  de empilhamento e é o bloco de contenção dos descendentes `absolute` e
  `fixed`, como no CSS.

Limitações: os controles que leem a posição do ponteiro dentro da caixa
(cursor de texto, slider, barra de rolagem, popups de `<select>`) ainda
usam coordenadas de tela, então ficam desalinhados num controle rodado ou
escalado; um `backdrop-filter` dentro de uma caixa transformada lê só a
própria camada (transparente), não o fundo da página.

## CSS Grid (nível 1)

O contexto de Grid fica em `src/layout/tbox_layout_grid.c`, separado de flex.
Usa medição intrínseca e construção de caixas com dimensões forçadas, sem
estado global. O estilo guarda listas de trilhas e áreas validadas em buffers
próprios: não depende da vida das declarações da cascata nem exige destrutor
na API de resolução avulsa. O layout expande as repetições contra o tamanho
disponível, posiciona os itens e dimensiona colunas antes de medir as linhas.
As limitações e os limites de trabalho estão descritos abaixo junto do
comportamento implementado.

### Trilhas e posicionamento

- `display: grid` cria um bloco; `inline-grid` participa como caixa atômica,
  com largura intrínseca. Filhos de elemento viram itens; sequências de texto
  não vazio viram itens anônimos. Espaço em branco, `display: none` e filhos
  absolutos/fixos não ocupam células. `order` altera posicionamento e pintura.
- `grid-template-columns`/`grid-template-rows`: comprimentos nas unidades já
  aceitas, percentuais, `fr`, `auto`, `min-content`, `max-content`, `minmax()`,
  `fit-content()`, `repeat(n, …)`, `repeat(auto-fill, …)` e
  `repeat(auto-fit, …)`. A repetição automática exige trilhas com tamanho
  fixo mínimo ou máximo; `auto-fit` colapsa trilhas vazias e seus gutters.
  Nomes de linha entre colchetes admitem múltiplos nomes e ocorrências.
- `grid-template-areas` exige linhas com igual número de células e áreas
  retangulares; `.` representa células vazias. Áreas geram os nomes de linha
  `nome-start`/`nome-end`; pares desses nomes também permitem posicionar pela
  área implícita. Os nomes distinguem maiúsculas de minúsculas.
- `grid-template` aceita `rows / columns` e linhas de áreas entre aspas, com
  tamanho opcional e nomes de linha. `grid` aceita essas formas e
  `auto-flow [dense] [sizes] / columns` ou `rows / auto-flow [dense] [sizes]`;
  redefine também as propriedades implícitas. A prioridade contra longhands
  respeita a cascata, inclusive `!important` e palavras-chave globais.
- `grid-area`, `grid-row`, `grid-column` e seus `-start`/`-end` aceitam
  inteiros positivos/negativos, nomes, ocorrências nomeadas e `span` numérico
  ou nomeado. Índices negativos contam a partir do fim da grade explícita;
  trilhas implícitas podem surgir antes dela.
- `grid-auto-rows`/`grid-auto-columns` aceitam padrões de tamanhos.
  `grid-auto-flow: row|column` percorre linhas ou colunas; `dense` volta ao
  início para preencher lacunas. Itens totalmente posicionados podem se
  sobrepor. `gap`, `row-gap` e `column-gap` usam os mesmos campos de flex,
  mas percentuais referem-se ao eixo correspondente; gaps cíclicos não
  aumentam a dimensão intrínseca, podendo produzir overflow após resolvidos.

### Dimensionamento, alinhamento e pintura

O dimensionamento segue as etapas do [CSS Grid 1 §11](https://www.w3.org/TR/css-grid-1/#algo-track-sizing):
inicialização de mínimos/limites, contribuições intrínsecas em ordem de span,
maximização, cálculo da unidade `fr` com congelamento de mínimos maiores e
stretch de trilhas `auto`. Colunas são resolvidas antes da medição das alturas;
linhas percentuais são resolvidas após obter a altura intrínseca quando ela
não era definida. `min-height`/`max-height` limitam a caixa do container;
conteúdo excedente permanece contabilizado no overflow.

`justify-items`/`justify-self` controlam o eixo horizontal e
`align-items`/`align-self` o vertical, com `normal`, `auto` (self), `start`,
`end`, `center`, `stretch` e sinônimos `flex-*`/`self-*`. `normal` faz stretch,
exceto em itens substituídos ou com proporção. Margens automáticas absorvem
espaço antes do alinhamento. A primeira baseline é compartilhada entre itens
na mesma linha. `justify-content`/`align-content` distribuem as trilhas com
`start`, `end`, `center`, `space-between`, `space-around`, `space-evenly` e
stretch de trilhas `auto`; `place-content`, `place-items` e `place-self`
resolvem os dois eixos. `direction: rtl` espelha colunas e alinhamento lógico.

Itens com `z-index` explícito criam contextos de empilhamento mesmo com
`position: static`. Filhos absolutos de um grid posicionado podem usar sua
área como containing block, sem alterar a ocupação nem os tamanhos das
trilhas. Um filho fixo continua relativo à janela. `@supports` reconhece
as propriedades novas e os valores `display: grid`/`inline-grid`.

### Limitações (status X*)

- Distribuir contribuições de itens com span, sobretudo sobre trilhas
  flexíveis, usa uma aproximação de partes iguais; não implementa todas as
  redistribuições e iterações de dependências cruzadas do §11. Itens com
  proporção e tamanhos intrínsecos complexos podem diferir de um navegador.
- A grade de trabalho tem até 128 trilhas por eixo, 256 entradas de nomes
  de linha e 64 áreas. Posições implícitas extremas são limitadas à grade;
  declarações que excedem os limites de parsing são ignoradas. Listas
  explícitas/áreas têm até 1023 bytes; padrões implícitos, 255; nomes, 63.
  Nomes com escapes CSS não são aceitos.
- `auto-fill`/`auto-fit` sem tamanho disponível definido usam uma repetição;
  não procuram uma contagem derivada somente de `min-height`/`max-height`.
- `last baseline` usa a primeira baseline; baseline no eixo horizontal age
  como start. Não há `legacy`, `left`/`right` em `justify-items`/`justify-self`,
  modificadores `safe`/`unsafe`, fragmentação nem subgrid.
- Absolutos usam a área quando ela cabe nas trilhas existentes e o grid é
  seu containing block posicionado. Uma única linha definida seleciona uma
  trilha; não há resolução completa das bordas `auto` da área absoluta.
- Listas de trilhas não interpolam em transições/animações; mudam
  discretamente, como outras propriedades sem interpolador registrado.

Testes de comportamento: `tests/style/test_grid_style.c` e
`tests/layout/test_grid.c`, executados nos grupos `style` e `layout`.
`layout-grid-tracks.html` e `layout-grid-areas-and-alignment.html` mostram trilhas, repetições, spans, áreas, fluxo e
alinhamento em 800×600.

## Capitulares e pontuação pendurada

O estilo de `::first-letter` vive na arena da tabela de estilos; o DOM não
é modificado. O layout separa a primeira unidade tipográfica, incluindo
pontuação precedente e marcas combinantes, antes de quebrar as linhas.
Capitulares `initial-letter` usam cap-height da fonte e o gerenciador de
floats do BFC para reservar a faixa de linhas afundadas, sem aumentar a
altura das linhas do texto. O valor no bloco seleciona sua primeira letra;
num inline inicial pode selecionar um trecho explícito.

Sem `initial-letter`, o `::first-letter` flutuante mantém a caixa de
`line-height` declarada para posicionamento, fundo e margens, no topo da
primeira linha. A tinta dos glifos, incluindo pontuação e marcas moldadas,
é alinhada a esse topo e determina a faixa de exclusão do texto: um A de
48px pode fazer duas linhas de 20px desviarem, sem reservar uma terceira
linha vazia. Floats comuns continuam usando sua margin box. Sem `float`,
a caixa da primeira letra participa da baseline e da altura da linha,
com `line-height` próprio e altura mínima de um em; a altura herdada do
parágrafo não reduz essa caixa abaixo do tamanho da fonte.

`hanging-punctuation` desconta os avanços pendurados ao decidir quebras e
justificação; os glifos continuam desenhados fora da largura de conteúdo.
`allow-end` só desconta ponto/vírgula quando necessário para caber, enquanto
`force-end` desconta também quando caberia sem pendurar.

No fixture `text-initial-letter.html`, o bloco (d) reserva padding à esquerda para a aspa ficar
inteira entre a borda e o início da linha; o bloco (e) tem uma borda de
referência à direita e três linhas terminadas em ponto/vírgula pendurados.
