#ifndef TBOX_FONT_H
#define TBOX_FONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tbox/callback.h>
#include <tbox/string_view.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fonte/Texto is a cross-cutting service, not a pipeline stage: Layout Tree
 * depends on it to measure text, Output Display depends on it to rasterize
 * glyphs (see docs/dev/historico.md's "Fonte / Texto" section). Unlike Style/
 * Layout/Render's per-frame-arena structs, tbox_font_source and
 * tbox_font_face use their OWN explicit lifetime (real _destroy functions,
 * no caller arena) -- they are loaded once and persist across many frames,
 * matching docs/dev/convencoes.md's first ownership pattern, not its
 * second one. */

/* An abstract request for a font: a family (a generic alias such as
 * "sans-serif"/"serif"/"monospace", or a specific font name such as
 * "Verdana" -- both are arbitrary strings as far as this struct and
 * tbox_font_source are concerned; which ones actually resolve to something
 * is entirely up to the backend, e.g. Fontconfig's own alias/substitution
 * rules) plus bold/italic flags. What a tbox_font_source backend resolves
 * against. */
typedef struct tbox_font_query {
    tbox_string_view family;
    bool bold;
    bool italic;
    int weight;     /* 1..1000 (CSS/OpenType scale); 0 means 700 when `bold`, else 400 */
    double stretch; /* width as a percentage, 100 normal, 75 condensed...; 0 means 100 */
    tbox_string_view characters; /* required fallback cluster; borrowed only during resolve */
    bool fallback; /* permit an installed substitute instead of requiring this family */
} tbox_font_query;

/* Opaque: font discovery. Where the bytes of a usable font file come from,
 * given an abstract tbox_font_query -- this is where OS portability lives;
 * the rest of this layer (face/metrics/rasterization, via FreeType) is
 * already cross-platform. One backend per discovery mechanism, dispatched
 * internally through a function-pointer vtable (see src/font/tbox_font_source.c)
 * since every backend implements resolve/destroy differently. */
typedef struct tbox_font_source tbox_font_source;

/* Resolves `query` to the bytes of a usable font file. Always a blob already
 * in memory, never a path: each backend turns its own form of discovery
 * (a file path from Fontconfig, bytes handed to it directly, an OS handle in
 * a future backend, ...) into bytes internally before returning, so
 * tbox_font_face_load has exactly one form of input to accept regardless of
 * which source produced it. On success, writes the font data's address and
 * size to *out_data / *out_size (both must be non-NULL) and returns true; the
 * returned pointer is owned by `source` and remains valid until either the
 * next call to tbox_font_source_resolve on this SAME source (a backend may
 * replace its buffer to resolve a different query) or tbox_font_source_destroy,
 * whichever comes first -- v0 only ever resolves once per document (a single
 * shared tbox_font_face, see docs/dev/historico.md), so this doesn't come up in
 * practice, but don't hold the pointer across a second resolve() call.
 * Returns false, leaving *out_data / *out_size untouched, if nothing matches
 * `query` -- the caller falls back to some other source itself (e.g. the
 * embedded backend) rather than this function trying any fallback of its
 * own. */
bool tbox_font_source_resolve(tbox_font_source *source, tbox_font_query query, const void **out_data, size_t *out_size);

/* Lets `source` free the bytes of its last successful resolve (a backend
 * that reads files keeps the last one); the pointer that resolve returned
 * becomes invalid. Call it once those bytes are copied, so a long-lived
 * source does not keep a whole font file alive. The source stays usable:
 * a later resolve works as usual. A no-op for a backend that holds nothing
 * per resolve (embedded) and for source == NULL. */
void tbox_font_source_release(tbox_font_source *source);

/* Frees `source` and anything it owns (e.g. file bytes it read into
 * memory). A no-op if source == NULL. */
void tbox_font_source_destroy(tbox_font_source *source);

/* Fontconfig-backed source -- v0, Linux. Calls FcFontMatch/FcPatternGetString
 * to resolve `query` to a font file path, then reads that file's full
 * contents into a buffer this source owns (per tbox_font_source_resolve's
 * contract: bytes, never a path). Returns NULL only on allocation failure;
 * a missing/misconfigured Fontconfig is instead reflected by
 * tbox_font_source_resolve later returning false. */
tbox_font_source *tbox_font_source_fontconfig_create(void);

/* Embedded source -- v0, also used outside of tests as a fallback. Stores
 * `font_data`/`size` (copied into memory this source owns -- the caller's
 * buffer need not outlive this call) and always resolves to those same
 * bytes, ignoring `query` entirely. Exists primarily so tbox's automated
 * text-measurement/layout tests have a font that is always present and
 * always the same file, independent of what (if anything) Fontconfig
 * resolves on the machine running the build; see
 * external/liberation-sans/README.md for the vendored font this is meant to
 * be constructed with. Returns NULL only on allocation failure. */
tbox_font_source *tbox_font_source_embedded_create(const void *font_data, size_t size);

/* Opaque: a font face loaded to one pixel size (FT_Face + the active size,
 * see src/font/tbox_font_face.c) -- agnostic of where its bytes came from,
 * it never touches tbox_font_source itself. v0 scope: a single
 * tbox_font_face is used for the entire document (16px, the CSS2.1 initial
 * `font-size` value), not one per element/tag. */
typedef struct tbox_font_face tbox_font_face;

/* Loads a font face from `font_data`/`size` (a font file's bytes, e.g. from
 * tbox_font_source_resolve) at `size_px` pixels (FT_Set_Pixel_Sizes).
 * `font_data` is copied into memory `face` owns before FreeType ever sees
 * it -- the caller's buffer (and, if it came from a tbox_font_source, that
 * source itself) need not outlive this call. This matters because FreeType
 * itself does NOT copy the memory it's given (FT_New_Memory_Face keeps a
 * pointer and reads from it lazily, e.g. cmap parsing on first use, well
 * after this call would otherwise have returned) -- tbox_font_face_load
 * copies defensively so every caller doesn't have to reason about that.
 * Returns NULL if FreeType fails to initialize its library, parse
 * `font_data` as a font, or set the requested pixel size. */
tbox_font_face *tbox_font_face_load(const void *font_data, size_t size, double size_px);

/* Turns kerning on or off for `face` (off after tbox_font_face_load; a
 * font without kerning pairs stays off). Measuring and rasterizing both
 * honor it, through tbox_font_face_kerning. */
void tbox_font_face_set_kerning(tbox_font_face *face, bool kerning);

/* The kerning adjustment in px between `previous` and `codepoint`, 0 when
 * kerning is off, `previous` is 0 (start of a run) or the pair has none. */
double tbox_font_face_kerning(const tbox_font_face *face, uint32_t previous, uint32_t codepoint);

/* Frees `face` and its underlying FT_Face. A no-op if face == NULL. */
void tbox_font_face_destroy(tbox_font_face *face);

/* The recommended distance between two consecutive baselines at `face`'s
 * loaded pixel size (FreeType's face->size->metrics.height, itself
 * ascender - descender + line gap, already scaled to the active size and
 * converted out of 26.6 fixed-point) -- what Layout uses as a text box's
 * height. */
double tbox_font_face_line_height(const tbox_font_face *face);

/* The distance from the top of a text line box down to its baseline
 * (FreeType's face->size->metrics.ascender, scaled to the active pixel size
 * and converted out of 26.6 fixed-point, same as tbox_font_face_line_height
 * above) -- what Output Display needs to turn a TEXT_RUN paint op's origin
 * (the content box's top-left corner) into a baseline `pen_y` before placing
 * each glyph via its bearing_y (see tbox_font_glyph_bitmap below, which is
 * baseline-relative, not line-top-relative). */
double tbox_font_face_ascent(const tbox_font_face *face);

/* The x-height (height of a lowercase "x") at `face`'s loaded pixel size,
 * from the font's OS/2 table, else measured from the "x" glyph; 0 when
 * neither is available (or `face` is NULL). Used by font-size-adjust. */
double tbox_font_face_x_height(const tbox_font_face *face);

/* Cap-height at the loaded pixel size, from OS/2 or the H glyph.
 * Returns 0 for NULL or an unavailable metric. */
double tbox_font_face_cap_height(const tbox_font_face *face);

/* True when the face contains a drawable glyph for `codepoint` (not the
 * font's missing-glyph replacement). Useful before selecting a font for
 * symbols such as U+2713 CHECK MARK. */
bool tbox_font_face_has_glyph(const tbox_font_face *face, uint32_t codepoint);

/* The width of `text` (UTF-8) as the shaper lays it out on one line
 * (docs/09-texto-e-fontes.md, "Shaping"): with HarfBuzz, ligatures,
 * contextual forms and OpenType kerning; without it, one glyph per
 * codepoint with the `kern` table. No bidi. text.size == 0 returns 0. */
double tbox_font_measure_text(const tbox_font_face *face, tbox_string_view text);
/* Same measurement with an extra advance after each cluster (CSS
 * letter-spacing); a nonzero value also disables optional ligatures. */
double tbox_font_measure_text_spaced(const tbox_font_face *face, tbox_string_view text, double letter_spacing);

/* An 8-bit alpha coverage bitmap for one rasterized glyph (FT_Render_Glyph,
 * antialiased 8-bit mode), plus the metrics needed to place it: bearing_x/
 * bearing_y are the offset from the pen position to the bitmap's top-left
 * corner, advance is how far the pen moves for this glyph (same unit/value
 * as one term of tbox_font_measure_text's sum). width == 0 || height == 0
 * means the glyph has no visible coverage (e.g. ' ') -- alpha is NULL in
 * that case. */
typedef struct tbox_font_glyph_bitmap {
    int width, height, bearing_x, bearing_y;
    double advance;
    const unsigned char *alpha; /* width*height bytes of 8-bit coverage */
} tbox_font_glyph_bitmap;

/* Rasterizes `codepoint` at `face`'s loaded pixel size. IMPORTANT aliasing
 * note: the returned `alpha` pointer is NOT owned by the caller -- it
 * aliases FreeType's internal glyph slot buffer for `face`, which the next
 * call to tbox_font_rasterize_glyph (or any other FT_Load_char/FT_Render_Glyph
 * call) on this SAME face overwrites in place. Consume one glyph's bitmap
 * (e.g. composite it into a pixel buffer) before rasterizing the next one;
 * never hold onto `alpha` across two rasterize calls. */
tbox_font_glyph_bitmap tbox_font_rasterize_glyph(tbox_font_face *face, uint32_t codepoint);

/* Same, for a glyph index of `face` (what a tbox_glyph carries) instead of
 * a codepoint; tbox_font_rasterize_glyph is this after FT_Get_Char_Index. */
tbox_font_glyph_bitmap tbox_font_rasterize_glyph_id(tbox_font_face *face, uint32_t glyph_id);

/* Rasterizes only the centered outline stroke of a glyph index, at CSS
 * width in px (radius = width/2), without changing its advance. No bitmap
 * for nonpositive/nonfinite widths or fonts without vector outlines.
 * alpha is borrowed until the next stroke call or face destruction. */
tbox_font_glyph_bitmap tbox_font_rasterize_glyph_stroke(tbox_font_face *face, uint32_t glyph_id, double width);

/* One positioned glyph of a shaped text run (docs/09-texto-e-fontes.md,
 * "Do texto aos glifos"). Produced by Layout, carried by a TEXT_RUN paint
 * op, painted by Output as is. */
/* How a glyph's bitmap is turned before it is drawn at (x, y), for
 * vertical text laid out in a rotated or transposed frame
 * (docs/09-texto-e-fontes.md, "Escrita vertical"): a bitmap pixel at
 * (bx, by) from the pen lands at (x, y) + O(scale * bx, by). */
typedef enum tbox_glyph_orient {
    TBOX_GLYPH_ORIENT_NONE,       /* (bx, by) */
    TBOX_GLYPH_ORIENT_ROTATE_CCW, /* (by, -bx) */
    TBOX_GLYPH_ORIENT_TRANSPOSE,  /* (by, bx) */
    TBOX_GLYPH_ORIENT_FLIP,       /* (bx, -by) */
} tbox_glyph_orient;

typedef struct tbox_glyph {
    uint32_t id;      /* glyph index in the run's face */
    uint32_t cluster; /* byte offset, in the run's text, of the source character */
    double x, y;      /* pen position relative to the run's origin and baseline */
    double advance;   /* advance including letter-spacing */
    unsigned char orient; /* tbox_glyph_orient; NONE for horizontal text */
    float scale;          /* horizontal squeeze before orienting (text-combine-upright); 0 is 1 */
    const tbox_font_face *font; /* NULL uses the run's face; otherwise this glyph's fallback face */
} tbox_glyph;

/* Backend-independent OpenType tags (four ASCII bytes, big endian). */
typedef struct tbox_font_feature {
    uint32_t tag, value;
} tbox_font_feature;

#define TBOX_FONT_MAX_FEATURE_SETTINGS 64
#define TBOX_FONT_MAX_FEATURES 96

/* Longest font-family list (or single name) the font cache and tbox_style
 * keep, NUL included; longer ones are truncated. */
#define TBOX_FONT_FAMILY_CAPACITY 192

typedef struct tbox_font_feature_settings {
    size_t count;
    tbox_font_feature items[TBOX_FONT_MAX_FEATURE_SETTINGS];
} tbox_font_feature_settings;

typedef struct tbox_font_shaping_options {
    size_t count;
    tbox_font_feature items[TBOX_FONT_MAX_FEATURES];
    uint32_t language; /* OpenType language tag, 0 = automatic */
    /* Vertical text (docs/09-texto-e-fontes.md, "Escrita vertical"): the
     * frame the line is laid out in and the text-orientation. Shaping then
     * gives upright glyphs a vertical advance and an orientation. */
    unsigned char vertical_frame;       /* tbox_font_vertical_frame */
    unsigned char vertical_orientation; /* tbox_font_vertical_orientation */
} tbox_font_shaping_options;

typedef enum tbox_font_vertical_frame {
    TBOX_FONT_VERTICAL_NONE,       /* horizontal, or a frame where every glyph stays sideways as shaped */
    TBOX_FONT_VERTICAL_ROTATED,    /* laid out turned 90 degrees clockwise (vertical-rl) */
    TBOX_FONT_VERTICAL_TRANSPOSED, /* laid out with x and y swapped (vertical-lr) */
} tbox_font_vertical_frame;

typedef enum tbox_font_vertical_orientation {
    TBOX_FONT_VERTICAL_MIXED,    /* CJK and similar upright, the rest sideways */
    TBOX_FONT_VERTICAL_UPRIGHT,  /* every glyph upright */
    TBOX_FONT_VERTICAL_SIDEWAYS, /* every glyph sideways */
    TBOX_FONT_VERTICAL_COMBINE,  /* text-combine-upright: the text squeezed into one upright 1em */
} tbox_font_vertical_orientation;

/* Opaque: owns one copy of each distinct font file it loaded faces from
 * (the regular and bold defaults, when given -- see "why two font sources"
 * below, in tbox_font_face_cache_create's doc comment -- and each family
 * resolved since) plus a vector of already-loaded tbox_font_face instances, keyed by (family, bold,
 * size_px), populated on demand. Why a cache and not just a second face:
 * tbox_font_face_load already bakes the pixel size into the load
 * (FT_Set_Pixel_Sizes) -- a loaded face can't be rescaled. Once font-size
 * varies per element (headings vs. body text, and whatever an author
 * declares), loading one face per (family, weight, size) combination on
 * demand, with a cache, is the only way to support that without re-parsing
 * the font file for every text box on every frame. Families other than the
 * default (empty) one are resolved on demand via the resolver callback
 * passed to tbox_font_face_cache_create -- see that function's doc comment.
 * Own lifetime (real _destroy, no caller arena) -- same pattern as
 * tbox_font_face itself: loaded once, persists across many frames, NOT
 * reset by tbox_context's frame arena. */
typedef struct tbox_font_face_cache tbox_font_face_cache;

/* Resolves an arbitrary font family (plus bold/italic) to the bytes of a
 * usable font file, on demand, for tbox_font_face_cache_get -- same success/
 * failure contract as tbox_font_source_resolve: on success, writes the font
 * data's address and size to *out_data / *out_size (both non-NULL) and
 * returns true; on failure, returns false and leaves *out_data / *out_size
 * untouched. `userdata` is whatever opaque pointer was passed alongside this
 * function to tbox_font_face_cache_create, unused by the cache itself.
 * `query` is valid only during the call.
 * Deliberately a callback rather than this header (or tbox_font_face_cache.c)
 * calling a specific backend such as tbox_font_source_fontconfig_* directly:
 * it keeps src/font/tbox_font_face_cache.c free of any dependency on a
 * specific backend, same as it is today -- the Application layer is the one
 * that knows Fontconfig exists and supplies a resolver built on top of it
 * (see docs/dev/historico.md's "v12 -- CSS font-family" -> "Escopo"). The returned
 * pointer's lifetime follows whatever the backing tbox_font_source behind
 * this callback documents (e.g. tbox_font_source_resolve's own aliasing
 * rules) -- tbox_font_face_cache_get copies the bytes into its own arena
 * immediately, so the caller of this typedef's implementation need not keep
 * them valid past the call.
 * `*out_release` is NULL on entry. A resolver whose bytes only need to live
 * until the cache has copied them (a source holding the file it read, for
 * instance) may set it: after a successful resolve the cache copies the
 * bytes (or finds an equal copy it already has) and then calls
 * `(*out_release)(userdata)` exactly once -- e.g. to call
 * tbox_font_source_release. Not called when the resolver returns false. */
typedef void (*tbox_font_resolver_release_fn)(void *userdata);
typedef bool (*tbox_font_resolver_fn)(void *userdata, const tbox_font_query *query, const void **out_data, size_t *out_size, tbox_font_resolver_release_fn *out_release);

/* Copies regular_data/bold_data into memory the cache owns -- the caller's
 * buffers need not outlive this call. The cache keeps ONE copy per distinct
 * font file: equal bytes (regular == bold, a resolved family or a
 * registered @font-face that is the same file) share it, and every face the
 * cache loads, at any size_px, reads that copy in place instead of making
 * its own (unlike a bare tbox_font_face_load, which copies). Why two already-resolved byte blobs, rather than
 * this function resolving a tbox_font_query itself: tbox_font_source_resolve's
 * contract documents that its returned pointer stays valid only until the
 * NEXT resolve() call on that SAME source -- resolving {bold:false} and then
 * {bold:true} on one source would invalidate the first result before the
 * caller could hand both to this function. Building the cache is therefore
 * the caller's job (the Application layer): create two
 * tbox_font_source_fontconfig instances, one per query, resolve each exactly
 * once, and pass both (data, size) pairs here -- this cache only receives
 * bytes already in hand, it never touches tbox_font_source itself.
 * regular_data and bold_data may also be NULL (with size 0): the default
 * family is then resolved on demand through `resolver` like any other
 * (with an empty family, which a Fontconfig resolver maps to "serif"), so
 * a document that names its own fonts never loads the default at all. This
 * is what tbox_app does. With no resolver, or one that fails, the default
 * family then has no face (tbox_font_face_cache_get returns NULL).
 * `resolver`/`resolver_userdata` are stored on the cache and used by
 * tbox_font_face_cache_get to resolve any family OTHER than the default
 * (empty) one, the first time that (family, bold) combination is requested
 * -- see tbox_font_face_cache_get's doc comment. `resolver` may be NULL
 * (e.g. a test build with no backend available): any non-default family
 * then always fails to resolve, same failure contract
 * tbox_font_face_cache_get already has for a load failure.
 * `resolver_destroy` (may be NULL) releases `resolver_userdata` in
 * tbox_font_face_cache_destroy (see <tbox/callback.h>). Returns NULL only
 * on allocation failure, in which case resolver_destroy is not called. */
tbox_font_face_cache *tbox_font_face_cache_create(const void *regular_data, size_t regular_size, const void *bold_data, size_t bold_size, tbox_font_resolver_fn resolver, void *resolver_userdata, tbox_destroy_notify resolver_destroy);

/* Frees every tbox_font_face this cache loaded, plus the cache's own copied
 * byte buffers and the cache struct itself. A no-op if cache == NULL. */
void tbox_font_face_cache_destroy(tbox_font_face_cache *cache);

/* Registers a document font from bytes (for @font-face). The cache copies
 * them (or reuses its copy of identical bytes) and prefers the latest matching family/weight/style over its resolver. */
bool tbox_font_face_cache_register(tbox_font_face_cache *cache, tbox_string_view family, int weight, bool italic, const void *data, size_t size);

/* Looks up (family, bold, italic, size_px) in the cache; on a miss, loads
 * a face over the cache's copy of the font bytes and stores the result before returning it
 * -- same arena/malloc-backed vector-plus-linear-scan idiom already used by
 * tbox_style_table and v1's click-handler table, just with lazy loading
 * instead of everything pre-populated up front.
 *
 * `family.size == 0` (the empty/default family) with `italic == false` uses
 * the bytes given to tbox_font_face_cache_create (regular_data/bold_data)
 * directly -- the fast path this function has always had, no resolver call.
 * `family.size == 0` with `italic == true`  does NOT take that
 * fast path -- regular_data/bold_data have no italic variant of their own --
 * and instead resolves on demand exactly like any other family (see below),
 * with `family` passed to the resolver unchanged: a resolver backed by
 * Fontconfig already substitutes "sans-serif" for an empty family (see
 * tbox_font_source_fontconfig_family_cstr), the same substitution
 * regular_data/bold_data's own eager bootstrap already relies on, so this
 * needs no help from the caller. Any family (default-with-italic, or any
 * other name) is resolved on demand, once per (family, bold, italic) triple
 * no matter how many distinct size_px values are later requested for it: the
 * first time (family, bold, italic) is seen, this function checks its
 * internal family_blobs cache first, and only calls `cache`'s resolver (see
 * tbox_font_resolver_fn/tbox_font_face_cache_create) if that triple hasn't
 * been resolved before. A resolver's successful result is copied into the
 * cache's own memory and kept in family_blobs, reused by any later size_px
 * for that same (family, bold, italic) without calling the resolver again.
 * If the resolver is NULL, or it (or tbox_font_face_load) fails, nothing is
 * cached, so a later retry with the same parameters tries again rather than
 * being permanently stuck (this includes a default-family italic request on
 * a cache with no resolver configured: it now returns NULL rather than
 * silently falling back to a non-italic face). The returned pointer stays
 * valid for `cache`'s whole lifetime (never invalidated by later calls to
 * this function, unlike the aliasing warning on tbox_font_rasterize_glyph's
 * return value). */
const tbox_font_face *tbox_font_face_cache_get(tbox_font_face_cache *cache, tbox_string_view family, bool bold, bool italic, double size_px);

/* tbox_font_face_cache_get with a numeric weight (1..1000) and a stretch
 * percentage instead of the bold flag. The default family's preloaded
 * regular/bold bytes serve weights 400/700 at normal stretch; any other
 * combination goes through the resolver, falling back to the closest
 * preloaded face (bold from 600 up) when there is none or it fails.
 * tbox_font_face_cache_get(..., bold, ...) is this with weight 700/400 and
 * stretch 100. */
const tbox_font_face *tbox_font_face_cache_get_styled(tbox_font_face_cache *cache, tbox_string_view family, int weight, double stretch, bool italic, double size_px);

/* tbox_font_face_cache_get_styled with kerning on or off (a separate face
 * per setting); get_styled and get are this with kerning on, CSS's
 * default (`font-kerning: auto`). */
const tbox_font_face *tbox_font_face_cache_get_kerned(tbox_font_face_cache *cache, tbox_string_view family, int weight, double stretch, bool italic, double size_px, bool kerning);

/* Immutable shaping options are copied into a separate cached face. NULL
 * options selects the default. Counts must not exceed TBOX_FONT_MAX_FEATURES.
 * Simple shaping retains the cache distinction but ignores these options. */
const tbox_font_face *tbox_font_face_cache_get_shaped(tbox_font_face_cache *cache, tbox_string_view family, int weight, double stretch, bool italic, double size_px, bool kerning, const tbox_font_shaping_options *options);

#ifdef __cplusplus
}
#endif

#endif /* TBOX_FONT_H */
