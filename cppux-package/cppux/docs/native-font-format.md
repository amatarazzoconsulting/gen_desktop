# CPPUX native font binary format — CXFONT version 1

Extension: `.cxf`. All integers are **little-endian**, with no alignment,
padding, native structs, compression, embedded executable code, pointers or
platform-specific fields. Unsigned values are u32 unless specified.
Signed pixel metrics are i32 **26.6 fixed point** (value / 64). Source glyph
IDs are retained, not renumbered. Strings are UTF-8 bytes without a NUL.

## Header

| Order | Bytes | Field |
|---|---:|---|
| 1 | 8 | Magic bytes `43 58 46 4f 4e 54 0d 0a` (`CXFONT\r\n`) |
| 2 | 4 | Version, exactly 1 |
| 3 | 4 | Family name byte length (1–4096) |
| 4 | 4 | Strike count (1–64) |
| 5 | variable | Family name |
| 6 | variable | Strikes in strictly increasing pixel-size order |

## Each strike

Five u32 fields: pixel size (1–512), atlas width, atlas height, glyph count,
kerning-pair count. Atlas dimensions: 1–8192 each. Glyph count: 1–65536;
kerning count: 0–1048576. Converter has a stricter 4096-codepoint selection
limit for predictable conversion cost.

Then 13 signed fixed-point metrics, in this exact order:
units_per_em (font design units, not scaled pixels), ascender, descender
(normally negative), line_gap, x_height, cap_height, underline_pos,
underline_thickness, strikeout_pos, strikeout_thickness, space_advance,
avg_advance, max_advance. Then one u32 fixed_pitch flag (0 or 1).
These form 56 bytes after the five strike fields.

Then `glyph_count` records, **56 bytes each**, sorted strictly by Unicode
codepoint:

| Fields in order | Encoding |
|---|---|
| Unicode scalar, nonzero source glyph ID | 2 × u32 |
| Atlas x, y, width, height | 4 × u32 |
| advance_x, advance_y, bearing_x, bearing_y, width, height | 6 × i32 fixed |
| Raster bearing_x, raster bearing_y | 2 × i32 fixed |

Metrics use an upward-positive y axis relative to the baseline; raster
bearings locate the bitmap's left/top. The rectangle must lie within the
atlas. Empty glyph bitmaps (e.g. space) are valid and still carry advances.
Multiple codepoints may map to one glyph ID; the converter writes identical
metrics/bitmap for those IDs. All strikes must have identical codepoint/ID
mapping. Glyph zero is not stored; missing coverage goes through the existing
fallback chain.

Then `kerning_count` records, **12 bytes each**: left ID (u32), right ID (u32),
horizontal adjustment (i32 fixed). Both glyphs must exist. Duplicate pairs are
invalid. Zero adjustments are omitted. Values come from FreeType legacy
`FT_KERNING_UNFITTED`, not GPOS shaping.

Finally `atlas_width * atlas_height` bytes: row-major, top-down,
tightly packed **A8 coverage** (0 transparent, 255 opaque).
The next strike starts immediately. EOF must follow the last atlas.

## Validation and runtime behavior

The loader rejects unknown versions, lengths over 128 MiB, truncated tables,
out-of-atlas rectangles, invalid Unicode, bad counts/dimensions, inconsistent
strike coverage, invalid metrics, zero glyph IDs, missing kerning glyphs,
duplicate pairs and trailing data. Length/count multiplication is checked in
64-bit before consuming/allocating records. This format is not an authenticity
mechanism; distribute font assets through the application's normal trusted
asset channel.

At exact sizes, metrics round-trip to 1/64 px and zero-phase A8 pixels are
unchanged. For other sizes, nearest-strike metrics scale linearly; atlas pixels
are bilinearly resampled with transparent edges. Raster uses
`font_size_px * device_scale`; layout uses logical pixels. Subpixel phase
translates the sampled coverage. Gamma and mono threshold are applied after
sampling. Quality outside the supplied strike range is intentionally limited.
Runtime is dependency-free C++17; generation uses FreeType only.

X11 already presents the software BGRA framebuffer with XPutImage; it does
not draw fonts via X server text calls. Native fonts therefore enter through
the existing font_manager → layout → painter → surface path, with no X11
font changes. Future Wayland/WM consumers can use the same path.
