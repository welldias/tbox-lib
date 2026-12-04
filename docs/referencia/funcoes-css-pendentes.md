# Valores, unidades e funções CSS — execução

> - **Escopo:** lacunas de valores e dependências entre as etapas do roadmap.
> - **Código relacionado:** `src/style/`, `src/css_parser/tbox_css_supports.c`, `src/css_cascade/tbox_css_color_parse.c`
> - **Veja também:** [CSS suportado](css-suportado.md), [HTML e CSS](../07-html-e-css.md), [Roadmap](../14-limitacoes-e-roadmap.md)

Revisão de 2026-12-03. A referência principal continua sendo o mapa por nome;
este catálogo explica seus `X*` e grupos ausentes. Reconhecimento sintático,
achatamento ou fallback não contam como efeito funcional completo. A etapa
identifica a dependência técnica, sem encerrar o item pendente.

## Unidades

| Grupo | Implementado | Lacuna e etapa |
|---|---|---|
| Absolutas | px, pt, pc, in, cm, mm, Q; overflow rejeitado | Arredondamento/subpixels por consumidor (5/9) |
| Fonte | em/rem; ex/ch com métricas da face ou fallback 0,5em | cap/ic/lh e rex/rch/rcap/ric/rlh; ciclos e métricas da raiz (6) |
| Viewport | vw/vh/vi/vb/vmin/vmax e sv/lv/dv; eixos da raiz | Small/large/dynamic compartilham a janela desktop (13) |
| Container | cqw/cqh/cqi/cqb/cqmin/cqmax com fallback | Contêineres aninhados e realimentação de consultas (8) |
| Ângulo | deg/rad/grad/turn nos consumidores documentados | Componentes de cor e demais consumidores (9/13) |
| Tempo | s/ms em transições/animações | Tipos temporais no avaliador matemático (10) |
| Grid | fr em trilhas | Matemática tipada de flexibilidade e algoritmo completo de trilhas (8) |
| Resolução/frequência | Sem avaliador geral de dpi/dpcm/dppx/x ou Hz/kHz | Seleção de imagens/media e tipos dimensionais (11/13) |

Iniciais de `@property` usam um subconjunto absoluto: comprimentos relativos
à fonte, viewport ou container são rejeitados para não congelá-los no
contexto sintático de 800×600. Isso não significa que toda unidade de viewport
seja computacionalmente dependente segundo a especificação. Iniciais que
consultam o ambiente exigem contexto no registro.

## Funções existentes e limites

| Grupo | Comportamento entregue | Complemento pendente / etapa |
|---|---|---|
| calc/min/max/clamp | Aritmética de número, comprimento, percentual e ângulo; comprimentos afins e limites representáveis | Comparações gerais de percentuais não resolvidos, divisão dimensional e valores especiais (5/13) |
| abs/sign/hypot | Números, comprimentos resolvidos e ângulos; hypot até oito argumentos | Percentuais pendentes e novos tipos dimensionais (13) |
| round/mod/rem | Tipos compatíveis resolvidos; quatro estratégias de round | Operações após resolução de percentuais (5/13) |
| pow/sqrt/exp/log | Números finitos, domínios validados | Demais consumidores numéricos e valores especiais (13) |
| Trigonometria/inversas | Número/ângulo; atan2 de tipos iguais | Percentuais pendentes e tempo/frequência (13) |
| var | Tokens separados, fallback vazio, herança, ciclos entre custom properties e rollback | Escapes, gramática integral de fallback, limite 16 e ciclos com propriedades nativas (6/13) |
| attr/counter/counters/symbols | Conteúdo gerado e estilos de contador documentados | attr tipado para propriedades gerais e invalidação (7/13) |
| Cores/light-dark | Espaços/sintaxes da referência, mistura e esquema | Cores relativas, espaços adicionais, componentes calculados e gama (9/13) |
| Gradientes | Lineares/radiais/cônicos e repetidos, até oito stops | Hints, espaços de interpolação, período nulo e stops angulares mistos (9) |
| Formas/path/ray | Formas e motion path do capítulo 8 | Caixas de referência, geometria avançada e interpolação (9/10) |
| Transformações | Afins 2D; funções 3D com achatamento | Perspectiva e composição espacial (9) |
| Filtros | Matrizes de cor, blur e sombra nos limites documentados | Filtros SVG/url e backdrop drop-shadow (9) |
| Grid/tamanho | minmax/repeat/fit-content nos subconjuntos documentados | Subgrid e dimensionamento intrínseco completo (5/8) |
| Tempo | cubic-bezier e steps | linear com paradas e timelines (10) |
| url | Arquivos locais nos consumidores existentes | Rede, seleção de recursos e política de carregamento (11) |

## Famílias ausentes do inventário principal

| Funções / família | Dependência e ordem |
|---|---|
| env | Ambiente de janela e valores/fallbacks tipados (13) |
| image-set, image, cross-fade, element, paint | Modelo de imagem, carregamento, composição e eventual execução de código (9/11/13) |
| anchor/anchor-size, calc-size | Posicionamento, dependências e medidas intrínsecas (5/13) |
| linear, scroll/view | Curvas segmentadas e timelines com rolagem (10) |
| font-tech/font-format em supports | Capacidade real do carregador de fontes (6) |
| Recursos de CSS Values 5, como if/random/progress | Perfil de rascunhos separado do perfil Snapshot (13) |

## Validação e critério de entrega

Cada família deve usar o mesmo validador na cascata, em supports e após
substituição. Testes incluem valor válido, valor inválido posterior que
preserva a declaração anterior e invalidade após var (unset). A avaliação
sem viewport/fontes reais valida gramática, sem fixar o resultado computado.

O núcleo básico cobre display, cores, dimensões, margens, padding, insets,
font-size/font-weight e opacity. Famílias especializadas reutilizam seus
validadores. Ainda falta um registro único de nomes e cobertura integral
das gramáticas restantes. `X*` permanece parcial até testes de comportamento,
atualização da referência e CTest completo.

Referências primárias: [CSS Values 4](https://www.w3.org/TR/css-values-4/),
[CSS Variables 1](https://www.w3.org/TR/css-variables-1/) e
[CSS Snapshot 2026](https://www.w3.org/TR/css-2026/). A inclusão em rascunho
não certifica conformidade do tbox.
