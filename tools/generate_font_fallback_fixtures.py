#!/usr/bin/env python3
"""Deterministic OFL test subsets; requires FontTools only when regenerating."""
from pathlib import Path
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables._c_m_a_p import CmapSubtable

ROOT = Path(__file__).resolve().parents[1] / "external/liberation-sans"


def generate(name, points, variant=False):
    font = TTFont(ROOT / "LiberationSans-Regular.ttf", recalcTimestamp=False)
    options = subset.Options()
    options.recalc_timestamp = False
    options.drop_tables += ["FFTM"]
    sub = subset.Subsetter(options=options)
    sub.populate(unicodes=points)
    sub.subset(font)
    for record in font["name"].names:
        if record.nameID in (1, 4, 6, 16):
            record.string = name.encode(record.getEncoding())
    if variant:
        table = CmapSubtable.newSubtable(14)
        table.platformID, table.platEncID, table.language = 0, 5, 0
        table.cmap = {}
        # A registered emoji variation sequence, with a synthetic visible
        # alternate: DIGIT ZERO + VS16 selects B in this test font.
        table.uvsDict = {0xFE0F: [(0x30, font.getBestCmap()[0x42])]}
        font["cmap"].tables.append(table)
    font.save(ROOT / f"{name}.ttf")


if __name__ == "__main__":
    generate("TboxFallbackASCII", range(0x20, 0x7F))
    generate("TboxFallbackAccent", [0x20, 0x65, 0x301])
    generate("TboxFallbackMark", [0x20, 0x301])
    generate("TboxFallbackVariant", [0x20, 0x30, 0x42], variant=True)
