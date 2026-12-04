#include "tbox_font_source_internal.h"
#include "tbox_font_face_internal.h"
#include "tbox_font_fallback.h"
#include "base/tbox_string.h"

#include <fontconfig/fontconfig.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Owns the bytes of whatever file the most recent resolve() call matched;
 * a fresh resolve() call replaces it (freeing the previous buffer) rather
 * than accumulating one buffer per call -- v0 only ever resolves once per
 * document (a single shared tbox_font_face, see docs/dev/historico.md's "Fonte /
 * Texto" section), so this keeps at most one buffer alive at a time. */
typedef struct tbox_font_source_fontconfig {
    unsigned char *data;
    size_t size;
} tbox_font_source_fontconfig;

/* Reads the whole file at `path` into a malloc'd buffer. Returns false and
 * leaves *out_data / *out_size untouched on any I/O failure. */
static bool tbox_font_source_fontconfig_read_file(const char *path, unsigned char **out_data, size_t *out_size) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return false;
    }

    long size = ftell(file);
    if (size < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return false;
    }

    unsigned char *buffer = malloc(size > 0 ? (size_t)size : 1);
    if (buffer == NULL) {
        fclose(file);
        return false;
    }

    size_t bytes_read = fread(buffer, 1, (size_t)size, file);
    fclose(file);
    if (bytes_read != (size_t)size) {
        free(buffer);
        return false;
    }

    *out_data = buffer;
    *out_size = (size_t)size;
    return true;
}

/* tbox_font_query.family is a tbox_string_view (not necessarily
 * NUL-terminated), but Fontconfig's pattern API takes NUL-terminated
 * FcChar8 strings. Generic families are short ("sans-serif", "serif",
 * "monospace"), so a fixed-size stack buffer is enough; anything
 * implausibly long is truncated rather than rejected -- Fontconfig itself
 * tolerates an unrecognized family by falling back to its configured
 * default, so truncation degrades gracefully instead of failing outright. */
static const char *tbox_font_source_fontconfig_family_cstr(tbox_string_view family, char *buffer, size_t buffer_size) {
    if (family.size == 0) {
        /* The default family, as tbox_app's preloaded faces. */
        return "serif";
    }

    size_t n = family.size < buffer_size - 1 ? family.size : buffer_size - 1;
    memcpy(buffer, family.data, n);
    buffer[n] = '\0';
    return buffer;
}

static bool tbox_font_source_fontconfig_fallback(tbox_font_source_fontconfig *fc, FcPattern *pattern, tbox_font_query query, const void **out_data, size_t *out_size) {
    FcCharSet *required = FcCharSetCreate();
    if (required == NULL) return false;
    for (size_t at = 0; at < query.characters.size;) {
        uint32_t cp;
        at = tbox_utf8_decode(query.characters.data, query.characters.size, at, &cp);
        if (tbox_font_needs_glyph(cp)) FcCharSetAddChar(required, cp);
    }
    FcPatternAddCharSet(pattern, FC_CHARSET, required);
    FcConfigSubstitute(NULL, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);
    FcResult result;
    FcFontSet *fonts = FcFontSort(NULL, pattern, FcFalse, NULL, &result);
    FT_Library library = NULL;
    bool resolved = false;
    if (fonts != NULL && FT_Init_FreeType(&library) == 0) {
        for (int i = 0; i < fonts->nfont && !resolved; i++) {
            FcCharSet *coverage = NULL;
            FcChar8 *path = NULL;
            if (FcPatternGetCharSet(fonts->fonts[i], FC_CHARSET, 0, &coverage) != FcResultMatch || !FcCharSetIsSubset(required, coverage) ||
                FcPatternGetString(fonts->fonts[i], FC_FILE, 0, &path) != FcResultMatch) continue;
            unsigned char *data = NULL;
            size_t size = 0;
            if (!tbox_font_source_fontconfig_read_file((const char *)path, &data, &size)) continue;
            FT_Face ft_face;
            if (FT_New_Memory_Face(library, data, (FT_Long)size, 0, &ft_face) == 0) {
                tbox_font_face probe = { .ft_face = ft_face };
                resolved = tbox_font_supports_cluster(&probe, query.characters, true);
                FT_Done_Face(ft_face);
            }
            if (resolved) {
                free(fc->data);
                fc->data = data;
                fc->size = size;
                *out_data = data;
                *out_size = size;
            } else free(data);
        }
        FT_Done_FreeType(library);
    }
    if (fonts != NULL) FcFontSetDestroy(fonts);
    FcCharSetDestroy(required);
    return resolved;
}

static bool tbox_font_source_fontconfig_resolve(void *self, tbox_font_query query, const void **out_data, size_t *out_size) {
    tbox_font_source_fontconfig *fc = self;

    if (FcInit() == FcFalse) {
        return false;
    }

    char family_buffer[128];
    const char *family = tbox_font_source_fontconfig_family_cstr(query.family, family_buffer, sizeof(family_buffer));

    FcPattern *pattern = FcPatternCreate();
    if (pattern == NULL) {
        return false;
    }

    FcPatternAddString(pattern, FC_FAMILY, (const FcChar8 *)family);
    int weight = query.weight > 0 ? query.weight : query.bold ? 700 : 400;
    FcPatternAddInteger(pattern, FC_WEIGHT, FcWeightFromOpenType(weight));
    if (query.stretch > 0.0 && query.stretch != 100.0)
        FcPatternAddInteger(pattern, FC_WIDTH, (int)(query.stretch + 0.5)); /* FC_WIDTH uses the same percentages */
    FcPatternAddInteger(pattern, FC_SLANT, query.italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);

    if (query.fallback && query.characters.size > 0) {
        bool resolved = tbox_font_source_fontconfig_fallback(fc, pattern, query, out_data, out_size);
        FcPatternDestroy(pattern);
        return resolved;
    }

    FcConfigSubstitute(NULL, pattern, FcMatchPattern);
    /* A named family only matches itself or a strong or same-binding alias
     * from the configuration (Arial -> Liberation Sans); a weak fallback
     * (an unknown name -> DejaVu Sans) is not that family, so the caller
     * goes on to the next one in its font-family list. Generic names take
     * whatever the configuration picks. */
    static const char *const generics[] = { "serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui", "emoji", "math", "ui-serif", "ui-sans-serif", "ui-monospace", "ui-rounded" };
    bool generic = false;
    for (size_t i = 0; i < sizeof(generics) / sizeof(generics[0]); i++)
        generic = generic || strcasecmp(family, generics[i]) == 0;
    const char *accepted[16];
    size_t accepted_count = 0;
    FcValue value;
    FcValueBinding binding;
    for (int id = 0; !generic && accepted_count < sizeof(accepted) / sizeof(accepted[0]) && FcPatternGetWithBinding(pattern, FC_FAMILY, id, &value, &binding) == FcResultMatch; id++)
        if (value.type == FcTypeString && binding != FcValueBindingWeak)
            accepted[accepted_count++] = (const char *)value.u.s;
    FcDefaultSubstitute(pattern);

    FcResult result;
    FcPattern *matched = FcFontMatch(NULL, pattern, &result);
    bool family_ok     = generic || query.fallback;
    FcChar8 *matched_family = NULL;
    for (int id = 0; matched != NULL && !family_ok && FcPatternGetString(matched, FC_FAMILY, id, &matched_family) == FcResultMatch; id++)
        for (size_t i = 0; i < accepted_count && !family_ok; i++)
            family_ok = strcasecmp((const char *)matched_family, accepted[i]) == 0;
    FcPatternDestroy(pattern);
    if (matched == NULL) {
        return false;
    }
    if (!family_ok) {
        FcPatternDestroy(matched);
        return false;
    }

    bool resolved = false;
    FcChar8 *path = NULL;
    if (FcPatternGetString(matched, FC_FILE, 0, &path) == FcResultMatch && path != NULL) {
        unsigned char *data = NULL;
        size_t size = 0;
        if (tbox_font_source_fontconfig_read_file((const char *)path, &data, &size)) {
            free(fc->data);
            fc->data = data;
            fc->size = size;
            *out_data = fc->data;
            *out_size = fc->size;
            resolved = true;
        }
    }

    FcPatternDestroy(matched);
    return resolved;
}

static void tbox_font_source_fontconfig_release(void *self) {
    tbox_font_source_fontconfig *fc = self;
    free(fc->data);
    fc->data = NULL;
    fc->size = 0;
}

static void tbox_font_source_fontconfig_destroy(void *self) {
    tbox_font_source_fontconfig *fc = self;
    free(fc->data);
    free(fc);
}

static const tbox_font_source_vtable tbox_font_source_fontconfig_vtable = {
    .resolve = tbox_font_source_fontconfig_resolve,
    .release = tbox_font_source_fontconfig_release,
    .destroy = tbox_font_source_fontconfig_destroy,
};

tbox_font_source *tbox_font_source_fontconfig_create(void) {
    tbox_font_source_fontconfig *fc = malloc(sizeof(*fc));
    if (fc == NULL) {
        return NULL;
    }

    fc->data = NULL;
    fc->size = 0;

    tbox_font_source *source = tbox_font_source_create(&tbox_font_source_fontconfig_vtable, fc);
    if (source == NULL) {
        free(fc);
        return NULL;
    }

    return source;
}
