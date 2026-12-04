# 13. Memória e concorrência

> - **Escopo:** quem é dono de cada objeto, por quanto tempo ponteiros e views valem, e as regras de uso com threads.
> - **Código relacionado:** `src/base/tbox_arena.*`, `include/tbox/context.h`, `include/tbox/html_parser.h`, `include/tbox/font.h`, `include/tbox/image.h`
> - **Veja também:** [Arquitetura](02-arquitetura.md#quem-é-dono-de-quê), [Convenções](dev/convencoes.md), [Débito técnico](dev/debito-tecnico.md)

## Arenas em vez de `free` individual

O fallback de fontes mantém os bytes internados e todas as faces no cache
do chamador. Glifos podem apontar para essas faces: o cache continua tendo
de viver mais que o contexto e suas listas de pintura. Mapas de matching
e caches de runs pertencem às faces, com invalidação por geração ao
registrar fontes; não há estado de matching global nem ponteiros para a
view temporária passada ao resolver.

A referência à cor de body em quirks é um valor local da resolução de
estilos, copiado para os resultados; nenhum ponteiro para essa variável
fica no frame. A medida intrínseca de célula usa um resultado privado da
chamada síncrona de layout, restrito ao nó receptor, também sem reter a
variável do chamador.

Quando uma tabela exige wrappers anônimos, a árvore privada, seus estilos,
mapa de identidade e índices pertencem à arena do frame. Estilos originais
são emprestados; os anônimos são resolvidos na mesma arena. A identidade das
caixas é restaurada antes da devolução ao contexto. Não há ponteiros para
o container temporário da pilha; caixas sintéticas têm node=NULL.

O tbox aloca quase tudo em **arenas**: blocos grandes de memória dos quais
objetos são recortados e que são liberados de uma vez. Não existe `free`
de um nó, de uma caixa ou de uma op. Isso torna o pipeline rápido e simples,
e define as regras abaixo.

## Tempo de vida, do mais longo ao mais curto

| Objeto | Criado por | Vive até | Observação |
|---|---|---|---|
| `tbox_app` | `tbox_app_create*` | `tbox_app_close` | Dono de contexto, caches e janela. |
| `tbox_font_face_cache`, `tbox_image_cache` | você (ou o `tbox_app`) | `_destroy` | Emprestados ao contexto; destrua **depois** de fechar o contexto. |
| `tbox_context` | `tbox_context_open*` | `tbox_context_close` | Dono do documento, das folhas de estilo e dos handlers. |
| `tbox_html_node` | parser ou `tbox_html_node_create` | fechamento do contexto/documento | Mesmo removido da árvore, continua válido (só desconectado). |
| atributos e textos do DOM | parser ou funções de mutação | fechamento do documento | Ao trocar um atributo ou texto, o valor antigo fica órfão na arena. |
| `tbox_layout_box`, `tbox_display_list`, `tbox_style_table` | `tbox_context_run_frame` | **próximo** `run_frame` | Não guarde ponteiros entre frames. Elementos iguais podem apontar para o mesmo `tbox_style`: para alterar o de uma entrada, use `tbox_style_table_mutable`. |
| views passadas a handlers (`value` de `on_input`/`on_select`, `tbox_key_event *`) | o contexto | fim do handler / próxima edição | Copie se precisar guardar. |
| `userdata` de handlers, tarefas e resolver | você | o `destroy` que você passou junto | A biblioteca chama `destroy(userdata)` uma vez, quando deixa de usá-lo (`unbind`, troca, tarefa concluída, `close`); com `destroy = NULL`, a posse continua sua. |
| `tbox_css_selector_node_set`, `tbox_xpath_node_set` | consultas | `_destroy` | Os nós apontados seguem as regras do DOM. |

## Consequências práticas

Dividir inline ao redor de blocos cria somente nós privados de ligação na
arena do frame. A tabela sobreposta empresta estilos e subárvores originais;
antes de retornar, as caixas voltam a apontar para os nós originais.
Nenhuma cópia recebe mutação pública do DOM ou aparece nos callbacks. Cópias
e registros de identidade são descartados no reset do frame.

O estado de rolagem mantém dois eixos na mesma entrada por nó, alocada no
contexto e liberada no seu fechamento. Limites de overflow e translações
vivem na árvore do frame; nenhum cache global ou ponteiro entre frames foi
introduzido para o eixo horizontal.

O handle reservado do resultado de cascata contém arena e histórico privado
quando rollback/var precisa dos candidatos vencidos. Property/value também
são copiados nesse histórico, inclusive os de style inline temporário.
Projeções de rollback e estilos intermediários vivem na arena do frame;
nenhum ponteiro do histórico sobrevive ao destroy do resultado. O caminho
com rollback efetivo não cria modelos de compartilhamento.

Views privadas usadas na projeção emprestam o histórico durante a chamada;
o callback de resolução não as destrói. O grafo de variáveis e a pilha de
resolução pertencem à avaliação e à arena do frame, sem cache global nem
ponteiros retidos entre frames.


Referências de nesting e metadados de camadas pertencem à arena da folha
CSS. A tabela de matching de `&` vive só durante a chamada. A união de
camadas entre fontes usa a arena do frame na resolução de árvore, ou a
arena temporária da consulta avulsa, sem mutar folhas. Resultados da cascata
copiam o rank efetivo em `layer_order`; ponteiros ruleset/selector continuam
emprestados das folhas originais, não das cópias privadas de fontes.
Eventos de menção/condição pertencem à arena da folha. Mapas privados
registram viewport e preferência de movimento; podem ser reutilizados na
mesma combinação/ordem de fontes e são reconstruídos ao mudar os parâmetros.

`tbox_html_parse_document` e `tbox_html_parse_fragment` devolvem documentos
donos de suas arenas, liberados por `tbox_html_document_destroy`. No segundo,
o contexto é lido somente durante a chamada; wrapper temporário, clones de
formatação, atributos e textos pertencem ao resultado. Destruir o documento
de contexto depois do parse não invalida o fragmento. Pilhas, marcadores e
estados de inserção são por parser, sem novo estado global mutável.

- **Mutação longa faz a memória crescer.** Uma UI que troca textos ou cria e
  remove nós milhares de vezes numa sessão aumenta a arena do documento até
  ele ser fechado. Para interfaces normais isso é irrelevante; para uma
  aplicação que roda dias com atualização contínua, recarregar o documento
  (`tbox_app_load_from_files`, que cria um contexto novo — os handlers precisam
  ser registrados de novo; o `destroy` de cada handler antigo é chamado)
  devolve a memória. Isso é conhecido e será
  tratado se medido como problema ([Débito técnico](dev/debito-tecnico.md#memória-do-dom-em-sessões-longas)).
- **`tbox_layout_box` é do frame.** Um ponteiro obtido por
  `tbox_context_hit_test` só vale até o próximo frame. Guarde o
  `tbox_html_node` (`box->node`), não a caixa.
- **Os caches crescem e não esvaziam.** Fontes e imagens carregadas ficam até
  o cache ser destruído. Um documento comum usa poucas.
- **Strings de entrada são copiadas.** HTML, CSS, nomes e valores passados à
  API não precisam continuar vivos depois da chamada — com uma exceção:
  `element.tag_name` de um nó criado à mão (ver
  [Exemplos](04-exemplos.md#7-criar-elementos-dinamicamente)).

## Geometria SVG

Cenas, instâncias de `use`, estilos por instância e segmentos da display
list usam a arena do frame; não persistem ponteiros entre frames. A geometria
pública `tbox_paint_path` é emprestada, como glifos e recortes. O rasterizador
cria seu estado FreeType sob demanda na chamada de pintura e o destrói antes
de retornar. Stroking usa memória temporária explícita; não há cache global
novo nem necessidade de um font face para rasterizar SVG.

## Callbacks da aplicação

Os registros de load, unload, pagehide, pageshow, resize e error pertencem
à aplicação, sobrevivendo à troca de contexto. Cada slot possui seu
userdata/destroy; a substituição libera o anterior, a destruição libera os
que restam, inclusive error mesmo que nunca dispare. Dados de resize/error
são emprestados apenas durante a chamada.

Os registros públicos `tbox_app_on_click`, `on_input`, `on_select` e
`on_submit` recebem o app, mas seu adaptador pertence ao contexto do
documento atual. Troca bem-sucedida de documento libera os registros;
falha preserva os anteriores. Unbind, substituição e limpeza durante o
próprio callback adiam a liberação até seu retorno. `NULL` app, clique
inválido e falha ao alocar o adaptador não transferem posse de userdata;
limpar um slot com handler `NULL` também não assume o novo userdata.

A operação externa de despacho mantém a aplicação e os userdata em uso
vivos até retornar. Close durante um callback emite unload uma única vez
e adia a destruição; unload ainda acessa o contexto. Não use o handle após
o retorno dessa operação caso tenha solicitado close dentro dela. O loop
não é reentrante. A fila de tarefas usa o mutex já existente e deixa de
aceitar tarefas durante a destruição; as threads produtoras ainda precisam
ser encerradas antes de close. Nenhum global mutável ou lock novo.

## Threads

**Afinidade de thread, com uma única porta thread-safe.** Regras:

- Use cada `tbox_app`/`tbox_context` (e os caches ligados a ele) de uma
  única thread — a thread de UI, a mesma em que foi criado. No macOS (quando
  houver backend) ela terá de ser a thread principal do processo, como em
  toda toolkit nativa.
- **`tbox_app_post(app, fn, userdata, destroy)` é a única função que outras threads
  podem chamar.** Ela enfileira `fn` e acorda o loop; `fn` roda na thread de
  UI, dentro do próximo `tbox_app_wait`, na ordem em que foi postada, e o
  frame fica sujo. É ali que o resultado de um trabalho em outra thread
  (rede, disco, cálculo) muda o DOM.
- A fila é por instância de `tbox_app`, com um mutex próprio; não há estado
  global novo, e nenhuma outra estrutura ganhou lock.
- Termine (`join`) as threads que postam antes de `tbox_app_close`. Com a
  janela fechada, `tbox_app_wait`/`tbox_app_step` só rodam a fila: um
  `tbox_app_step` depois do `join` entrega o que sobrou. O que ainda
  estiver na fila no `close` é descartado sem rodar, mas o `destroy` de
  cada tarefa é chamado. O `destroy` sempre roda na thread de UI.
- O estado de `:hover`, `:focus` e `:active` é aplicado aos seletores por
  meio de variáveis globais durante o frame. Por isso, nem dois contextos
  independentes em threads diferentes são seguros hoje.

Bindings para outras linguagens seguem o mesmo modelo: o `invoke`/`post` da
linguagem (Python, Go, C#, …) vira `tbox_app_post`. O motivo da escolha e as
alternativas descartadas estão em
[Decisões](dev/decisoes.md#loop-da-aplicação-e-threads).
