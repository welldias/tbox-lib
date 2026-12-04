# Unicode data

Dados Unicode 18.0.0, distribuídos sob `LICENSE` (Unicode License v3).
`GraphemeBreakTest.txt` é o corpus oficial de grafemas estendidos; não é
código de terceiros. As tabelas geradas ficam em
`src/base/tbox_grapheme_tables.inc`.
O mesmo gerador produz `src/base/tbox_unicode_ignorable.inc` com a
propriedade Default_Ignorable_Code_Point para matching de fontes.

Fontes fixadas pelo gerador `tools/generate_grapheme_tables.py` (SHA-256):

- https://www.unicode.org/Public/18.0.0/ucd/auxiliary/GraphemeBreakProperty.txt
- https://www.unicode.org/Public/18.0.0/ucd/auxiliary/GraphemeBreakTest.txt
- https://www.unicode.org/Public/18.0.0/ucd/DerivedCoreProperties.txt
- https://www.unicode.org/Public/18.0.0/ucd/emoji/emoji-data.txt
- Licença: https://www.unicode.org/license.txt

Baixe esses arquivos para um diretório, com a licença como `LICENSE`, e
execute `python3 tools/generate_grapheme_tables.py <diretório>`. O build
comum usa as tabelas já geradas, sem acesso à rede. Regras de segmentação:
https://www.unicode.org/reports/tr29/tr29-49.html (UAX #29, revisão 49).

O gerador `tools/generate_bidi_tables.py` fixa também as entradas bidi:

- https://www.unicode.org/Public/18.0.0/ucd/extracted/DerivedBidiClass.txt
- https://www.unicode.org/Public/18.0.0/ucd/BidiMirroring.txt
- https://www.unicode.org/Public/18.0.0/ucd/BidiBrackets.txt
- https://www.unicode.org/Public/18.0.0/ucd/BidiCharacterTest.txt
- https://www.unicode.org/Public/18.0.0/ucd/BidiTest.txt

Ele produz as tabelas imutáveis e os dois `*-sample.txt` usados pelo ctest,
com recortes regulares e os primeiros exemplos dos corpora oficiais. Os
arquivos completos de testes (cerca de 15 MB) são entradas externas da
ferramenta de conformidade, não dependências do build. Seus SHA-256 estão
fixados no gerador junto dos dados; rode-o com o diretório dos cinco arquivos.
As amostras mantêm referência ao original e à mesma licença.
