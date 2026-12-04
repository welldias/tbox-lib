# 14. Limitações e roadmap

> - **Escopo:** o que o tbox ainda não faz e para onde ele vai. Leia antes de decidir adotá-lo.
> - **Código relacionado:** —
> - **Veja também:** [Introdução](00-introducao.md), [Débito técnico](dev/debito-tecnico.md), [CSS suportado](referencia/css-suportado.md), [HTML suportado](referencia/html-suportado.md)

## Estado do projeto

O tbox é **experimental** (versão 0.1.0). O pipeline de renderização e a
interação básica funcionam e são testados, mas a biblioteca ainda não é
adequada para uma aplicação desktop completa em produção. A API pública
ainda muda.

## Limitações que mais pesam numa decisão

| Área | Limitação |
|---|---|
| Plataforma | Só Linux com Wayland tem janela. Sem X11, Windows, macOS ou Android. |
| Scripts | Sem JavaScript; toda a lógica é em C. |
| Acessibilidade | Sem árvore de acessibilidade (leitores de tela não enxergam a UI). |
| Texto | Shaping completo só com HarfBuzz (opcional) e por palavra; fallback por cluster/glifo entregue no núcleo, bidi e tipografia ainda parciais, sem IME. |
| Layout | Floats, Grid, multicolunas e escrita vertical parciais; rolagem horizontal de containers entregue no núcleo, com limites de transforms e escrita vertical documentados. |
| CSS | Transformações 2D; funções 3D achatadas, sem perspectiva. Máscaras limitadas a quatro camadas. `@import` só de arquivos locais. |
| Eventos | Elementos inline (`<a>`, `<span>`) não são alvo próprio de clique/hover; use `inline-block`. |
| Formulários | Sem `<select multiple>` ou arquivo múltiplo. |
| Recursos | Sem rede: imagens, fontes e CSS vêm de arquivos locais ou strings. |
| Desempenho | Estilo e layout são recalculados por inteiro a cada frame sujo; só a pintura é parcial. |
| Concorrência | Uma thread de UI; outras threads só entregam trabalho por `tbox_app_post`. |
| Integração | CMake: `add_subdirectory`/`FetchContent` e `find_package` (alvo `tbox::tbox`). Sem arquivo `pkg-config`. |
| HTML | Recuperação de tabelas/formatação e modos de documento/contexto; tokenizer e namespaces completos ainda pendentes. No modo legado, um único elemento de topo é desenhado. |

Simplificações de layout mais finas estão em
[Layout e pintura](08-layout-e-pintura.md#simplificações-que-você-pode-notar).

## Roadmap

SVG inline básico está implementado (formas, símbolos locais e cores sólidas).
SVG externo e recursos vetoriais avançados ficam para uma etapa futura.
Por solicitação do mantenedor, `audio`, `video`, `object`, `embed` e `track`
ficam fora da implementação funcional: devem mostrar uma caixa com a mensagem
em inglês `"<tag> is not supported yet."`, sem carregar recursos ou executar
seus filhos. Os placeholders não contam como suporte HTML a esses elementos.

### Execução sequencial de HTML e CSS (2026-12-03)

Referências: HTML Living Standard consultado em 2026-12-03 e
[CSS Snapshot 2026](https://www.w3.org/TR/css-2026/). Recursos em rascunho
devem ter status separado. `X` no inventário existente não certifica todos
os atributos, valores ou combinações; `X*` continua significando parcial.
Cada pacote só avança depois de testes, atualização das referências e
`ctest --test-dir build --output-on-failure` passando.

| Ordem | Pacote | Estado |
|---|---|---|
| 1 | Reconciliar inventário e roadmap; placeholders dos cinco elementos adiados | Concluído: build e 28 grupos CTest passam |
| 2 | Parser HTML: fechamentos opcionais, RCDATA, entidades e recuperação da árvore | Núcleo entregue, incluindo script/noscript e classificação quirks; conformidade integral permanece parcial |
| 3 | Seletores funcionais, especificidade, nesting e cascata entre folhas | Núcleo entregue, incluindo scope aninhado e ordem condicional das camadas; limites gerais documentados |
| 4 | Valores CSS, unidades, funções e consistência de `@supports` | Núcleo entregue: rollback, matemática angular, viewport lógico, validação compartilhada e variáveis por tokens; complementos por família no catálogo |
| 5 | Layout fundamental: inline/bloco, margens, posicionamento, tabelas e rolagem | Núcleo entregue; complementos de texto/layout avançado/pintura seguem nas famílias 6/8/9 e nos perfis 13 |
| 6 | Texto: grafemas, fallback por glifo, bidi, vertical, fontes e ruby | Em execução: grafemas/contexto, fallback e edição bidi horizontal entregues; seguem reticências bidi, shaping/contexto e complementos tipográficos/fontes |
| 7 | Controles: dialog, datalist, select múltiplo, validação e selectedcontent | Pendente |
| 8 | Grid, Flexbox, multicolunas, contenção e container queries | Pendente |
| 9 | Pintura, SVG, máscaras e composição 3D | Pendente |
| 10 | Animações, pseudo-elementos e timelines | Pendente |
| 11 | Canvas e carregamento de recursos; mídia permanece adiada | Pendente |
| 12 | Iframe, templates, Shadow DOM, slot e elementos personalizados | Pendente |
| 13 | Perfis restantes de CSS e integração de scripts | Pendente |

Progresso do pacote 6: além de grafemas Unicode 18.0 e fallback por cluster,
input/textarea usam mapas visuais com afinidade, seleção descontínua e
navegação física horizontal/vertical. Select/popup reordenam rótulos, com
ícone e recorte no lado correto. Plaintext separa direção inline de níveis
UBA e conserva o alinhamento anterior em linhas neutras. Text-align-last
start/end conserva semântica lógica em herança e plaintext. Reticências bidi,
shaping entre estilos, UAX #14, escrita vertical, fontes avançadas e ruby
continuam pendentes; o pacote não é declarado concluído.

Progresso do pacote 4: rollback por origem/camada e projeção de
shorthands/all/aliases/var, tipos angulares, unidades vi/vb da raiz e validação
compartilhada entregues. Variáveis preservam tokens e detectam ciclos.
28 grupos CTest passam também em ASan/UBSan; cppcheck dirigido passou.
O [catálogo de valores](referencia/funcoes-css-pendentes.md) explicita os
complementos dependentes das próximas famílias; eles continuam pendentes,
sem contar aceitação sintática como implementação funcional.

Progresso do pacote 5: linhas vazias/colapsadas e br entre blocos corrigidos;
espaços entre nós conservam a medida do estilo de origem, inclusive em
wrapping e max-content. Collapsing inclui pares negativos, pai/filho e
blocos vazios, respeitando barreiras, clearance e ancoragem externa.
Equações de eixos distribuem margens auto/RTL e resolvem bottom intrínseco.
O fluxo comum finaliza dependências com a altura real do containing block;
âncoras estáticas acompanham blocos e linhas, incluindo alinhamento e bidi.
Shrink-to-fit considera a distância da âncora; margens horizontais comuns
e overconstraint relativo usam a direção do pai. Linhas incluem o strut
do bloco e extents de vertical-align, mantendo vazios fora do fluxo com
altura zero.
Blocos dentro de inline dividem os ancestrais em trechos de fluxo, incluindo
p/button/pre, com identidade original preservada para controles e eventos.
Tabelas reposicionam caption/células pela largura final e recebem defaults
UA de alinhamento/box-sizing. Tabelas simples e com seções compartilham a
grade e respeitam min-width após encolhimento auto. Height amplia linhas e
rowspans; captions ficam fora da caixa pintada, com mínimo intrínseco, múltiplas
legendas e ordem visual de thead/tfoot sem alterar o DOM.
Rolagem horizontal tem deltas, barras, arrasto/clique, foco e limites RTL;
snap/overscroll escolhem o eixo físico
e preservam alinhamento block/inline. Snap admite áreas grandes e subáreas,
filtra o outro eixo e preserva a identidade do alvo após layout. Conflitos
de alvos simultâneos e os limites de transform/vertical permanecem.
Clip distingue-se de hidden: não cria BFC/scrollport nem rola; recortes
visible/clip preservam o eixo aberto até pintura, damage e hit testing.
Os fixtures dirigidos de
fluxo, margens, altura final e âncoras inline passam no comparador; o fixture
geral de posicionamento continua com uma diferença de texto/altura de linha.
O núcleo de fluxo, margens, posicionamento, tabelas e rolagem está entregue.
Colunas/spans/grupos respeitam RTL sem reordenar o DOM. A distribuição
detalhada e fragmentação de tabelas, conflitos de snap, métricas de ancestrais
inline e integrações especializadas de Grid/Flex/vertical continuam nas
famílias correspondentes e nos perfis finais. Nenhuma dessas pendências
conta como entregue.

Progresso do pacote 2: fechamentos opcionais, grupos implícitos de tabela,
RCDATA, normalização de entrada, entidades, foster parenting e adoção.
`tbox_html_parse_document`, `tbox_html_parse_fragment` e a opção de contexto
`html_document_mode` separam os modos sem quebrar fragmentos existentes.
Estados de script e noscript no head estão implementados. DOCTYPE completo
classifica no-quirks/limited-quirks/quirks e controla a recuperação de p/table;
Id/classe em quirks já têm a comparação ASCII da etapa 3; as peculiaridades
de layout desses modos ficam na etapa 5. A altura border-box de td/th em
quirks já está implementada, assim como ausência do strut em quirks/limited-quirks
e preenchimento horizontal de html/body em quirks. Height percentual atravessa
ancestrais auto no referencial horizontal, com barreiras de tipo/posicionamento.
Decoração externa para na tabela e sua cor padrão vem de body em quirks,
inclusive após mover a tabela ou remover/reinserir body. A regra de tabela
vazia e sua divergência medida do Firefox estão documentadas separadamente.
Imagens inline em células auto usam a medição min-content quirks sem
alterar as quebras finais; WBR e blocos descendentes conservam suas fronteiras.
Width de célula é preferência no algoritmo automático; min-width e a
exceção nowrap quirks conservam mínimos. Hints nowrap/width/height de td/th
e overrides por CSS são cobertos nos três modos.
Inlines vazios conservam suas extremidades em medidas/layout/bidi. Margem
isolada não fornece altura em quirks/limited-quirks; a divergência medida
do Firefox é mantida no fixture específico. Métricas de ancestrais inline
continuam dependentes da família de texto.
Papéis display de tabela e inline-table usam a grade comum nas hierarquias
explícitas e nos wrappers anônimos, preservando DOM e baseline da primeira
linha. Blockification e defaults UA tipados estão integrados, com overrides
explícitos e tipo anterior conservado para posição estática. O fixture de
float sob relativo/z-index auto registra uma pendência da etapa 9 de pintura.
Img/input-image com papéis internos computam inline, preservando pintura,
dimensões/margens e a caixa interativa do controle. A generalização aos
demais substituídos acompanha controles/recursos, sem incluir as mídias adiadas.
Outras regras de line boxes e peculiaridades continuam pendentes.
Tokenizer genérico de comentários/atributos e NUL no texto comum ainda é
parcial. Namespaces completos e conteúdo próprio de template continuam
registrados nas etapas 9/12. A linha extra do fixture de recuperação foi
corrigida na etapa 5. Nesting e união de camadas entre
folhas passaram nos testes, incluindo `@scope` dentro de estilos e ordem
de novas camadas condicionada por `@media`. A etapa 4 acrescentou valores,
unidades, validação de supports e rollback de `revert`/`revert-layer`.
Limitações gerais de seletores continuam no débito;
isso não apresenta o núcleo como um navegador conforme.

As lacunas por família permanecem nas referências de
[HTML](referencia/html-suportado.md), [CSS](referencia/css-suportado.md)
e no [débito técnico](dev/debito-tecnico.md). `slot` e `selectedcontent`
foram acrescentados ao inventário e permanecem ausentes; metadados (`meta`), `canvas` e
`iframe` também precisam de comportamento próprio. Um elemento genérico
aceito pelo parser não é uma implementação desse comportamento.

## Marcos de produto

1. **Contrato de aplicação e eventos.** Fechar a API pública de
   aplicação/eventos, posse de recursos e invalidação explícita, mantendo o
   render headless independente do backend de janela.
2. **Piloto Linux.** Uma aplicação com formulário e lista rolável: foco,
   teclado e entrada de texto, botões, edição, seleção, rolagem, recorte e
   persistência simples via callbacks C.
3. **CSS que o piloto precisa.** Layout e pintura necessários a ele,
   incluindo dimensionamento adaptativo e hit-test correto em conteúdo
   recortado.
4. **Windows e macOS.** Backends nativos e alvos de distribuição Linux,
   validando DPI, clipboard, acessibilidade, empacotamento e ciclo de vida em
   cada um.
5. **JavaScript.** Um runtime com ponte explícita para funções C
   registradas. A API de eventos por seletor e de mutação do DOM já foi
   desenhada no formato que esse runtime usaria.

Cada marco deve trazer testes de comportamento, um exemplo executável e
critérios de aceitação por plataforma.

## Próximos passos técnicos já mapeados

- Estilo e layout incrementais (invalidação por nó).
- Completar os modos de inserção e recuperação de HTML, preservando o contrato de fragmentos.

Motivo e gatilho de cada item: [Débito técnico](dev/debito-tecnico.md).
