# Referência — elementos HTML suportados

> - **Escopo:** lista de elementos HTML e se o tbox os reconhece.
> - **Código relacionado:** `include/tbox/html_parser.h`, `src/html_parser/`, `src/context/tbox_ua_style.c`
> - **Veja também:** [HTML e CSS](../07-html-e-css.md), [Formulários e controles](../10-formularios-e-controles.md)

Legenda: `X` = suportado; `X*` = suportado com limitações (o capítulo do
assunto descreve quais); vazio = não suportado. Itens não suportados são
ignorados sem erro — o parser é tolerante.

IMPORTANTE: Implementar apenas elementos HTML que sejam suportado pelo HTML5. Em breve removeremos todos que não são suportados e que foram implementados no passado.

`audio`, `video`, `object`, `embed` e `track` ficam intencionalmente sem
suporte funcional: mostram a caixa `"<tag> is not supported yet."`, sem
carregar recursos ou desenhar filhos. Isso não muda seu status abaixo.
`slot` e `selectedcontent` ainda não têm comportamento próprio.

O parser aceita fechamentos opcionais em tabelas, opções, definições e
ruby, insere tbody/tr/colgroup em contexto de tabela e trata title/textarea
como RCDATA. Também recupera formatação cruzada e conteúdo inválido em
tabelas. Modos de documento e fragmento contextual têm APIs próprias;
`html_document_mode` habilita o modo de documento no pipeline. Script tem
estados de escape/escape duplo e noscript segue scripting desabilitado.
DOCTYPE determina o modo de compatibilidade no parse de documento; isso
não implementa todas as peculiaridades de CSS/layout de quirks.
Td/th reconhecem hints nowrap e dimensões width/height não zero, abaixo de
CSS explícito. A medição de imagens inline em célula auto e o mínimo de
nowrap com largura de comprimento distinguem quirks dos demais modos.
Isso não significa conformidade integral do tree builder;
veja [limites do parser](../07-html-e-css.md#o-documento-html).

| Supported | Tag | Description |
| --- | --- | --- |
| X | `<!--...-->` | Defines a comment |
| X* | `<!DOCTYPE>`  | Nome, PUBLIC/SYSTEM e force-quirks classificam o documento; nó público conserva somente o nome |
| X | `<a>` | Defines a hyperlink |
| X | `<abbr>` | Defines an abbreviation or an acronym |
| X | `<acronym>` | Not supported in HTML5. Use `<abbr>` instead. Defines an acronym |
| X* | `<address>` | Defines contact information for the author/owner of a document |
|  | `<applet>` | Not supported in HTML5. Use `<embed>` or `<object>` instead. Defines an embedded applet |
| X* | `<area>` | Defines an area inside an image map |
| X | `<article>` | Defines an article |
| X | `<aside>` | Defines content aside from the page content |
|  | `<audio>` | Defines embedded sound content |
| X | `<b>` | Defines bold text |
| X* | `<base>` | Specifies the base URL/target for all relative URLs in a document |
|  | `<basefont>` | Not supported in HTML5. Use CSS instead. Specifies a default color, size, and font for all text in a document |
| X | `<bdi>` | Isolates a part of text that might be formatted in a different direction from other text outside it |
| X | `<bdo>` | Overrides the current text direction |
| X | `<big>` | Not supported in HTML5. Use CSS instead. Defines big text |
| X* | `<blockquote>` | Defines a section that is quoted from another source |
| X | `<body>` | Defines the document's body |
| X | `<br>` | Defines a single line break |
| X | `<button>` | Defines a clickable button |
|  | `<canvas>` | Used to draw graphics, on the fly, via scripting (usually JavaScript) |
| X | `<caption>` | Defines a table caption |
| X* | `<center>` | Not supported in HTML5. Use CSS instead. Defines centered text |
| X | `<cite>` | Defines the title of a work |
| X | `<code>` | Defines a piece of computer code |
| X | `<col>` | Specifies column properties for each column within a `<colgroup>` element  |
| X | `<colgroup>` | Specifies a group of one or more columns in a table for formatting |
| X | `<data>` | Adds a machine-readable translation of a given content |
| X* | `<datalist>` | Specifies a list of pre-defined options for input controls |
| X* | `<dd>` | Defines a description/value of a term in a description list |
| X | `<del>` | Defines text that has been deleted from a document |
| X* | `<details>` | Defines additional details that the user can view or hide |
| X | `<dfn>` | Specifies a term that is going to be defined within the content |
| X* | `<dialog>` | Defines a dialog box or window |
|  | `<dir>` | Not supported in HTML5. Use `<ul>` instead. Defines a directory list |
| X | `<div>` | Defines a section in a document |
| X* | `<dl>` | Defines a description list |
| X | `<dt>` | Defines a term/name in a description list |
| X | `<em>` | Defines emphasized text  |
|  | `<embed>` | Defines a container for an external application |
| X* | `<fieldset>` | Groups related elements in a form |
| X | `<figcaption>` | Defines a caption for a `<figure>` element |
| X* | `<figure>` | Specifies self-contained content |
| X* | `<font>` | Not supported in HTML5. Use CSS instead. Defines font, color, and size for text |
| X | `<footer>` | Defines a footer for a document or section |
| X | `<form>` | Defines an HTML form for user input |
|  | `<frame>` | Not supported in HTML5. Defines a window (a frame) in a frameset |
|  | `<frameset>` | Not supported in HTML5. Defines a set of frames |
| X | `<h1>` to `<h6>` | Defines HTML headings |
| X | `<head>` | Contains metadata/information for the document |
| X | `<header>` | Defines a header for a document or section |
| X | `<hgroup>` | Defines a header and related content |
| X | `<hr>` | Defines a thematic change in the content |
| X | `<html>` | Defines the root of an HTML document |
| X | `<i>` | Defines a part of text in an alternate voice or mood |
|  | `<iframe>` | Defines an inline frame |
| X | `<img>` | Defines an image |
| X | `<input>` | Defines an input control; text-like types support placeholder and ::placeholder |
| X | `<ins>` | Defines a text that has been inserted into a document |
| X | `<kbd>` | Defines keyboard input |
| X* | `<label>` | Defines a label for an `<input>` element |
| X* | `<legend>` | Defines a caption for a `<fieldset>` element |
| X | `<li>` | Defines a list item |
| X* | `<link>` | Defines the relationship between a document and an external resource (most used to link to style sheets) |
| X | `<main>` | Specifies the main content of a document |
| X* | `<map>` | Defines an image map |
| X | `<mark>` | Defines marked/highlighted text |
| X* | `<menu>` | Defines an unordered list |
|  | `<meta>` | Defines metadata about an HTML document |
| X* | `<meter>` | Defines a scalar measurement within a known range (a gauge) |
| X | `<nav>` | Defines navigation links |
|  | `<noframes>` | Not supported in HTML5. Defines an alternate content for users that do not support frames |
| X* | `<noscript>` | Fallback com scripting desabilitado; modo próprio no head em parse_document/html_document_mode |
|  | `<object>` | Defines a container for an external application |
| X | `<ol>` | Defines an ordered list |
| X* | `<optgroup>` | Defines a group of related options in a drop-down list |
| X | `<option>` | Defines an option in a drop-down list |
| X* | `<output>` | Defines the result of a calculation |
| X | `<p>` | Defines a paragraph |
|  | `<param>` | Defines a parameter for an object |
| X* | `<picture>` | Defines a container for multiple image resources |
| X | `<pre>` | Defines preformatted text |
| X* | `<progress>` | Represents the progress of a task |
| X* | `<q>` | Defines a short quotation |
| X* | `<rp>` | Defines what to show in browsers that do not support ruby annotations |
| X* | `<rt>` | Defines an explanation/pronunciation of characters (for East Asian typography) |
| X* | `<ruby>` | Defines a ruby annotation (for East Asian typography) |
| X | `<s>` | Defines text that is no longer correct |
| X | `<samp>` | Defines sample output from a computer program |
| X* | `<script>` | HTML script data, escaped/double-escaped e NUL; conteúdo inerte, sem execução |
| X | `<search>` | Defines a search section |
| X | `<section>` | Defines a section in a document |
| X | `<select>` | Defines a drop-down list |
|  | `<selectedcontent>` | Displays a copy of the selected option in a customizable select |
|  | `<slot>` | Defines an insertion point in a shadow tree |
| X | `<small>` | Defines smaller text |
| X* | `<source>` | Selects an image source inside `<picture>`; media resources for `<video>` and `<audio>` are not supported |
| X | `<span>` | Defines a section in a document |
| X | `<strike>` | Not supported in HTML5. Use `<del>` or `<s>` instead. Defines strikethrough text |
| X | `<strong>` | Defines important text |
| X | `<style>` | Defines style information for a document |
| X | `<sub>` | Defines subscripted text |
| X* | `<summary>` | Defines a visible heading for a `<details>` element |
| X | `<sup>` | Defines superscripted text |
| X* | `<svg>` | Inline SVG with basic shapes, local symbols and solid paint; see SVG section below |
| X | `<table>` | Defines a table |
| X | `<tbody>` | Groups the body content in a table |
| X | `<td>` | Defines a cell in a table |
| X | `<template>` | Defines a container for content that should be hidden when the page loads |
| X | `<textarea>` | Defines a multiline input control (text area), including multiline placeholder and horizontal visual bidi editing |
| X | `<tfoot>` | Groups the footer content in a table |
| X | `<th>` | Defines a header cell in a table |
| X | `<thead>` | Groups the header content in a table |
| X | `<time>` | Defines a specific time (or datetime) |
| X | `<title>` | Defines a title for the document |
| X | `<tr>` | Defines a row in a table |
|  | `<track>` | Defines text tracks for media elements (`<video>` and `<audio>`) |
| X | `<tt>` | Not supported in HTML5. Use CSS instead. Defines teletype text |
| X | `<u>` | Defines some text that is unarticulated and styled differently from normal text |
| X | `<ul>` | Defines an unordered list |
| X | `<var>` | Defines a variable |
|  | `<video>` | Defines embedded video content |
| X* | `<wbr>` | Oportunidade explícita sem hífen no fluxo comum; limites de white-space aninhado e Unicode na família de texto |

## Vocabulário SVG

`svg`, `g`, `defs`, `symbol`, `use`, `path`, `rect`, `circle`, `ellipse`,
`line`, `polyline` e `polygon` têm suporte básico. Referências `use` são
locais; viewports, transformações afins, cores sólidas e traços são pintados.
Texto SVG, SVG externo, SMIL, paint servers, filtros, máscaras, `clipPath`,
marcadores e `foreignObject` não são implementados. Veja os limites em
[SVG inline](../08-layout-e-pintura.md#svg-inline).
