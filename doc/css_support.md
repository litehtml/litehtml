# CSS support

## Table of contents

- [CSS math values](#css-math-values)
- [CSS-wide keywords](#css-wide-keywords)
- [Quirks-mode lengths](#quirks-mode-lengths)
- [Properties](#properties)
  - [Summary](#summary)
  - [Box model & layout](#box-model--layout)
  - [Background](#background)
  - [Masking](#masking)
  - [Border](#border)
  - [Text & font](#text--font)
  - [List](#list)
  - [Flexbox](#flexbox)
  - [Grid](#grid)
  - [Multi-column](#multi-column)
  - [Table](#table)
  - [Generated content & counters](#generated-content--counters)
  - [UI & misc](#ui--misc)
  - [Inline SVG](#inline-svg)
  - [HTML `<canvas>`](#html-canvas)
  - [HTML `<iframe>`](#html-iframe)
- [Selectors](#selectors)
  - [Type & universal selectors](#type--universal-selectors)
  - [ID & class selectors](#id--class-selectors)
  - [Attribute selectors](#attribute-selectors)
  - [Combinators](#combinators)
  - [Selector lists & specificity](#selector-lists--specificity)
  - [Test coverage](#test-coverage)
- [Selectors: pseudo-classes & pseudo-elements](#selectors-pseudo-classes--pseudo-elements)
  - [Pseudo-classes that actually match](#pseudo-classes-that-actually-match)
  - [Recognized by the parser but never match](#recognized-by-the-parser-but-never-match)
  - [Pseudo-elements](#pseudo-elements)
  - [Test coverage](#test-coverage-1)
- [CSS nesting](#css-nesting)
- [At-rules](#at-rules)
- [Media queries](#media-queries)
  - [Media types](#media-types)
  - [Media features](#media-features)
  - [Syntax](#syntax)
  - [Not supported](#not-supported)
  - [Test coverage](#test-coverage-2)

---

This document describes litehtml's CSS support: which CSS properties, selectors, CSS nesting,
at-rules, and media queries are recognized, and how well each one is *actually* supported at render
time.
"Recognized" (the parser reads and stores a value) is **not** the same as "supported" (the value
changes the rendered output). Support claims describe observable effects, not parser acceptance
alone; they are based on rendering probes where appropriate and stylesheet-processing behavior for
at-rules.

Status legend used throughout:

- ✅ **Supported** — parsed, computed and applied; confirmed to change the rendered output.
- ⚠️ **Partial** — works for some values/contexts, or deviates from the CSS spec.
- ❌ **Not supported** — parsed (recognized) but has no effect, or the value is not recognized.

> Test files listed are **active** tests (no leading `-` in the filename). Files/directories with a
> leading `-` and the `support/` directories are ignored by the test runner. Links point to the
> [`litehtml/litehtml-tests`](https://github.com/litehtml/litehtml-tests) repository,
> branch `main`.

---

## CSS math values

`calc()`, `min()`, `max()`, and `clamp()` are supported in the engine's existing
length/percentage properties, including shorthands, font size, line height,
background positions/sizes, length-valued gradient stops, Flexbox basis/gaps,
and Grid track sizes/gaps. Functions can nest and use existing `var()` substitution
and fallbacks.

- Arithmetic supports `+`, `-`, `*`, `/`, parentheses, and typed unit
  cancellation: for example, `calc(100vw / 20px * 1em)`. The final type must
  match the property; `width: calc(10px / 2px)` and `width: calc(0)` are invalid.
- Supported length units remain `px`, `in`, `cm`, `mm`, `pt`, `pc`, `em`, `rem`,
  `ex`, `ch`, `lh`, `rlh`, `vw`, `vh`, `vmin`, and `vmax`, plus percentages and
  numbers where allowed (for example, unitless `line-height`). `lh` resolves
  against the element's computed line-height and `rlh` against the root element's
  computed line-height; unresolved `lh`/`rlh` values fall back to the font size.
- Binary `+` and `-` require whitespace on both sides. Comments alone do not
  satisfy that requirement.
- Percentages remain deferred until their property's reference size is
  available. This includes percentage-dependent comparisons and ratios.
  Percentage-dependent sizing retains the engine's existing intrinsic-size
  and indefinite containing-block behavior.
- Non-negative property restrictions apply to the final calculation, not its
  individual operands. Negative margins and offsets remain allowed.
- `min()` and `max()` require at least one compatible argument. `clamp()` has
  three arguments, allows `none` for either bound, and gives the minimum bound
  priority if it exceeds the maximum.
- Calculation constants `e`, `pi`, `infinity`, `-infinity`, and `NaN` are
  recognized. IEEE arithmetic is retained inside expressions. At the outer
  calculation boundary, NaN becomes zero and infinities are range-clamped.
  Calculated pixel values are limited to +/-16,777,215 pixels so they remain
  finite and within integer geometry limits; non-negative properties use zero
  as the lower bound.
- Math expression nesting/tree depth is limited to 128.
- `var()` substitution preserves declaration order: a later longhand still overrides the value
  that came from an earlier shorthand, for example
  `border: var(--bw) solid; border-color: var(--bc)`.

This support does not add new CSS units or properties, calculations in colors
or angles, or calculations in numeric-only properties such as `z-index`,
`flex-grow`, and `font-weight`. Media-query feature values retain their
existing literal-only parsing. Other math functions are not supported.

Local coverage is provided by `tests/css_math_test.cpp`, enabled with
`LITEHTML_BUILD_UNIT_TESTS`. It checks parsing and measured output across
multiple percentage bases, fonts, backgrounds/gradients, Flexbox, Grid, and
tables. The separate rendering suite remains the golden-image regression check.

---

## CSS-wide keywords

`inherit` is supported for every supported property and expands shorthands to their longhands.
`initial` and `unset` are also supported for every supported longhand or shorthand:
`initial` resets to the property's initial value, while `unset` inherits for inherited
properties and resets to the initial value for non-inherited properties. Declarations
participate in the cascade like any others, so a later `initial`/`unset` overrides an
earlier declaration, including a value set by an earlier media-query rule. Custom
properties keep their separate semantics (`--x: initial` is the guaranteed-invalid value).

Shorthands that already expanded CSS-wide keywords to concrete initial values (for
example Grid) keep that behavior. `revert` and `revert-layer` are not implemented as
cascade-origin rollbacks.

Coverage: `tests/inner_test.cpp` and `tests/reflow_test.cpp` cover marker parsing and
computed/layout results; `render/css-wide-keywords.htm` and
`render/flex/flex-basis-unset.htm` cover rendered reset behavior.

---

## Quirks-mode lengths

In `quirks_mode`, a top-level unitless number in a supported length property is interpreted as
pixels (CSS Values 4 "Quirky Lengths"). This applies to `width`, `height`, `min-width`,
`min-height`, `max-width`, `max-height`, `margin` and its longhands, `padding` and its longhands,
`top`, `right`, `bottom`, `left`, `border-width` and the side widths, `border-spacing`, `font-size`,
`text-indent`, `vertical-align`, and `background-position`. For example, `width: 350` is treated as
`350px` and `margin: 10 0` as `10px 0px`. Numbers inside functions such as `calc()` are unaffected,
and shorthands not listed by the spec (`background`, `border`, `font`) are not rewritten.
No-quirks and limited-quirks modes are unaffected.

---

## Properties

### Summary

| Property | Status | Values (supported count) | Tests |
|---|---|---|---|
| `display` | ⚠️ | includes `contents`, `grid` and `inline-grid` | ~45 |
| `position` | ⚠️ | 4 + `sticky` (layout only) | ~290 |
| `float` | ✅ | 3 | ~170 |
| `clear` | ✅ | 4 | ~35 |
| `width` / `height` | ✅ | `auto` + length/% + intrinsic sizes | ~1100 |
| `min-width` / `min-height` | ✅ | `auto` + length/% + intrinsic sizes | ~170 |
| `max-width` / `max-height` | ✅ | `none` + length/% + intrinsic sizes | ~180 |
| `aspect-ratio` | ⚠️ | `auto`, `<ratio>`, and `auto <ratio>`; replaced and non-replaced boxes | aspect-ratio tests |
| `margin` (+ `-top/-right/-bottom/-left`) | ✅ | `auto` + length/% | ~250 |
| `padding` (+ `-top/-right/-bottom/-left`) | ✅ | length/% | ~300 |
| logical `padding`/`margin`/`inset`/`border`/size properties | ✅ | `-inline`/`-block` mappings (horizontal-tb, LTR/RTL) | logical-properties.htm, direction-logical.htm |
| `direction` | ⚠️ | inherited `ltr` / `rtl` for tables, flex, grid, logical properties, RTL line ordering and run direction passed to the container | rtl-before-after.htm, rtl-inline-boxes.htm |
| `box-sizing` | ✅ | 2 | 1 |
| `z-index` | ✅ | `auto` + integer | ~37 |
| `opacity` | ✅ | number / percentage, computed value clamped to `[0,1]` | opacity tests |
| `mix-blend-mode` | ⚠️ | 18 keywords; non-normal creates a stacking context | stacking context tests |
| `transform` | ⚠️ | 2D translate/rotate/scale/skew/matrix functions; see below | transform tests |
| `transform-origin` | ⚠️ | 1–2 keywords / length-percentage; see below | transform-origin tests |
| `top` / `right` / `bottom` / `left` | ✅ | `auto` + length/% | — |
| `overflow`, `overflow-x`, `overflow-y` | ⚠️ | 5 keywords + `overlay` alias; overlay scrollbars | ~30 |
| `scrollbar-color` | ✅ | `auto` + `<color>{2}` (thumb, track) | scrollbar tests |
| `-litehtml-thin-width` | ✅ | `<length>` in `px` (thin overlay bar width) | scrollbar tests |
| `-litehtml-default-width` | ✅ | `<length>` in `px` (overlay bar width with a track) | scrollbar tests |
| `visibility` | ⚠️ | 3 | ~16 |
| `pointer-events` | ⚠️ | 10 keywords; inherited; hit testing only (`none` disables the element as a target) | pointer-events tests |
| `vertical-align` | ✅ | 8 keywords + `<length-percentage>` | ~52 |
| `background` (+ longhands) | ⚠️ | see below | ~500 |
| `object-fit` | ✅ | 5 replacing-content values | object-fit tests |
| `object-position` | ⚠️ | 1–2-value `<position>` keywords/lengths/percentages | object-fit tests |
| `mask` (+ longhands) | ⚠️ | see below | 11 |
| `border` (+ longhands) | ✅ | see below | ~1200 |
| `border-radius` | ✅ | length/% (1–4 / 1–4) | 0 |
| `border-collapse` | ✅ | 2 | ~14 |
| `border-spacing` | ✅ | length{1,2} | ~53 |
| `table-layout` | ✅ | 2 | fixed-table-layout tests |
| `empty-cells` | ✅ | 2 | empty-cells tests |
| `outline` (+ `outline-width/style/color/offset`) | ✅ | see below | ~15 |
| `box-shadow` (+ `box-shadow-color/offset/blur/spread/position`) | ✅ | see below | box-shadow tests |
| `text-shadow` | ✅ | see below | text-shadow tests |
| `box-decoration-break` | ⚠️ | `slice`, `clone` (line and column breaks) | inline-background / decoration-break tests |
| `color` | ✅ | any color | ~950 |
| `fill` | ✅ | `<color>`, `none`, `url()` (inherited; inline `<svg>`) | svg tests |
| `font` (+ `font-family/-size/-style/-weight`) | ✅ | see below | ~225 |
| `font-variant` | ❌ | 2 | — |
| `line-height` | ✅ | `normal` + number/length/% | ~89 |
| `text-align` | ✅ | 6 (`start`/`end` resolve from `direction`) | ~19 |
| `text-overflow` | ⚠️ | `clip`, `ellipsis` (LTR lines only; see below) | inline layout tests |
| `text-indent` | ✅ | length/% | ~77 |
| `text-transform` | ✅ | 4 | ~25 |
| `white-space` | ✅ | 5 | ~97 |
| `overflow-wrap` / `word-wrap` | ✅ | 3 (`normal`, `break-word`, `anywhere`) | inline layout tests |
| `word-break` | ✅ | 4 (`normal`, `break-all`, `keep-all`, `break-word`) | inline layout tests |
| `text-decoration` (+ longhands) | ✅ | see below | ~119 |
| `text-emphasis` (+ longhands) | ❌ | — | 0 |
| `list-style` (+ longhands) | ✅ | see below | ~72 |
| `flex` (+ longhands) | ✅ | see below | ~350 |
| `grid` (+ longhands) | ⚠️ | partial; see [Grid](#grid) | Grid tests |
| `gap` / `row-gap` / `column-gap` (incl. legacy `grid-*` aliases) | ⚠️ | [Flexbox](#flexbox), [Grid](#grid) and [Multi-column](#multi-column) | Flex, Grid and multicol tests |
| `columns` (+ `column-count`, `column-width`, `column-fill`) | ⚠️ | see [Multi-column](#multi-column) | css-multicol tests |
| `column-rule` (+ `-width`, `-style`, `-color`), `column-span` | ⚠️ | see [Multi-column](#multi-column) | css-multicol tests |
| `caption-side` | ✅ | 2 | ~6 |
| `content` | ✅ | see below | ~240 |
| `quotes` | ✅ | `auto` / `none` / `[<string> <string>]+` (inherited) | quotes tests |
| `counter-reset` / `counter-increment` | ✅ | — | ~240 |
| `cursor` | ⚠️ | any | ~10 |
| `appearance` | ✅ | `auto` (initial), `none` | appearance tests |
| `container-type` | ❌ | 4, parsed but unused (no container queries) | — |

Properties **not recognized at all** (silently ignored by the parser): `letter-spacing`, `word-spacing`,
`unicode-bidi`,
`transition`, `animation`, `filter`, `clip-path`,
`perspective`, `transform-style`, `transform-box`, `backface-visibility` …
(everything else not listed above).

---

### Box model & layout

#### `display`
⚠️ Partial — Grid and Flexbox are supported, but some modern layout values are not recognized.

Supported values: `none`, `block`, `inline`, `inline-block`, `inline-table`, `list-item`,
`table`, `table-caption`, `table-cell`, `table-column`, `table-column-group`,
`table-footer-group`, `table-header-group`, `table-row`, `table-row-group`, `inline-text`,
`flex`, `inline-flex`, `grid`, `inline-grid`, `contents`.

- `inline-text` is an internal value used for text nodes.
- `contents` removes the element's box while preserving DOM ancestry and inherited styles. On the
  root it computes to `block`; on replaced and certain unusual elements it computes to `none`.
- **Not supported:** `ruby`, `inline ruby`, `flow-root`.
  An unrecognized value is silently dropped, so the element falls back to its default display.
- An inline box containing an in-flow block-level box is broken around it (CSS 2.1 §9.2.1.1):
  the generated fragments keep only the outer horizontal borders, padding and margins (the first
  fragment keeps the start edge and the last keeps the end edge), and a relative translation on the
  inline box also translates the contained block box.

Tests: [flex/display-flex-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/display-flex-001.htm),
[flex/flexbox_display.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_display.htm),
[flex/flexbox_stf-inline-block.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_stf-inline-block.htm),
[css21/inline-box-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/inline-box-001.htm),
[css21/inline-box-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/inline-box-002.htm).

#### `position`
✅ Supported — `static`, `relative`, `absolute`, `fixed`.

⚠️ Partial support — `sticky` is recognized as an in-flow positioned box: it establishes a
containing block for absolutely positioned descendants and creates a stacking context. Scroll-time
sticky offsets and clamping are not implemented.

Absolutely and fixed positioned children are out of flow: they do not make a block container with
inline content establish a block formatting context or wrap its inline siblings in anonymous blocks.
They also do not split a positioned inline ancestor; that inline establishes the containing block with
the padding edges of its first and last inline fragments (CSS 2.1 §10.1).

Viewport-fixed boxes and their descendants do not contribute to the document's or an ancestor's
scrollable overflow; they remain laid out and painted relative to the viewport. A fixed box contained
by a transformed ancestor behaves like an absolutely positioned box in that ancestor and still
contributes to overflow.

When the offsets in the inline axis or block axis are `auto`, the box uses its static position.
An inline-level box (based on the display value before position blockification) starts at the
current inline position on the top of its line box, honoring `text-align` and RTL; a block-level
box starts on the next line. The line box is finalized before the static position is resolved, so
the static position does not depend on an unfinished line height. In RTL a block-level
out-of-flow box starts at its block container's content right edge, including when the container
has no in-flow line boxes.

For an absolutely positioned child of a grid container, when both insets on an axis are `auto`,
the child's margin box is aligned within the grid's static-position rectangle using `align-self`
and `justify-self` (falling back to the container's `align-items` and `justify-items`). The
static-position rectangle is the grid area resolved from the child's grid-placement properties
when the grid container establishes its containing block, and the grid container's content box
otherwise. An absolutely positioned descendant that is not a direct grid child instead uses its
parent block's content box for its static position, while grid-placement properties still
establish its containing block; in RTL an all-auto inline size is shrink-to-fit from that static
right edge. On the inline axis, `left` and `right` align to the physical left and right edges
regardless of `direction`.

An auto block size is resolved at the box's final inline size. Opposing inline insets
(`left` and `right`) can therefore change the auto height of an absolutely positioned box; when
`top` is `auto` and `bottom` is definite, `top` is solved from that final height. When both `top`
and `bottom` are definite, `height:auto` fills the remaining block space for a normal or
`stretch` alignment; a direct child of a grid container with any other `align-self` shrink-wraps
to its content and is aligned inside the inset-modified containing block (`baseline` maps to the
start edge, `last baseline` to the end edge). The same rule applies to `justify-self` with
opposing `left`/`right` insets; auto margins absorb the free space before alignment.

Tests: [fixed-descendant-pr485.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/fixed-descendant-pr485.htm),
[fixed-scroll-pr485.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/fixed-scroll-pr485.htm),
[fixed-offscreen-subtree.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/fixed-offscreen-subtree.htm),
[abspos-auto-height-opposing-insets.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/abspos-auto-height-opposing-insets.htm),
[mdn-nav-menu-auto-height.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/mdn-nav-menu-auto-height.htm),
[flex/abspos-autopos-htb-ltr.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/abspos-autopos-htb-ltr.htm),
[sticky-containing-block.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/sticky-containing-block.htm),
[sticky-stacking-context.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/sticky-stacking-context.htm),
[abspos-inline-static-position.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/abspos-inline-static-position.htm),
[css21/abspos-inline-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/abspos-inline-001.htm),
[inline-out-of-flow-percentage-height.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/inline-out-of-flow-percentage-height.htm),
[css21/containing-block-017.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/containing-block-017.htm),
[css21/containing-block-031.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/containing-block-031.htm),
[css-grid/abspos/grid-abspos-staticpos-align-self-self-end.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/abspos/grid-abspos-staticpos-align-self-self-end.html),
[css-grid/abspos/grid-abspos-staticpos-justify-self-001.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/abspos/grid-abspos-staticpos-justify-self-001.html),
[css-grid/abspos/descendant-static-position-002.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/abspos/descendant-static-position-002.html).

#### `transform`

Partial support for [CSS Transforms Level 1](https://drafts.csswg.org/css-transforms-1/): `none` or a
list of 2D transform functions:

- `translate(<length-percentage>[, <length-percentage>])`,
  `translateX(<length-percentage>)`, `translateY(<length-percentage>)`, and
  `translate3d(<length-percentage>, <length-percentage>, <length>)`. The z coordinate of
  `translate3d()` is parsed and ignored. Percentages refer to the element's border-box
  width/height, excluding margins.
- `rotate(<angle>)` and `rotateZ(<angle>)`. Angles accept `deg`, `rad`, `grad`, `turn`, and a
  unitless zero.
- `scale(<number-percentage>[, <number-percentage>])`, `scaleX(<number-percentage>)`, and
  `scaleY(<number-percentage>)`. Percentage factors are divided by 100.
- `skew(<angle>[, <angle>])`, `skewX(<angle>)`, and `skewY(<angle>)`.
- `matrix(<number>, <number>, <number>, <number>, <number>, <number>)`.

Function names are case-insensitive. Functions are composed left to right into one affine matrix.
Length and percentage values (in the `translate*` functions and in `transform-origin`) use the
normal length-value machinery, including relative units and CSS math; `var()` works whenever it
resolves to a supported token. Angle and scale arguments are plain numbers or dimensions and do not
accept `calc()`. A declaration with more than 32 functions is ignored.

A non-`none` transform creates a stacking context and a containing block for absolute/fixed
descendants. A list containing only `translate*` functions is applied after layout: sibling
positions are preserved while painting, clipping, hit targets, and descendants move with the
element. A list containing any other function is instead painted through the container's
`push_transform()`/`pop_transform()` hooks with the composed matrix; layout and hit testing keep
using the untransformed box, and redraw culling is disabled for that element's subtree. The point a
non-translation transform maps around is selected with [`transform-origin`](#transform-origin).

Overflow clipping is applied in the coordinate space of the box that establishes it: a transformed
descendant is cropped by an ancestor's `overflow:hidden` box without its rotate/scale distorting the
clip, and an `overflow:hidden` element that is itself transformed has its clip follow its transform.
Nested transformed clipping ancestors compose without including descendant transforms.

Scrollable overflow follows the translated box at a transform boundary. An out-of-flow
(`position: absolute` or `fixed`) transformed box contributes only its post-transform border box,
while an in-flow transformed box retains both its untransformed layout box and its translated box.
This matches browser behavior for a contained absolutely positioned transform inside an
`overflow-x: hidden` container (which computes `overflow-y: auto`).

Non-replaced inline boxes are not transformable. Internal table boxes and captions are not supported
by this implementation's atomic painting path; transform a wrapping block instead. A declaration
containing an unsupported or invalid function is ignored as a whole; supported functions in that
list are not applied partially. A transform whose composed matrix is degenerate (determinant close
to zero, for example `scale(0)`) is ignored and the element is painted untransformed.

3D functions other than `translate3d()` — `rotateX()`, `rotateY()`, `rotate3d()`, `scale3d()`,
`translateZ()`, `perspective()` — and `transform-style`, `transform-box`, `backface-visibility`,
and the independent `translate`/`rotate`/`scale` properties are not supported.

Tests: [transform-translate.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-translate.htm),
[transform-rotate.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-rotate.htm),
[transform-scale.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-scale.htm),
[transform-skew.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-skew.htm),
[transform-matrix.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-matrix.htm),
[transform-invalid.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-invalid.htm),
and [transform-stacking.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-stacking.htm);
translated hit testing and repeated/style-triggered layout are covered by `litehtml-stacking-tests`.

#### `transform-origin`

Partial support: one or two values select the origin of a non-translation transform. Keywords
`left`/`center`/`right` map to `0%`/`50%`/`100%` horizontally and `top`/`center`/`bottom` vertically;
the two keyword axes may appear in either order. A single keyword sets its own axis and leaves the
other at `center`, except `top`/`bottom`, which set the vertical axis. `<length-percentage>` values
are also accepted, and percentages refer to the element's border-box width/height, excluding
margins. The initial value is `50% 50%`; the property is not inherited, and `inherit`, `initial`,
and `unset` work as usual.

`transform-origin` only affects functions that rotate, scale, or skew around a point; `translate*`
functions ignore it because they do not map around an origin.

Not supported: a third z value (for example `left top 10px`) and `transform-box` selection. An
invalid value is ignored, so the next winning declaration (or the initial `50% 50%`) applies.

Tests: [transform-origin.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/transform-origin.htm).

#### `float`
✅ Supported — `none`, `left`, `right`.

Tests: [floats-min-width-01.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/floats-min-width-01.htm),
[float-break-pr485.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/float-break-pr485.htm),
[css21/floats-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/floats-001.htm).

#### `clear`
✅ Supported — `none`, `left`, `right`, `both`.

Tests: [css21/clear-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/clear-001.htm),
[flex/flexbox_item-clear.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_item-clear.htm).

#### `width`, `height`
✅ Supported — `auto` | `<length-percentage>` | `min-content` | `max-content` |
`fit-content` | `fit-content(<length-percentage>)`.

Intrinsic widths use the box's minimum and maximum content contributions. The `fit-content`
keyword uses the available width; `fit-content()` clamps its argument between those contributions
and resolves percentages against the containing width. For horizontal block layout, intrinsic
heights are content-based and measured at the used width. Intrinsic preferred heights remain
indefinite for descendant percentage heights. Some browsers do not accept `fit-content()` on
these properties, even though litehtml does.

Percentage heights of in-flow boxes use automatic sizing when their containing block's height is
indefinite. In quirks mode, eligible auto-height blocks can be skipped, but flex containers remain
boundaries. Definite percentage heights, including zero, are applied. In block and inline formatting
contexts, descendant percentage heights resolve against the containing block's content box, so a
`border-box` parent's padding and border are excluded.

On a table cell, `height` is a minimum row height: the row grows to the declared height but never
shrinks below the cell's content. This also applies to empty cells (their backgrounds and borders
are only drawn when `empty-cells` computes to `show`). A definite cell height is also the
percentage-height base for its content.

Tests: [table-1-width.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-1-width.htm),
[table-2-width.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-2-width.htm),
[css21/width-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/width-001.htm),
[css21/containing-block-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/containing-block-002.htm),
[css21/containing-block-005.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/containing-block-005.htm),
[flex/percentage-heights-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/percentage-heights-004.htm),
[intrinsic-sizing-width.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/intrinsic-sizing-width.htm),
[intrinsic-sizing-height.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/intrinsic-sizing-height.htm),
[box-sizing-content-height.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-sizing-content-height.htm).

#### `min-width`, `min-height`
✅ Supported — `auto` | `<length-percentage>` | `min-content` | `max-content` |
`fit-content` | `fit-content(<length-percentage>)`.

When an auto-height flex container has a `min-height`, the min-height determines the cross size
used by `align-content`/`align-items` and by stretched items, as in a definite height. In a
single-line flex container, the line's cross size is set to the container's definite inner cross
size or clamped to its computed min/max cross size before alignment, so `align-content:
flex-start` does not leave the line shorter than `min-height`.

Tests: [floats-min-width-01.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/floats-min-width-01.htm),
[css21/min-width-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/min-width-001.htm),
[css21/min-height-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/min-height-001.htm),
[flex-min-height-align.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex-min-height-align.htm),
[flex/flexbox-single-line-clamp-3.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-single-line-clamp-3.htm).

#### `max-width`, `max-height`
✅ Supported — `none` | `<length-percentage>` | `min-content` | `max-content` |
`fit-content` | `fit-content(<length-percentage>)`.

Tests: [css21/max-width-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/max-width-001.htm),
[css21/max-height-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/max-height-001.htm).

#### `aspect-ratio`
⚠️ Partial — supported on replaced elements (`<img>`, `<svg>`, `<input type="image">` and the
shared replaced-control path) and non-replaced block, inline-block, flex and grid boxes.
Supported values are `auto`, `<ratio>` (`<number>[/<number>]`), and `auto` combined with `<ratio>`
in either order. On replaced elements an explicit ratio overrides the natural image ratio for
automatic sizes and uses the box specified by `box-sizing`; `auto <ratio>` uses the natural ratio
when the content has one and the fallback ratio before decoding. Degenerate ratios fall back to
the natural ratio.

On non-replaced boxes the ratio transfers a definite width to an auto height (or a definite height
to an auto width), respecting `box-sizing` and min/max constraints. In row flex containers a
content-based `flex-basis` transfers the item's definite cross height — its specified `height`,
or the stretched `height: auto` of a single-line container with a definite cross size, clamped by
the item's definite min/max-height — through the ratio to the main size, replacing the content
width. For block and grid boxes with `overflow: visible` and `min-height: auto`, the content
height is an automatic minimum: a ratio-derived height grows to fit taller content before grid
alignment and final sizing. An explicit `min-height` or non-visible overflow keeps the
ratio-derived height.

Tests: `render/aspect-ratio/`, `render/flex/flex-aspect-ratio-01{9,20,21,22}.htm` and
`tests/reflow_test.cpp` in this repository.

#### `margin` (shorthand), `margin-top/right/bottom/left`
✅ Supported — `auto` | `<length-percentage>` (1–4 values).

Margins of internal table elements do not apply (CSS 2.1 §17.5), and the margins of a table cell's
content do not collapse through the cell; likewise the margins of an `inline-block`'s content stay
inside it (CSS 2.1 §8.3.1).

Adjoining vertical margins collapse per CSS 2.1 §8.3.1: the largest positive margin plus the most
negative one. Negative margins therefore deduct from an adjoining positive margin, and two negative
margins collapse to the most negative one. A parent without top/bottom border or padding collapses
its own negative vertical margins with its first and last children in the same way.

An empty block with zero vertical border/padding and zero height collapses its top and bottom margins
through its own border edges (§8.3.1). A collapsed-through first child joins the parent's top-margin
chain; leading empty blocks and out-of-flow boxes do not break that chain, so descendant top/bottom
margins propagate through nested empty blocks. Collapsed-through margins do not inflate the document
height or the space before following siblings.

Clearance clears past relevant floats per §9.5.2: a cleared box whose hypothetical top edge is above
a float gets clearance without collapsing its top margin with the parent or preceding sibling. A
cleared collapsed-through box still collapses its combined margins with following in-flow siblings
but not with the parent's bottom margin.

Tests: [css21/margin-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/margin-001.htm),
[css21/c411-vt-mrgn-000.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/c411-vt-mrgn-000.htm),
[flex/flex-container-margin.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-container-margin.htm),
[flex/flex-margin-no-collapse.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-margin-no-collapse.htm),
[table-cell-child-margin.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-cell-child-margin.htm),
[inline-block-child-margin.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/inline-block-child-margin.htm).

#### `padding` (shorthand), `padding-top/right/bottom/left`
✅ Supported — `<length-percentage>` (non-negative, 1–4 values).

Tests: [padding.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/padding.htm),
[css21/padding-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/padding-001.htm).

#### Logical properties (`padding-inline`, `margin-block`, `inset-inline`, `border-inline`, `inline-size`, ...)
✅ Supported for horizontal writing — `-inline-start` and `-inline-end` map to left and right in
LTR, and right and left in RTL. `-block-start` and `-block-end` map to top and bottom.

Covered:

- longhands and 1–2 value pair shorthands for `padding`, `margin` and `inset`
  (`padding-inline: 8px 16px`, `margin-block: 4px`);
- `border-inline` / `border-block` (a full border value applied to both sides) and
  `border-inline-start/end`, `border-block-start/end` plus their `-width`/`-style`/`-color` forms;
- `inline-size` / `block-size` and `min-`/`max-inline-size`, `min-`/`max-block-size`
  (aliases of `width` / `height` and the min/max sizes);
- the `inset` shorthand.

`var()` and `inherit` work for these properties; logical and physical declarations share the same
cascade, including declaration order and `!important`.

Tests: [logical-properties.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/logical-properties.htm).

#### `direction`
⚠️ Partially supported — `ltr` and `rtl` are inherited and control table columns, flex axes, grid
columns, logical inline properties, list marker placement (inside/outside), line item ordering
(UAX #9 levels 1/2) and horizontal scrolling in overflow elements. The resolved bidi direction of every
text run is passed to [draw_text](document_container.md#draw_text), so a shaping container orders
embedded runs and mirrors characters like a browser (`[`/`]` around RTL text, generated content
included). List marker text is shaped with the list item's direction as well, which reorders the
neutral counter suffix of ordered lists (`.1` instead of `1.` in RTL). Explicit `dir="ltr"` and
`dir="rtl"` HTML attributes are supported as presentational hints; author CSS overrides them. RTL
document viewport scrolling, `dir="auto"`, vertical writing modes and full character-level
bidirectional layout are not supported.

Tests: [rtl-before-after.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-before-after.htm),
[rtl-inline-boxes.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-inline-boxes.htm),
[rtl-list-markers.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-list-markers.htm),
[rtl-list-markers-inside.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-list-markers-inside.htm),
[rtl-list-markers-text.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-list-markers-text.htm).

#### `box-sizing`
✅ Supported — `content-box`, `border-box`.

A definite `border-box` height includes padding and borders; descendant percentage heights still
resolve against the box's content area. For example, a 100%-height child of a 32px `border-box`
button with 4px padding is 24px tall.

Tests: [flex-box-sizing.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex-box-sizing.htm),
[box-sizing-content-height.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-sizing-content-height.htm),
[segmented-control-vertical-centering.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/segmented-control-vertical-centering.htm).

#### `z-index`
✅ Supported — `auto` | `<integer>`.

Tests: [css21/z-index-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/z-index-001.htm),
[css21/z-index-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/z-index-002.htm).

#### `top`, `right`, `bottom`, `left`
✅ Supported — `auto` | `<length-percentage>` (offsets for positioned elements). Covered by the
`position`/`abspos` tests above.

#### `overflow`, `overflow-x`, `overflow-y`
⚠️ Partial — `visible`, `hidden`, `clip`, `scroll`, and `auto` (`overlay` is an alias for `auto`).

- `overflow` sets `overflow-x` then `overflow-y`. A single value sets both.
  If either axis is `hidden`, `scroll`, or `auto`, a `visible` value on the other axis computes to
  `auto`. Following the [CSS Overflow editor's draft](https://drafts.csswg.org/css-overflow-3/#overflow-control),
  `clip` stays non-scrollable when paired with a scrollable value.
- `clip` does not allow scrolling or establish a formatting context. Paired with `visible`, it
  clips only one axis, without rounding the clip. When applied to a table, overflow clips cells,
  rows, and part backgrounds, but not captions.
- `scroll` and `auto` allow wheel scrolling; `hidden` allows programmatic scrolling only.
  Element scrollports of `scroll`/`auto` elements paint overlay scrollbars: a thin thumb-only bar
  on each scrollable axis while the pointer is over the element, and a bar with a track on the
  axis whose scrollbar strip contains the pointer (or whose thumb is being dragged) while the
  other axis stays thin (see [scrollbar-color and the overlay-scrollbar properties](#scrollbar-color--litehtml-thin-width--litehtml-default-width)). The root is not an element scrollport.
  Root/body propagation to the viewport,
  `overflow-clip-margin`, and logical overflow longhands are not implemented.

Tests: `overflow-axes.htm`, `overflow-axes-wheel.htm`,
[css21/overflow-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/overflow-001.htm),
[css21/table-layout-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-layout-002.htm),
[flex/flexbox-overflow-horiz-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-overflow-horiz-001.htm).

#### `scrollbar-color`, `-litehtml-thin-width`, `-litehtml-default-width`
✅ Supported for the element overlay scrollbars, and all three are inherited.

- `scrollbar-color` accepts `auto` and the CSS Scrollbars Level 1 `<color>{2}` form, where the
  first color is the thumb color and the second is the track color. `auto` uses the container
  default colors (`#7f7f7f` thumb, `#c0c0c0` track; the same values are the defaults of the master
  stylesheet). `dark`/`light` are not supported.
- `-litehtml-thin-width` sets the width of the thin bar shown while the pointer is over the
  scrollable element. It accepts `<length>` in `px` only (a unitless zero is also accepted);
  other units and invalid values are ignored. The default is `4px`.
- `-litehtml-default-width` sets the width of the bar with a track shown while the pointer is over
  the scrollbar itself. Same syntax and the same fallback as `-litehtml-thin-width`; the default
  is `12px`.

Tests: `scrollbar/` in the test suite (`idle`, `thin`, `default`, `drag`, `color`, `thin-width`,
`default-width`, `axes`, `axes-default-vertical`, `axes-default-horizontal`, `rtl`, `wheel`).

#### `visibility`
⚠️ Partial — `visible`, `hidden`, `collapse`.

- `hidden` hides the element but keeps its space (verified).
- `collapse` is accepted but behaves like `hidden`; the CSS table-row collapse (removing the row
  like `display:none`) is **not** implemented (verified: a `collapse` row keeps its space while a
  `display:none` row is removed).

Tests: [flex/flexbox_visibility-collapse.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_visibility-collapse.htm),
[flex/flexbox_visibility-collapse-line-wrapping.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_visibility-collapse-line-wrapping.htm).

#### `pointer-events`
⚠️ Partial — `auto` (initial), `none` and the SVG keywords (`visiblePainted`, `visibleFill`,
`visibleStroke`, `visible`, `painted`, `fill`, `stroke`, `all`) are parsed, and the property is
inherited. Only `none` changes behavior: the element is skipped as a hit-test target (hover,
click/focus, cursor, text selection, tooltip and scrollbar/wheel target lookup), while its
descendants are still traversed so a child can restore `pointer-events: auto`. All other values
behave like `auto`. Painting and layout are unchanged.

Tests: `tests/pointer_events_test.cpp` and `render/pointer-events/` in the test suite.

#### `vertical-align`
✅ Supported — `baseline`, `sub`, `super`, `top`, `text-top`, `middle`, `bottom`, `text-bottom`, and
`<length-percentage>`.

The keywords are verified to change baseline/alignment. On an inline or inline-level box a
`<length-percentage>` raises it by the length (negative values lower it); percentages resolve
against the element's own line-height and `em` against its font. On table cells a length still
aligns at the baseline (CSS 2.1 17.5.3).

Tests: [table-cell-valign-block.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-cell-valign-block.htm),
[css21/vertical-align-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/vertical-align-004.htm),
[css21/table-valign-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-valign-002.htm).

---

### Background

`background` shorthand expands to: `background-color`, `background-image`,
`background-position(-x/-y)`, `background-repeat`, `background-attachment`, `background-size`,
`background-origin`, `background-clip`.

#### `background-color`
✅ Supported — any color. The CSS-wide `initial` and `unset` values reset it to transparent.

#### `background-image`
✅ Supported — `none` | `<url>` | `linear-gradient()` | `radial-gradient()` | `conic-gradient()`
and their `repeating-*` variants.

#### `background-repeat`
⚠️ Partial — `repeat`, `repeat-x`, `repeat-y`, `no-repeat`. Two-value syntax
(`repeat no-repeat`) is not supported.

#### `background-attachment`
⚠️ Partial — `scroll`, `fixed`. Both are parsed and consumed, but litehtml paints a single
viewport with no scroll offset, so `fixed` renders identically to `scroll`.

#### `background-position` (and `-x`/`-y`)
⚠️ Partial — keywords `left`, `right`, `top`, `bottom`, `center` and lengths/percentages.
3/4-value side-relative syntax (e.g. `bottom 10px`) is not supported.

#### `background-size`
✅ Supported — `auto`, `cover`, `contain`, and `<length-percentage>{1,2}`.

#### `background-origin`, `background-clip`
✅ Supported — `border-box`, `padding-box`, `content-box`.

Tests: [background.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/background.htm),
[background-1.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/background-1.htm),
[body-background.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/body-background.htm),
[css21/background-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/background-001.htm).

---

### Masking

`mask` shorthand expands to: `mask-image`, `mask-position(-x/-y)`, `mask-size`, `mask-repeat`,
`mask-origin`, `mask-clip`, `mask-mode`, `mask-composite`. The shorthand resets all omitted
longhands to their initial values.

A non-`none` `mask-image` makes the element create a stacking context, and the mask is applied to
everything the element paints (its background, borders, text and descendants). The compositing is
container work: `document_container::push_mask`/`pop_mask` are called around the element's drawing.
`container_cairo` implements them by rendering each layer to an offscreen surface and painting the
element group through the combined mask. Other containers that keep the default implementation
draw the element unmasked.

#### `mask-image`
✅ Supported — `none` | `<url>` | `linear-gradient()` | `radial-gradient()` | `conic-gradient()` and
their `repeating-*` variants. A `<url>` is always treated as an image; references to an SVG
`<mask>` element are not supported and behave like an image that fails to load (transparent black).

#### `mask-mode`
✅ Supported — `alpha`, `luminance`, `match-source`. `match-source` resolves to `alpha` for image
references, which is what litehtml supports.

#### `mask-repeat`
⚠️ Partial — `repeat`, `repeat-x`, `repeat-y`, `no-repeat`, matching `background-repeat`. Two-value
syntax (`repeat no-repeat`) and `space`/`round` are not supported.

#### `mask-position` (and `-x`/`-y`)
⚠️ Partial — keywords `left`, `right`, `top`, `bottom`, `center` and lengths/percentages.
3/4-value side-relative syntax (e.g. `bottom 10px`) is not supported.

#### `mask-size`
✅ Supported — `auto`, `cover`, `contain`, and `<length-percentage>{1,2}`.

#### `mask-origin`, `mask-clip`
⚠️ Partial — `border-box`, `padding-box`, `content-box`, `fill-box`, `stroke-box`, `view-box`.
For elements with a CSS layout box `fill-box` computes to `content-box` and `stroke-box`/`view-box`
compute to `border-box`. `mask-clip` additionally accepts `no-clip`.

#### `mask-composite`
✅ Supported — `add`, `subtract`, `intersect`, `exclude`, including multiple mask layers.

`mask-border` and its longhands are not supported.

Tests: `render/css-masking/` in the test suite.

---

### Border

Shorthands: `border` (all sides), `border-top/right/bottom/left`; longhands
`border-*-width/style/color`.

#### `border-width` (+ `border-*-width`)
✅ Supported — `thin`, `medium`, `thick` (1px/3px/5px), or `<length>`.

#### `border-style` (+ `border-*-style`)
✅ Supported — `none`, `hidden`, `dotted`, `dashed`, `solid`, `double`, `groove`, `ridge`,
`inset`, `outset` (all 10 render distinctly, verified).

#### `border-color` (+ `border-*-color`)
✅ Supported.

#### `border-radius` (shorthand), `border-*-radius`, `border-*-*-radius-{x,y}`
✅ Supported — `<length-percentage>{1,4} [/ <length-percentage>{1,4}]?`.

Radii that overflow the box are scaled down per corner by
`min(half-width / x-radius, half-height / y-radius)` so no radius exceeds the shorter axis; the
scale factor is computed from raw float values instead of the tolerant `pixel_t` comparisons, so
huge values such as Tailwind's `rounded-full` (`2147483647px`) still clamp to the box.

Tests: [border-radius/huge-radius.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/border-radius/huge-radius.htm),
[border-radius/ellipse-percent.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/border-radius/ellipse-percent.htm),
[nixos-search-box.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/nixos-search-box.htm).

#### `border-collapse`
✅ Supported — `collapse`, `separate`.

In the collapsing model the table box holds half of the outer collapsed borders and the table has no
padding (CSS 2.1 17.6.2), a cell box holds the inner half of the borders it shares with its
neighbours, and the backgrounds of columns, column groups, rows and row groups are positioned in the
part's own box while being painted over the cells that originate in it (CSS 2.1 17.5.1).

A column group's borders surround the group: they are resolved only on the group's outer edges (the
first column's inline-start and the last column's inline-end), never between the group's own columns.
The `width` and `height` of a cell are content sizes; the grid adds the cell's padding and its share
of the collapsed borders to them, so the cell's box in the column matches the row height.

Tests: [css21/border-collapse-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/border-collapse-001.htm),
[css21/table-backgrounds-bc-cell-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-backgrounds-bc-cell-001.htm),
[css21/table-borders-003.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-borders-003.htm),
[css21/table-borders-005.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-borders-005.htm).

#### `border-spacing`
✅ Supported — `<length>{1,2}`.

Tests: [css21/border-spacing-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/border-spacing-002.htm).

#### `empty-cells`
✅ Supported — `show`, `hide` (inherited).

In the separated borders model a cell is empty unless it contains floating content or in-flow
content other than white space collapsed away by `white-space`; a cell with `visibility: hidden`
is also treated as empty. With `hide`, the empty cell draws no border or background, and its area
is transparent through the cell, row, row-group, column and column-group backgrounds, so the table
background shows through (CSS 2.1 §17.5.1 point 6 and §17.6.1.1). In-flow empty elements,
zero-size images, non-breaking spaces and non-collapsed white space make a cell non-empty.
The property has no effect when `border-collapse` is `collapse`.

Tests: [css21/table-layer-transparency-010.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-layer-transparency-010.htm),
[css21/table-layer-transparency-example-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-layer-transparency-example-001.htm),
[css21/empty-cells-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/empty-cells-001.htm),
[css21/empty-cells-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/empty-cells-004.htm).

Other border tests: [table-border-0.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-border-0.htm),
[css21/border-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/border-001.htm).

#### `outline` (shorthand), `outline-width`, `outline-style`, `outline-color`, `outline-offset`
✅ Supported — `<'outline-width'> || <'outline-style'> || <'outline-color'>` in any order.
`outline-width` accepts `thin`, `medium`, `thick` (1px/3px/5px) or a non-negative `<length>`;
`outline-style` accepts the border styles plus `auto` (painted as a solid ring); `outline-color`
defaults to `currentColor`, and `invert`/`auto` fall back to `currentColor`. `outline-offset`
accepts a `<length>` (including negative values) and is not part of the shorthand. The outline is
painted outside the border box (offset by `outline-offset`) and follows `border-radius`. It is ink
overflow: it does not affect layout, sibling positions, or the scrollable document size. In-flow
block and inline outlines paint after in-flow block, float and inline content and before positioned
descendants (CSS 2.1 E.2 final outline step and CSS UI 4); a multi-line inline box paints one
connected non-rectangular outline enclosing all of its line fragments (matches Chrome).

The UA stylesheet mimics Chrome's focus ring: `:focus-visible` gets
`outline: auto 1px #E59700` (Chrome's Linux/Windows focus-ring color), with
`outline-offset: 1px` for links and `2px` for checkbox/radio; `html`, `body`, `embed`, `iframe` and
`object` never show it. `:focus-visible` matches text-entry controls (`input` text-like types,
`textarea`, `select`) even when focus came from the mouse or script, while buttons, links,
checkbox and radio only match it for keyboard focus.

Tests: [outline-basic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-basic.htm),
[outline-styles.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-styles.htm),
[outline-width-color.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-width-color.htm),
[outline-shorthand.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-shorthand.htm),
[outline-border-radius.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-border-radius.htm),
[outline-inline.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-inline.htm),
[outline-does-not-affect-layout.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-does-not-affect-layout.htm),
[outline-none.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-none.htm),
[outline-offset.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/outline-offset.htm),
[css21/outline-layout-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/outline-layout-002.htm),
[css21/outline-layout-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/outline-layout-004.htm),
[focus-input-mouse.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/focus-input-mouse.htm),
[focus-select-mouse.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/focus-select-mouse.htm),
[focus-button-keyboard.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/focus-button-keyboard.htm),
[focus-button-mouse.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/focus-button-mouse.htm),
[focus-link-keyboard.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/focus-link-keyboard.htm),
[focus-checkbox-keyboard.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/focus-checkbox-keyboard.htm).

#### `box-shadow` (shorthand) and `box-shadow-color/offset/blur/spread/position`
✅ Supported — `<spread-shadow>#`, i.e. a comma-separated list of
`<color>? && [<length>{2} <length [0,∞]>? <length>?] && <outset|inset>?`.
The longhands accept comma-separated lists as well; `box-shadow-offset` is a list of length pairs,
`box-shadow-blur`/`box-shadow-spread` are length lists, `box-shadow-color` is a color list and
`box-shadow-position` is a list of `outset`/`inset`. The lists are matched by index and shorter
lists repeat. An omitted color is `currentColor`; an omitted blur/spread is zero.
`none` clears the list.

Outset shadows paint behind the element's background and outside its border box only (they are
clipped out of the border box, so transparent elements do not show the shadow through themselves);
inset shadows paint above the background and below the borders. Shadows follow `border-radius`, do
not affect layout, and are drawn by `document_container::draw_box_shadow` (blur is approximated by
a triple box blur in the cairo container).

Tests: [box-shadow/basic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/basic.htm),
[box-shadow/clip-outside.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/clip-outside.htm),
[box-shadow/spread-radius.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/spread-radius.htm),
[box-shadow/longhands.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/longhands.htm),
[box-shadow/inset.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/inset.htm),
[box-shadow/multiple.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/multiple.htm),
[box-shadow/none-invalid.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/box-shadow/none-invalid.htm).

#### `box-decoration-break`

`slice` (initial, non-inherited) paints backgrounds, borders, rounded corners and shadows
as one unbroken decoration, clipped into the inline or column fragments. Image positions,
sizes and repeat phases are continuous across the breaks. `clone` paints independent
decorations on every fragment and reserves repeated padding and borders during line fitting
and column distribution/balancing. Inline margins are repeated; cloned block margins are
truncated at column boundaries. The same fragment-edge rules apply when an inline box is
broken around an in-flow block box (CSS 2.1 §9.2.1.1).

This applies to the existing horizontal, left-to-right line layout and multi-column
fragmentation. Pagination, bidi/vertical writing, and border images are not implemented.
The container drawing callbacks are unchanged.

---

### Text & font

#### `color`
✅ Supported — any color (including `currentcolor`).

Tests: [css-2-invalid-color.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-2-invalid-color.htm),
[css21/color-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/color-001.htm).

#### `font` (shorthand)
✅ Supported — expands to `font-style`, `font-variant`, `font-weight`, `font-size`,
`line-height`, `font-family`.

#### `font-family`
✅ Supported — comma-separated family list.

#### `font-size`
✅ Supported — `xx-small`, `x-small`, `small`, `medium`, `large`, `x-large`, `xx-large`,
`smaller`, `larger`, and `<length-percentage>`.

#### `font-style`
✅ Supported — `normal`, `italic` (verified).

#### `font-weight`
✅ Supported — `normal`, `bold`, `bolder`, `lighter`, and numeric `1`–`1000` (fractional allowed).

#### `font-variant`
❌ Not supported — `normal`, `small-caps` are parsed, but the value is never passed to the font
description, so `small-caps` has no visual effect (verified: identical to `normal`).

#### `line-height`
✅ Supported — `normal`, `<number>`, `<length-percentage>`. An empty inline box with non-zero
horizontal margins, borders, or padding still generates a line box using its `line-height`;
vertical-only margins, borders, and padding do not (CSS 2.1 §9.4.2, §10.8).

Tests: [css-1-line-height.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-1-line-height.htm),
[css21/line-height-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/line-height-001.htm),
[css21/font-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/font-001.htm),
[css21/inlines-020.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/inlines-020.htm).

#### `text-align`
✅ Supported — `left`, `right`, `center`, `justify`, `start`, and `end`. `start` and `end` resolve
to left/right according to the element's `direction`; the computed initial value is `start`.

Tests: [css21/text-align-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-align-001.htm).

#### `text-overflow`
⚠️ Partial — `clip` (initial) and `ellipsis`; not inherited.

`ellipsis` affects painting only: when inline content overflows a line and `overflow-x` is not
`visible`, litehtml draws the widest prefix that fits together with U+2026 (`…`) and skips the
remaining inline content; otherwise the full text is drawn and clipped by the overflow clip.
Truncation works on UTF-8 code point boundaries, keeps nested inline decoration boxes, and falls
back to the preceding text when an atomic inline (such as an inline-block) overflows. Layout sizes
and positions are unchanged. Ellipsis is currently applied only to LTR lines; RTL lines keep the
clipped rendering.

Tests: `tests/inline_layout_test.cpp`.

#### `text-indent`
✅ Supported — `<length-percentage>`. Applies to the first formatted line only; the first line of
an anonymous block is affected only when that block is the first child of its parent element.

Tests: [css21/text-indent-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-indent-004.htm).

#### `text-transform`
✅ Supported — `none`, `capitalize`, `uppercase`, `lowercase`. The engine decodes UTF-8 and delegates
case mapping to the container (`document_container::transform_text`), so non-ASCII letters are mapped
when the container uses a Unicode-aware mapper. `capitalize` treats a word that continues text of a
preceding inline element as already started and does not capitalize it; an apostrophe inside a word
does not start a new word. Language-sensitive and one-to-many mappings (e.g. `ß` → `SS`) depend on
the container.

Tests: [text-transform-unicode.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-transform-unicode.htm),
[css21/text-transform-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-transform-001.htm),
[css21/text-transform-capitalize-003.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-transform-capitalize-003.htm),
[css21/text-transform-uppercase-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-transform-uppercase-001.htm),
[css21/text-transform-lowercase-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-transform-lowercase-001.htm),
[css21/text-transform-applies-to-013.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-transform-applies-to-013.htm),
[css21/c545-txttrans-000.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/c545-txttrans-000.htm).

#### `white-space`
✅ Supported — `normal`, `nowrap`, `pre`, `pre-line`, `pre-wrap`.

In a flex container, a contiguous inline text run containing only white space does not
generate an anonymous flex item, even when `white-space` preserves spaces (`pre`,
`pre-wrap`). In a mixed inline run, leading/trailing spaces are preserved when
`white-space` preserves them and trimmed when whitespace collapses (`normal`, `nowrap`,
`pre-line`).

Tests: [css21/white-space-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/white-space-001.htm),
[css21/white-space-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/white-space-002.htm),
[flex/flexbox-whitespace-handling-001a.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-whitespace-handling-001a.htm),
[flex/flexbox-whitespace-handling-001b.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-whitespace-handling-001b.htm),
[flex/flexbox-whitespace-handling-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-whitespace-handling-002.htm).

#### `overflow-wrap` (and legacy alias `word-wrap`)
✅ Supported — `normal`, `break-word`, `anywhere` (inherited).

`word-wrap` is aliased to `overflow-wrap`. When `white-space` allows wrapping, `break-word` and `anywhere`
break an overlong unbreakable word across UTF-8 codepoint boundaries if it would otherwise overflow its line
box (first moving the word to a new line if the current line already has content). `anywhere` also allows
character-level breaking when computing `min-content` intrinsic widths.

#### `word-break`
✅ Supported — `normal`, `break-all`, `keep-all`, `break-word` (inherited).

When `white-space` allows wrapping, `break-all` allows breaking within any word on the current line and
reduces `min-content` width accordingly; legacy `break-word` behaves like `overflow-wrap: anywhere`.

#### `text-decoration` (shorthand), `-line`, `-style`, `-color`, `-thickness`
✅ Supported:
- `text-decoration-line`: `none`, `underline`, `overline`, `line-through`.
- `text-decoration-style`: `solid`, `double`, `dotted`, `dashed`, `wavy`.
- `text-decoration-color`: any color.
- `text-decoration-thickness`: `auto`, `from-font`, or `<length-percentage>`.

All are rendered by the container (verified: each style produces a distinct line).

Tests: [text-decoration.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-decoration.htm),
[css21/text-decoration-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/text-decoration-001.htm).

#### `text-shadow`
✅ Supported — a comma-separated list of `<color>? && <length>{2,3}`. The first two lengths are
the x/y offsets and the optional third is the blur radius, which must be non-negative; a declaration
with fewer lengths, a negative blur, an unknown token or `inset` is rejected. There is no spread.
`none`, `initial` and `unset` clear the list. The property is inherited, and an omitted color is
`currentColor`. Offsets and blur accept the usual length units and are computed to pixels.

Shadows do not affect layout. Each text run paints its shadows back to front (the first list entry
last, on top) through `document_container::draw_text_shadow`, before the text itself; blur is
approximated by the container. Shadow extents are included in redraw invalidation, paint culling and
render bounds, so a shadow that paints outside the text box is not clipped away.

Tests: [text-shadow/basic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-shadow/basic.htm),
[text-shadow/multiple.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-shadow/multiple.htm),
[text-shadow/none-invalid.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-shadow/none-invalid.htm),
[text-shadow/clip.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-shadow/clip.htm),
[text-shadow/redraw.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-shadow/redraw.htm).

#### `text-emphasis` (shorthand), `-style`, `-color`, `-position`
❌ Not supported — parsed and computed into the font description, but neither litehtml nor the
reference cairo container draws emphasis marks, so it has no visual effect (verified: identical to
no emphasis).

---

### List

#### `list-style` (shorthand)
✅ Supported — expands to `list-style-image`, `list-style-position`, `list-style-type`.

#### `list-style-type`
✅ Supported — `none`, `circle`, `disc`, `square`, `armenian`, `cjk-ideographic`, `decimal`,
`decimal-leading-zero`, `georgian`, `hebrew`, `hiragana`, `hiragana-iroha`, `katakana`,
`katakana-iroha`, `lower-alpha`, `lower-greek`, `lower-latin`, `lower-roman`, `upper-alpha`,
`upper-latin`, `upper-roman`.

#### `list-style-position`
✅ Supported — `inside`, `outside`.

#### `list-style-image`
✅ Supported — `none` | `<url>`.

Tests: [css21/list-style-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/list-style-001.htm),
[css21/list-style-position-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/list-style-position-001.htm),
[rtl-list-markers.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-list-markers.htm),
[rtl-list-markers-inside.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/rtl-list-markers-inside.htm).

---

### Flexbox

Shorthands: `flex` (→ `flex-grow`, `flex-shrink`, `flex-basis`), `flex-flow` (→ `flex-direction`,
`flex-wrap`).

In-flow children of a flex container are blockified (CSS Display 3 §2.7), including generated
`::before`/`::after` pseudo-elements. Inline-level values map to their block-level equivalents,
layout-internal table values (`table-row`, `table-cell`, `table-caption`, etc.) compute to `block`,
and `inline-table`/`inline-flex`/`inline-grid` become `table`/`flex`/`grid`. Contiguous inline
text runs become anonymous flex items, unless the run consists solely of white space (see
[`white-space`](#white-space)). Tests:
[flex/flexbox-with-pseudo-elements-003.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-with-pseudo-elements-003.htm).

Percentage margins and paddings on flex items resolve against the flex container's
content-box inline size for all four sides, in both row and column containers (CSS
Flexbox 1 §3.2; matches Chrome). Tests:
[flex/flexbox-mbp-horiz-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-mbp-horiz-004.htm).

#### `flex-direction`
✅ Supported — `row`, `row-reverse`, `column`, `column-reverse`.

#### `flex-wrap`
✅ Supported — `nowrap`, `wrap`, `wrap-reverse`.

In a column flex container, a definite `height` (or `max-height`) wraps items into
columns. The max-content cross size is the sum of the generated flex line cross sizes,
including `column-gap` between them, so shrink-to-fit widths account for every wrapped
column. The min-content cross size remains the largest item contribution. Percentage
gaps contribute zero during intrinsic sizing.

Tests: [flex/flexbox_flex-wrap-wrap.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_flex-wrap-wrap.htm),
[flex/multiline-shrink-to-fit.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/multiline-shrink-to-fit.htm).

#### `justify-content`
✅ Supported — `normal`, `flex-start`, `flex-end`, `center`, `space-between`, `space-around`,
`start`, `end`, `left`, `right`, `space-evenly`, `stretch`, and `safe`/`unsafe` prefixes on
content-position values (`center`, `start`, `end`, `flex-start`, `flex-end`, `left`, `right`).

#### `align-items`
✅ Supported — `normal`, `stretch`, `baseline`, `center`, `start`, `end`, `self-start`,
`self-end`, `flex-start`, `flex-end`, and `safe`/`unsafe` prefixes on self-position values.

In single-line flex containers, cross-axis stretch applies to replaced flex items with
an auto cross size regardless of `flex-basis` (including `auto`, lengths, percentages,
and intrinsic keywords). The stretched definite cross size participates in the item's
flex base size and automatic minimum size through its intrinsic aspect ratio (CSS
Flexbox 1 §9.2, §9.4, §9.8, §4.5).

#### `align-self`
✅ Supported — `auto` + the `align-items` values, including `safe`/`unsafe` prefixes.

#### `align-content`
✅ Supported — `normal`, `flex-start`, `start`, `flex-end`, `end`, `center`, `space-between`,
`space-around`, `space-evenly`, `stretch`, and `safe`/`unsafe` prefixes on content-position
values (`center`, `start`, `end`, `flex-start`, `flex-end`).

#### `flex-grow`, `flex-shrink`
✅ Supported — `<number [0,∞]>`.

#### `flex-basis`
✅ Supported — `auto`, `content`, `fit-content`, `min-content`, `max-content`, or
`<length-percentage>`.

`content` (including the used `content` value from `auto` when the main-size property
is `auto`) resolves to the item's max-content size in the main axis, independent of
the flex container's main size. In column layouts it uses the measured content height
and ignores a specified `height`. In row layouts, a definite cross height — a specified
`height`, or `height: auto` stretched in a single-line container with a definite cross
size, clamped by the item's definite min/max-height — transfers through the item's
aspect ratio (the CSS `aspect-ratio` of a non-replaced box or the intrinsic ratio of a
replaced element) to the main size, replacing the content width; a content-based basis
also ignores a specified main size (CSS Flexbox 1 §9.2, CSS Sizing 4 §4.2). A stretched
replaced item with a content-based basis transfers its definite cross size through its
intrinsic ratio to the main size in row and column layouts. A single-line row flex
container's own intrinsic main-size contribution likewise uses its definite content height (clamped by
definite min/max-height): children stretched by `normal`/`stretch` with a content-based
flex basis transfer that height through their aspect ratio, including nested flex
containers (CSS Flexbox 1 §9.9). Tests:
[flex/flex-aspect-ratio-019.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-aspect-ratio-019.htm),
[flex/flex-aspect-ratio-020.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-aspect-ratio-020.htm),
[flex/flex-aspect-ratio-021.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-aspect-ratio-021.htm),
[flex/flex-aspect-ratio-022.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-aspect-ratio-022.htm),
[flex/flexbox-min-width-auto-005.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-min-width-auto-005.htm),
[flex/flexbox-min-width-auto-006.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox-min-width-auto-006.htm),
[flex/flex-minimum-height-flex-items-022.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-minimum-height-flex-items-022.htm).

Percentage bases use the flex container's inner main size: in column layouts,
`border-box` container padding and borders are excluded from the height base.
An indefinite container height leaves percentage `flex-basis` content-sized,
in both standards and quirks mode. CSS-wide `initial` and `unset` resolve to
`auto` (the initial value), which also overrides an earlier `flex-basis` value;
see [flex/flex-basis-unset.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-basis-unset.htm).

Tests:
[flex/percentage-basis-border-box-height-standards.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/percentage-basis-border-box-height-standards.htm),
[flex/percentage-basis-border-box-height-quirks.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/percentage-basis-border-box-height-quirks.htm).

#### `order`
✅ Supported — `<integer>`.

#### `gap`, `row-gap`, `column-gap`
✅ Supported for Flexbox — `normal` or a non-negative `<length-percentage>`, including
CSS math and variables. In rows, column gaps separate items and row gaps separate
lines; in columns, the axes are reversed. Gaps are included in wrapping, flex sizing,
and alignment, and occur only between in-flow items or lines.

Percentages use the flex container's content box. Percentage contributions are zero
when calculating intrinsic sizes; the percentage part of a row gap is also zero when
the container's height is auto.

In a [multi-column container](#multi-column) `column-gap` separates the columns and its `normal`
value computes to `1em` (the initial value); everywhere else `normal` is `0`.

For compatibility, containers without a potentially nonzero gap retain the engine's
legacy intrinsic sizing and handling of absolutely/fixed-positioned children, except
that a wrapped column container's max-content cross size always sums its flex line
cross sizes.

Tests:
[flex/gap-axes-wrap.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/gap-axes-wrap.htm),
[flex/gap-sizing-alignment.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/gap-sizing-alignment.htm),
[flex/gap-percent-intrinsic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/gap-percent-intrinsic.htm).

Flexbox has the deepest test coverage (≈350 active files). Examples:
[flex/flex-grow-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-grow-001.htm),
[flex/flex-shrink-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-shrink-001.htm),
[flex/flex-basis-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-basis-001.htm),
[flex/flex-direction.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flex-direction.htm),
[flex/flexbox_flex-wrap-wrap.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/flexbox_flex-wrap-wrap.htm),
[flex/justify-content_center.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/justify-content_center.htm),
[flex/align-items-005.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/align-items-005.htm),
[flex/align-content-006.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/align-content-006.htm),
[flex/align-self-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/align-self-001.htm),
[flex/order-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/flex/order-001.htm).

---

### Grid

⚠️ Partial — CSS Grid has partial support: `grid` and `inline-grid`, explicit and implicit
tracks, numeric and named line placement, named grid areas, `grid-area`, sparse and dense
row/column auto-placement, gaps, and common item and content alignment.

In-flow grid items are blockified as for flex items (CSS Display 3 §2.7), including
layout-internal table display values such as `table-row` and `table-cell` computing to `block`.

For grid items, `justify-items` accepts `normal`, `stretch`, `start`, `end`, `self-start`,
`self-end`, `flex-start`, `flex-end`, `center`, `left`, and `right`; `justify-self` accepts the
same values plus `auto`, which falls back to the container's `justify-items`. `left` and `right`
align to the physical edges regardless of `direction`. Both also accept `safe`/`unsafe`
overflow-position prefixes; safe alignment clamps an overflowing item to the grid area's start
edge. The block axis uses `align-items` and `align-self` (including `self-start` and `self-end`,
and the same `safe`/`unsafe` prefixes). Absolute children of a grid container use
these properties to align their static position within the grid's static-position rectangle when
both insets on an axis are `auto`: the rectangle is the resolved grid area when the grid container
establishes their containing block, and the grid container's content box otherwise. On either
axis, `baseline` and `last baseline` fall back to the container's start and end edge respectively
for that static position. When both insets on an axis are definite, a non-stretch alignment
(`center`, `end`, `baseline`, etc.) shrink-wraps an `auto` size and aligns the margin box inside
the inset-modified containing block, while `normal`/`stretch` fill it; a definite size is also
aligned inside that block unless auto margins absorb the free space. For replaced grid items,
`normal` alignment resolves as `start`; an explicit `stretch` fills the auto-sized axis with the
grid area. When only one axis is stretched, the other `auto` axis follows the element's aspect
ratio (natural image ratio or CSS `aspect-ratio`) after clamping the stretched axis; stretching
both axes fills both and ignores the ratio. Explicit sizes and auto margins prevent stretching.
Legacy `grid-gap`, `grid-row-gap`, and `grid-column-gap` are accepted as
aliases for `gap`, `row-gap`, and `column-gap`.

Track sizes include lengths, percentages, `auto`, intrinsic keywords, `fr`, `repeat()`
(including `auto-fill` and `auto-fit`), `fit-content()` and `minmax()` for supported track
sizes. Implicit track sizes can use repeating patterns. Flexible rows in an auto-height grid
are sized from their items' max-content contributions, including items spanning fixed and
flexible tracks. Intrinsic and spanning track sizing is an approximation and may differ from
browsers in complex cases.

The `grid` and `grid-template` shorthands support track lists, named-area strings, and, for
`grid`, auto-flow forms. `auto-fill`/`auto-fit` support fixed-size repeat patterns, and
`auto-fit` collapses empty repeated tracks while keeping gaps and content distribution between
the remaining non-collapsed tracks. Subgrid has partial
support for inherited tracks, line names, gaps, and basic descendant contributions on both
axes. Complex intrinsic sizing, automatic spans, box-edge adjustments, and inherited named
areas may differ from browsers. Vertical writing modes are not supported; affected subgrid
tests are disabled. Masonry is not supported. Grid baseline alignment is not implemented;
`safe`/`unsafe` overflow positions are supported for item self-alignment and for
`align-content` and `justify-content`. Explicit and implicit grids are limited to 1024 tracks per
axis; oversized explicit track declarations are ignored, and oversized implicit grids fall
back to laying items out vertically.

Tests: [grid-alignment-implies-size-change-011.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/alignment/grid-alignment-implies-size-change-011.html),
[grid-alignment-implies-size-change-013.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/alignment/grid-alignment-implies-size-change-013.html),
[grid-alignment-implies-size-change-018.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/alignment/grid-alignment-implies-size-change-018.html),
[grid-alignment-implies-size-change-029.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/alignment/grid-alignment-implies-size-change-029.html),
[grid-alignment-implies-size-change-031.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/alignment/grid-alignment-implies-size-change-031.html),
[grid-alignment-implies-size-change-036.html](https://github.com/litehtml/litehtml-tests/blob/main/render/css-grid/alignment/grid-alignment-implies-size-change-036.html),
and `tests/css_grid_test.cpp`.

---

### Multi-column

⚠️ Partial — `column-count`, `column-width`, `columns`, `column-gap`, `column-fill`,
`column-rule` (+ `-width`, `-style`, `-color`) and `column-span` are supported.

A block container whose `column-count` or `column-width` is not `auto` becomes a multi-column
container: it computes the used column count and width with the CSS Multicol pseudo-algorithm,
establishes a block formatting context, and fragments its in-flow content into the columns.
`column-gap` is inherited from Flexbox/Grid support; in multi-column layout `normal` computes to
`1em`.

Content is fragmented at line-box boundaries and between block-level boxes. Unbreakable boxes
(replaced elements, tables, flex/grid containers, nested multi-column containers, and boxes with
a definite height and no in-flow content) are moved whole to the next column when they don't fit.
A box whose content spans columns uses `box-decoration-break`: the default `slice` continues
the decoration across fragments, with the top border on the first fragment and the bottom border
on the last one; `clone` repeats the decoration and reserves its space in every column.
Inline boxes split between columns keep their own
per-line boxes. Column rules are painted through the container's border API, so every
`<line-style>` is available, and only between two columns that both have content.

By default the content is balanced across the used number of columns. `column-fill: auto` fills
the columns sequentially when the container's height is definite, and creates extra columns in
the inline direction when the content doesn't fit; `balance-all` is accepted and behaves as
`balance` in continuous media. `column-span: all` splits the content into column groups around the
spanning element, which is laid out at the full content width.

`column-span: all` is honored for block-level children of the multi-column container; a spanning
element nested deeper is laid out as normal content. `column-fill` applies to every column group.

Not implemented: `break-inside`/`break-before`/`break-after` break avoidance (and thus
`widows`/`orphans`), floats crossing a column boundary (a float stays in the column its flow
position falls in), and out-of-flow descendants keeping their static position in the first
column instead of the column of their static flow position.

Tests:
[css-multicol/columns-shorthand.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/columns-shorthand.htm),
[css-multicol/column-width-count.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/column-width-count.htm),
[css-multicol/column-gap.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/column-gap.htm),
[css-multicol/column-fill.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/column-fill.htm),
[css-multicol/column-rule.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/column-rule.htm),
[css-multicol/column-span.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/column-span.htm),
[css-multicol/breaking-blocks.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/breaking-blocks.htm),
[css-multicol/atomic-content.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/atomic-content.htm),
[css-multicol/nested.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-multicol/nested.htm).

---

### Table

#### `table-layout`
✅ Supported — `auto`, `fixed`.

`fixed` implements the CSS 2.1 §17.5.2.1 algorithm: a `<col>` width sets the
column, otherwise a non-`auto` width on a cell in the first row does (`colspan`
cells divide their width over the spanned columns), and the remaining columns
share the leftover table width equally. Later rows never affect column widths.
Pixel column widths can make the table wider than its specified width;
percentage columns resolve against the table width and are scaled when they
together exceed the available space. Content that does not fit a fixed column
overflows or wraps according to the cell's own `overflow`/`white-space`.
An auto-width table falls back to the automatic layout algorithm.

In automatic layout, non-`auto` widths on `<col>` and `<colgroup>` elements contribute to
the column width alongside a cell's specified width; the larger width wins. A `<colgroup>`
width applies to its child columns that do not define a width of their own. Fixed layout
ignores column-group widths.

Tests: [css21/fixed-table-layout-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/fixed-table-layout-001.htm),
[css21/fixed-table-layout-004.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/fixed-table-layout-004.htm),
[css21/fixed-table-layout-006.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/fixed-table-layout-006.htm),
[css21/fixed-table-layout-010.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/fixed-table-layout-010.htm),
[css21/fixed-table-layout-013.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/fixed-table-layout-013.htm),
[css21/fixed-table-layout-016.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/fixed-table-layout-016.htm),
[table-layout-fixed-first-row.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-layout-fixed-first-row.htm),
[table-layout-fixed-col-vs-cell.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-layout-fixed-col-vs-cell.htm),
[table-layout-fixed-percent.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-layout-fixed-percent.htm),
[table-layout-fixed-overflow-table.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/table-layout-fixed-overflow-table.htm).

#### Table section elements
✅ `<thead>`, `<tbody>` and `<tfoot>` map to `table-header-group`, `table-row-group` and
`table-footer-group`. The header group is laid out before all other rows and the footer group after
them (CSS 2.1 17.2.1); generated `::before`/`::after` content with these table display types is
ordered the same way.

Tests: [css21/before-after-table-parts-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/before-after-table-parts-001.htm).

#### `caption-side`
✅ Supported — `top`, `bottom` (verified: the caption moves). The used table width also takes
`CAPMIN` (the caption's minimum width, CSS 2.1 17.5.2) into account, so a caption is laid out at
least as wide as its intrinsic minimum.

Tests: [css21/caption-side-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/caption-side-001.htm),
[css21/before-after-display-types-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/before-after-display-types-001.htm).

`border-collapse` and `border-spacing` are documented under [Border](#border).

#### HTML table attributes
✅ Mapped as low-specificity presentational hints, so author styles override them:
`width`, `height`, `cellspacing`, `border`, `bgcolor`, `align`, and `valign`. `align` on rows and
cells (and on `div`/`p`) sets `text-align`; `valign` on rows and cells sets `vertical-align`.
The UA stylesheet also implements the HTML alignment containers:
`img[align=left|right]` floats the image, `table[align=left|right|center]` floats or centers the
table, and `center`/`td`/`th`/`div` alignment containers align direct child tables and divs with
auto horizontal margins; `<center>` also centers text. `rules` is implemented through the
collapsing border model (HTML 4.01 11.2.6, still supported by browsers):

- `rules=none|groups|rows|cols|all` sets `border-collapse: collapse` and `border-style: hidden` on
  the table, so the rules are the only visible borders — cell borders on the outer edges lose the
  collapsed-border conflict;
- `cols` gives the table's cells left/right `1px solid` borders, `rows` top/bottom, and `all` all
  four (`none` leaves the cells untouched);
- `groups` draws top/bottom rules on the row groups (`thead`/`tbody`/`tfoot`) and left/right rules on
  the column groups (`colgroup`/`col`).

Tests: [css21/table-columns-example-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-columns-example-001.htm),
[css21/table-layout-003.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-layout-003.htm),
[css21/table-layout-applies-to-005.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/table-layout-applies-to-005.htm).

---

### Generated content & counters

#### `content`
✅ Supported (on `::before`/`::after`) — quoted strings, `attr()`, `counter()`, `counters()`,
`url()`, and the quote keywords `open-quote`, `close-quote`, `no-open-quote`, `no-close-quote`.
The quote keywords are resolved against the `quotes` property. A `::before`/`::after`
pseudo-element only generates a box when `content` is not `normal`; rules that only set other
properties on a pseudo-element do not create one.

Tests: [css21/before-after-table-whitespace-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/before-after-table-whitespace-001.htm).

#### `quotes`
✅ Supported — inherited; values are `auto`, `none`, or one or more `<string> <string>` pairs.
`open-quote`/`close-quote` insert the pair matching the document-wide quote nesting level
(independent of element nesting); a `close-quote` at level 0 inserts nothing. `no-open-quote`
and `no-close-quote` change the level without inserting a mark. When the level exceeds the
number of pairs, the last pair is repeated. `auto` uses the UA's typographic defaults: `“ ”`
for the outermost level and `‘ ’` for deeper levels (litehtml does not resolve quotation marks
from the element language). The default stylesheet generates the quotation marks of `<q>` with
`q::before`/`q::after`.

Tests: [quotes-basic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/quotes-basic.htm),
[quotes-keywords.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/quotes-keywords.htm),
[quotes-nesting.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/quotes-nesting.htm),
[quotes-inheritance.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/quotes-inheritance.htm),
[css21/quotes-032.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/quotes-032.htm),
[css21/quotes-035.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/quotes-035.htm).

#### `counter-reset`, `counter-increment`
✅ Supported — `<counter-name> <integer>?` lists; used by `counter()`/`counters()` in `content`.

Tests: [counter.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/counter.htm),
[css21/content-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/content-001.htm),
[css21/counter-increment-006.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/counter-increment-006.htm).

---

### UI & misc

#### `opacity`
✅ Supported — accepts a `<number>` or `<percentage>`; the computed value is clamped to `[0,1]`
(initial `1`, not inherited). A value other than `1` makes the element create a stacking context
that is painted as one atomic layer (CSS Color 4), so a non-positioned element paints in the same
layer as positioned elements with `z-index: 0`. Everything the element paints, including its
descendants, is drawn into one isolated container layer and composited with that opacity, which
means nested layers multiply and overlapping children do not show through each other.
`opacity: 0` only affects painting: the element still participates in layout, hit testing and
focus. `calc()`/`min()`/`max()` are not supported for this property.

The compositing itself is container work: `document_container::push_opacity`/`pop_opacity` are
called around the element's drawing. `container_cairo` implements them with Cairo groups; other
containers that keep the default implementation draw the element fully opaque.

Opacity on the table's internal boxes (`display: table-cell`, `table-row`, `table-row-group`,
`table-header-group`, `table-footer-group`, `table-column`, `table-column-group`, `table-caption`)
is not applied, because the table paints those boxes itself; the table element itself and elements
inside cells are supported.

Tests: `render/opacity/` in the test suite.

#### `mix-blend-mode`
⚠️ Partial — accepts the 18 keywords `normal` (initial), `multiply`, `screen`, `overlay`, `darken`,
`lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`,
`hue`, `saturation`, `color`, `luminosity`, `plus-darker`, and `plus-lighter`; not inherited.
A value other than `normal` creates a stacking context and paints the element and its subtree as
one isolated layer blended with what is below it through
`document_container::push_blend`/`pop_blend`. The element's own opacity and mask are applied
before the blend. Table-internal boxes (`table-cell`, rows, row groups, columns, column groups, and
`table-caption`) are excluded from the atomic layer, like opacity and mask. Blending affects only
painting: layout, hit testing and focus are unchanged.

`container_cairo` maps every mode to the corresponding Cairo operator, except `plus-darker`
(no Cairo operator exists, so it is drawn normally); `plus-lighter` maps to `CAIRO_OPERATOR_ADD`.
Other containers that keep the default no-op implementation draw blended elements normally.

Tests: `tests/stacking_context_test.cpp`; `containers/cairo/container_cairo.cpp`.

#### `cursor`
⚠️ Partial — the value is parsed and forwarded to the container. It has no visual effect in a
static render, so it cannot be verified via PNG. Support depends entirely on the container.

Tests: [css21/cursor-002.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/cursor-002.htm).

#### `appearance`
✅ Supported — `none` and `auto` (initial value `auto`). The property is not inherited
and applies to all elements, but only form controls have a rendering effect. It does not
change CSS layout except through the default control sizes described below.

- `auto` keeps native control rendering: the container draws the full checkbox/radio
  through `document_container::draw_checkbox` / `draw_radio`, the combobox dropdown
  marker is drawn as before, and stretched checkbox/radio boxes paint a centered
  square/circle of the smaller side. Default checkbox/radio intrinsic sizes come from
  `document_container::get_checkbox_size` / `get_radio_size` (13px by default) when CSS
  width/height is `auto`; a CSS-defined dimension overrides the corresponding default.
- `none` skips the native checkbox/radio callbacks entirely and uses CSS styling on the
  full CSS border box (background, border, border radius and dimensions). The built-in
  stylesheet specifies no border, background-color, width or height for checkbox/radio,
  so an unstyled `appearance: none` checkbox or radio is invisible until CSS styles it.
  Control content remains: input/textarea text and placeholders, caret and selection,
  button labels/content, and listbox rows and selection. A dropdown select still draws
  its selected label, using the full content width without reserving marker space.
- Only `none` and `auto` are valid. Legacy keywords (`textfield`, `checkbox`, `radio`,
  `button`, `menulist`, `textarea`, etc.) are invalid declarations and are ignored, so an
  earlier valid declaration or the initial `auto` value remains in effect. `inherit`
  takes the parent's computed value; `initial` and `unset` resolve to `auto`.

Tests: [appearance/controls.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/appearance/controls.htm),
[appearance/values.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/appearance/values.htm).

#### `object-fit`

✅ Supported — applies to replaced images (`<img>` and `<input type="image">`). Values:
`fill` (initial), `contain`, `cover`, `none`, and `scale-down`. The concrete object is fitted
inside the content box (honouring padding, border and `box-sizing`); every value except `fill`
preserves the intrinsic aspect ratio. `cover` and `none` overflow is clipped to the content box,
and border radii clip the image as well. `object-fit` is paint-only: the element's layout box and
intrinsic sizing rules are unchanged. Inline `<svg>` uses the container `svg_draw` path and is
not affected.

#### `object-position`

⚠️ Partial — initial `50% 50%`; supports 1–2-value `<position>` syntax with keywords, lengths and
percentages (the same grammar as `background-position`). Percentages resolve against the
remaining space (`content box - concrete object size`); lengths are measured from the content
box's top-left edge. 3-/4-value edge-offset syntax (such as `right 10px bottom 20px`) is not
supported.

Tests: `render/object-fit/` in the test suite.

---

### Inline SVG

✅ Supported — inline `<svg>` elements are replaced inline-block boxes. litehtml does not parse the
SVG tree itself: the element's source markup is handed to the container, whose implementation is
responsible for parsing and painting it (`document_container::svg_load`, `svg_size`, `svg_draw`).
Containers that keep the default callbacks leave the element blank.

- The `width`/`height` HTML attributes are presentational hints for the CSS properties. Intrinsic
  sizing comes from `svg_size`, normally derived from the root `width`/`height` and `viewBox`; CSS
  `width`/`height`, `min-`/`max-` sizes, `display`, `opacity`, `transform` and clipping then treat
  the element like any other replaced box.
- `fill` is inherited and uses SVG paint syntax: a `<color>`, `none`, or `url()`; a URL with a
  fallback color is not supported. The `fill` attribute is a presentational hint, so author rules
  override it, and an invalid declaration keeps the attribute value. `currentColor` resolves to
  the element's computed `color`. Inner shapes that set their own `fill` keep it; the computed
  root paint only replaces the root fill. A color's alpha is applied through `fill-opacity` by the
  container.
- The computed `color` and `fill` are passed to `svg_draw`, so a container can repaint when they
  change (for example on `:hover`). CSS `stroke` and the other SVG paint properties are not
  recognized by litehtml; the container reads them from the markup.
- The reference Cairo container rasterizes at the device scale, so inline SVG stays sharp on
  fractional HiDPI displays.

Limitations: inline `<svg>` elements are handled by the container callbacks; `<img src="*.svg">`
loading is a container responsibility (the render2png container supports `image/svg+xml` data URLs
using the Cairo container's `rasterize_svg_image()` helper); litehtml does not support
referencing an SVG `<mask>` from CSS `mask`; the feature set inside the markup (paths, shapes,
gradients, text, filters, animation, scripting, external resources) depends on the container — the
bundled nanosvg parser, for example, does not implement filters, animation, scripting or external
references.

Tests: `render/svg/` in the test suite — [svg-basic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-basic.htm),
[svg-intrinsic.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-intrinsic.htm),
[svg-viewbox-meet.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-viewbox-meet.htm),
[svg-viewbox-slice.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-viewbox-slice.htm),
[svg-css-size.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-css-size.htm),
[svg-hidpi.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-hidpi.htm),
[svg-current-color-hover.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-current-color-hover.htm),
[svg-fill.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-fill.htm),
[svg-fill-hover.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/svg/svg-fill-hover.htm).

---

### HTML `<canvas>`

⚠️ Partial — `<canvas>` is laid out as a replaced element. Its intrinsic size is
300×150 by default, or the non-negative integer `width`/`height` content attributes.
CSS `width`, `height`, `min-`/`max-` sizes, `box-sizing`, margins, borders,
backgrounds, `display` and flex/grid sizing apply like any other replaced box,
including intrinsic aspect-ratio sizing when one CSS dimension is `auto`. The CSS
background and border are painted; litehtml does not run scripts or paint canvas bitmap
contents. Containers that need custom painting can override
`document_container::create_element`.

---

### HTML `<iframe>`

⚠️ Partial — `<iframe>` is laid out as a replaced element with no intrinsic ratio and
the CSS 2.1 default object size of 300×150. Its `width` and `height` content attributes
map to the corresponding CSS dimension properties (including percentages), so CSS
sizing, `min-`/`max-` sizes, margins, borders, backgrounds, `display` and flex/grid
layout behave like any other replaced box. Litehtml paints the element's CSS box only;
it does not load a nested document or lay out fallback children.

---

## Selectors

Supported selector types are listed below. See the next section for pseudo-classes/pseudo-elements.

### Type & universal selectors
- ✅ Type selector (`div`, `p`, …) — ASCII case-insensitive for HTML documents.
- ✅ Universal selector `*`.
- ⚠️ Namespace prefixes (`ns|div`, `*|div`, `|div`, `[ns|attr]`) are parsed, but the prefix is
  ignored during matching (HTML elements have no namespace), so `ns|div` behaves like `div`.

### ID & class selectors
- ✅ `#id` — ASCII case-insensitive in quirks mode.
- ✅ `.class` — ASCII case-insensitive in quirks mode.

### Attribute selectors
- ✅ `[attr]` (exists).
- ✅ `[attr=value]`, `[attr~=value]` (whitespace-separated word), `[attr|=value]`
  (`value` or `value-` prefix), `[attr^=value]`, `[attr$=value]`, `[attr*=value]`.
- ✅ Case-sensitivity modifiers `i` (ASCII case-insensitive) and `s` (case-sensitive).
- Attribute values of a set of HTML attributes (`type`, `rel`, `lang`, `disabled`, …) are matched
  ASCII case-insensitively by default, per the HTML spec.
- The `<details>` `open` attribute is dynamic: changing it re-evaluates `[open]` selectors,
  including `details[open]` and `[open]` rules.

### Combinators
- ✅ Descendant `A B`.
- ✅ Child `A > B`.
- ✅ Adjacent sibling `A + B`.
- ✅ General sibling `A ~ B`.
- ❌ Column combinator `A || B` — not implemented.

### Selector lists & specificity
- ✅ Comma-separated selector lists with forgiving parsing (an invalid selector is dropped without
  invalidating the whole list).
- ✅ Specificity is computed as `(a,b,c,d)`: `b` = number of `#id`s, `c` = number of
  classes/attributes/pseudo-classes, `d` = 1 when a type selector is present; `:where()` contributes
  nothing. Later/more-specific rules win as expected.

### Test coverage

| Feature | Active tests |
|---|---|
| Type / universal | [css21/type-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/type-selector-001.htm), [css21/universal-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/universal-selector-001.htm) |
| ID / class | [class-selector.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/class-selector.htm), [css21/id-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/id-selector-001.htm), [css21/class-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/class-selector-001.htm) |
| Attribute | [attr-selector.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/attr-selector.htm), [attr-modifier-s.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/attr-modifier-s.htm), [css21/attribute-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/attribute-selector-001.htm) |
| Combinators | [css21/descendant-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/descendant-selector-001.htm), [css21/child-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/child-selector-001.htm), [css21/adjacent-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/adjacent-001.htm), [css21/sibling-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/sibling-selector-001.htm) |
| Case sensitivity | [class-id-case-sensitivity-quirks-mode.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/class-id-case-sensitivity-quirks-mode.htm) |
| General | [selectors.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/selectors.htm) |

---

## Selectors: pseudo-classes & pseudo-elements

### Pseudo-classes that actually match

**Structural**

| Pseudo-class | Notes |
|---|---|
| `:root` | matches the root element (set dynamically) |
| `:first-child`, `:last-child`, `:only-child` | |
| `:first-of-type`, `:last-of-type`, `:only-of-type` | |
| `:nth-child(An+B [of S])`, `:nth-last-child(An+B [of S])` | full `An+B` + `of` selector list |
| `:nth-of-type(An+B)`, `:nth-last-of-type(An+B)` | full `An+B` |

**Logical combinators**

| Pseudo-class | Notes |
|---|---|
| `:is(<forgiving-selector-list>)` | |
| `:where(<forgiving-selector-list>)` | matches like `:is()`, but zero specificity |
| `:not(<selector-list>)` | |
| `:has(<relative-selector-list>)` | unforgiving; descendants and relative `>`, `+`, `~` selectors; nested `:has()` and pseudo-elements are invalid |
| `:lang(<language-range>)` | |

**Link / user action / form state**

| Pseudo-class | Notes |
|---|---|
| `:link` | matches `<a href>` elements |
| `:hover` | set on mouse-over |
| `:active` | set on mouse press |
| `:focus` | set on the focused element |
| `:focus-visible` | set when the focus was moved by the keyboard (or explicitly requested by `document::set_focus`) |
| `:focus-within` | matches the focused element and its ancestors |
| `:checked` | matches the `checked` attribute, dynamic checkbox/radio state, or the selected state of an `<option>` |
| `:disabled` | matches the `disabled` attribute, dynamic state, or a control inside a disabled `<fieldset>` |
| `:enabled` | matches `button`, `input`, `select`, `textarea`, `optgroup`, `option` and `fieldset` elements that are not disabled; never matches other elements |
| `:placeholder-shown` | matches a text-like `<input>` (except `number`) or `<textarea>` that has a placeholder attribute and an empty value |

Focus navigation follows the `tabindex` attribute (positive values first, then `0`/absent in document
order; negative values are skipped) and skips `inert` subtrees, `display: none` and
`visibility: hidden`. See [using.md](using.md#keyboard-navigation-and-focus) for the API.

### Recognized by the parser but never match

These are accepted so that a selector list containing them (e.g. `a:link, a:visited { … }`) keeps
its other selectors, but litehtml has no matching logic or state for them, so they never match on
their own:

`:any-link`, `:visited`, `:local-link`, `:target`, `:target-within`, `:scope`, `:empty`, `:host`.

- `:visited` — litehtml does not track visited links.
- `:empty` — no structural emptiness check is implemented.
- `:host` — shadow DOM is not implemented (never matches, as in a browser outside a shadow tree).

### Pseudo-elements

- ✅ `::before`, `::after` — generate boxes (single-colon `:before`/`:after` also accepted).
- Generated `::before`/`::after` boxes are not DOM elements: they do not match selectors that do
  not contain the matching pseudo-element, and they are excluded from child indexing by
  `:first-child`, `:last-child`, `:only-child`, `:nth-child()`, `:nth-last-child()` and their
  `of S` forms. Only rules whose selector includes `::before`/`::after` apply to them.
- ✅ `::placeholder` — paints the placeholder text of text-like `<input>` controls (except `number`) and
  `<textarea>`. It generates no box; the built-in stylesheet sets `color: darkgray` and author rules
  (including `:focus::placeholder`) can override the colour and font.
- ✅ `::selection` — styles the text selected with the mouse. Only `color`, `background-color` and the
  `text-decoration` longhands apply; other declarations are ignored. Universal rules (`::selection`,
  `*::selection`) style the whole document, scoped rules such as `p::selection` style the matching
  subtree, and the built-in stylesheet provides a default highlight.
- ❌ `::first-line`, `::first-letter`, `::marker`, `::backdrop`,
  `::file-selector-button` — parsed but never match (no box generated).

### Test coverage

| Selector | Active tests |
|---|---|
| `:nth-child()` | [nth-child.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/nth-child.htm) |
| `:first-child` | [selectors.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/selectors.htm), [css21/first-child-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/first-child-001.htm) |
| `:nth-of-type()`, `:is()` | [selectors.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/selectors.htm) |
| `:not()` | [class-selector.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/class-selector.htm), [selectors.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/selectors.htm) |
| `:has()` | [has-selector.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/has-selector.htm) |
| `:lang()` | [css21/lang-selector-003.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/lang-selector-003.htm) |
| `:link` | [css21/c21-pseud-link-000.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/c21-pseud-link-000.htm) |
| `:active` | [css21/active-selector-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/active-selector-001.htm) |
| `:hover` | [test6.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/test6.htm), [test27.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/test27.htm) |
| `:enabled`, `:disabled` | [pseudo-enabled.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/pseudo-enabled.htm), [pseudo-enabled-controls.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/pseudo-enabled-controls.htm) |
| `::before` / `::after` | [text-before-after.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/text-before-after.htm), [counter.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/counter.htm), [structural-children-generated-content.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/structural-children-generated-content.htm) |
| `::selection` | `tests/selection_test.cpp` (unit) |

No dedicated active tests exist for `:root`, `:empty`, `:visited`, `:checked`,
`:where()`, `:nth-last-child()`, `:nth-last-of-type()`, `:only-child`, `:first-of-type`,
`:last-of-type`, or `:only-of-type`.

---

## CSS nesting

- ✅ Nested style rules are expanded relative to the parent selector. Every `&` nesting selector is
  replaced with `:is(<parent-selector-list>)`; a nested selector without `&` is implicitly relative
  to the parent, using a descendant combinator (or placing the implicit parent before a leading
  combinator). A selector that contains `&` anywhere without a leading combinator, such as
  `:not(&)` or `.ancestor &`, is interpreted as a non-relative selector and is not implicitly
  prefixed. This supports combinators (`& > p`, `> p`, `+ .next`), implicit descendant selectors
  (`ul`, `.child`, `#logo`, `[attr]`), selector lists, nested chains
  (`& > ul { & > li { & a { … } } }`), pseudo-classes (`&:first-child`, `a:hover`), and
  pseudo-elements (`&::after`).
- ✅ A nested rule inherits the enclosing rule's cascade layer, media query context, and source
  order; specificity follows the expanded `:is()` selector, including the parent specificity of
  implicitly relative nested selectors.
- ❌ Nested at-rules inside a style rule (for example, `@media` inside a selector block) are not
  supported. Top-level `@media` blocks may contain style rules that themselves use nesting.

### Test coverage

| Feature | Active tests |
|---|---|
| CSS nesting | [css-nesting.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-nesting.htm), [archwiki-related-articles.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/archwiki-related-articles.htm), [archlinux-navbar.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/archlinux-navbar.htm), [css-nesting-implicit.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-nesting-implicit.htm), `tests/style_match_test.cpp` and `tests/css_math_test.cpp` (unit) |

---

## At-rules

| At-rule | Support |
|---|---|
| `@charset` | ❌ Ignored. Stylesheet input is decoded as UTF-8 regardless of this rule. |
| `@import` | ✅ Imports a URL or string through the container's CSS import callback; an optional media query list is applied to the imported stylesheet, and the `layer` keyword or `layer(<layer-name>)` function assigns the imported rules to an anonymous or named cascade layer. Only top-level imports before style rules or grouping-rule blocks are handled; layer statements may precede them. `supports()` modifiers are not supported. |
| `@media` | ✅ Applies its nested stylesheet when the media query list matches. See [Media queries](#media-queries) for supported media types, features, and syntax. |
| `@supports` | ✅ Evaluates declaration conditions using litehtml's property parser and applies the nested stylesheet when the condition is true. Invalid conditions do not apply their block. |
| `@layer` | ✅ Implements cascade layers from CSS Cascade 5: layer statements and blocks, nested and anonymous layers, dotted layer names, unlayered precedence, and the reversed order of `!important` declarations. Layers are ordered globally per origin across all of its stylesheets, and `@import ... layer` adds imported rules to a layer. `revert-layer` is not supported, and a layer declared inside a non-matching `@media` block still takes part in the layer order because media queries are evaluated after parsing. |
| `@container` | ❌ Not implemented; ignored like other unknown at-rules. |

Unknown at-rule names are ignored. Invalid `@import` rules and `@supports` conditions do not
contribute styles. `@media`, `@supports`, and `@layer` blocks can contain nested stylesheet rules.
Tests: [css-layer-order.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-layer-order.htm),
[css-layer-nested.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-layer-nested.htm),
[css-layer-important.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-layer-important.htm),
[css-layer-at-rules.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css-layer-at-rules.htm).

---

## Media queries

`@media` at-rules are supported. Media features are evaluated against the viewport/media values
supplied by the container (width, height, media type, resolution, color depth, …).

### Media types

- ✅ `all`, `print`, `screen` — matched against the container's media type.
- ⚠️ Deprecated types `tty`, `tv`, `projection`, `handheld`, `braille`, `embossed`, `aural`,
  `speech` — recognized but always match nothing (per spec).
- ❌ Unknown media types never match.

### Media features

| Feature | Type | Value |
|---|---|---|
| `width`, `height` | range | `<length>` |
| `aspect-ratio` | range | `<ratio>` (e.g. `16/9`) |
| `orientation` | discrete | `portrait` \| `landscape` |
| `resolution` | range | `dpi` / `dpcm` / `dppx` / `x`, or `infinite` |
| `color`, `color-index`, `monochrome` | range | `<integer>` |
| `hover`, `any-hover` | discrete | `hover` \| `none` |
| `pointer`, `any-pointer` | discrete | `fine` \| `coarse` \| `none` |
| `device-width`, `device-height`, `device-aspect-ratio` | range | `<length>` / `<ratio>` (deprecated) |

Length values accept the usual CSS length units; absolute and viewport units convert normally. A
stylesheet is evaluated before the root element has computed styles, so font-relative units use
initial values: `em` resolves against the container's default font size, and `rem` resolves against
that same initial font size rather than the root element's `font-size`. `calc()` and the other math
functions are not evaluated in media-query feature values.

Interaction features are read from `document_container::get_media_features`; their default value
is `none`, so a container that does not report its input device never matches
`(hover: hover)`/`(pointer: fine)`.

### Syntax

- ✅ `not` / `only` prefixes (e.g. `@media not screen`, `@media only screen`).
- ✅ `and` / `or` combinators, including nested parenthesized conditions.
- ✅ Boolean features — `(width)`, `(color)`.
- ✅ Plain features — `(width: 800px)`, `(min-width: 10px)`, `(max-width: 1000px)`.
- ✅ Range syntax — `(width > 600px)`, `(400px <= width <= 800px)`, `(width >= 600px)`.
- ✅ An empty media query list evaluates to true.

### Not supported

Unknown media features are treated as "general-enclosed" and never match, so modern features such
as `prefers-*` (`prefers-color-scheme`, `prefers-reduced-motion`, …), `grid`, `update`,
`scripting`, `display-mode`, `scan`, and `overflow-block`/`overflow-inline` are **not** supported.

### Test coverage

| Feature | Active tests |
|---|---|
| Media queries | [media.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/media.htm) |
| Media dependencies | [css21/media-dependency-001.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/css21/media-dependency-001.htm) … `media-dependency-017.htm` (17 files) |
| Interaction features | [media-hover.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/media-hover.htm), [media-pointer.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/media-pointer.htm), [media-any-hover.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/media-any-hover.htm) |
| Font-relative units | [media-rem-unit.htm](https://github.com/litehtml/litehtml-tests/blob/main/render/media-rem-unit.htm) |
