# gen_desktop.py — Production Reference Manual

**Version 2.0.0 · Schema `cppux/v1` · Single-file Python compiler, styler, packager, and image assembler**
**Part of the LOWL / gen_kernel software-printing pipeline**

---

## Part I — Foundations

### 1. What the program is

`gen_desktop.py` is the declarative front end of the desktop pipeline. It consumes one YAML device definition and produces a validated component model, a fully resolved style system, and a rebuildable C++20 project; from that project it can produce delivery packages and bootable media. It is a single self-contained Python file whose only third-party dependency is PyYAML. Everything else it needs — compilers, CMake, GRUB tooling, `qemu-img`, the upstream CXScript compiler — it discovers on the host and reports honestly when absent.

The program occupies a precise position in the larger factory chain. `gen_kernel.py` builds and signs the kernel and emits a handoff directory containing `kernel_manifest.json`; `gen_desktop.py` consumes that manifest at the image stage and contributes the desktop application, its resources, and its styling. Component plugins produced by `gen_data_component.py` and cipher components produced by `gcgen.py` are discovered through the same capability-probe contract this program uses for its own plugins, so all four factories speak one describing language.

Three boundaries are deliberate and enforced rather than aspirational. First, the program never downloads anything implicitly: acquisition requires explicit `--download` authorization, and a missing dependency is a fatal, actionable error rather than a silent skip. Second, CXScript bytecode compilation is delegated to the upstream `gen-desktop` CLI; this program validates script policy, bundles sources, records hashes, and embeds produced bytecode, but it does not contain a second parser. Third, no code path writes to a block device. USB media creation is a separate, administrator-privileged process; requesting `usb` as an output format is a validation error.

### 2. Requirements and installation

Python 3.9 or newer is required; the program avoids syntax newer than that so it runs on conservative build hosts. PyYAML 6.0 is the sole Python dependency; if it is missing the program exits immediately with code 10 and the diagnostic `E900`. Install with `pip install pyyaml`, or place the file alongside a virtual environment that provides it.

Beyond Python, requirements are stage-scoped. Emission (`build --emit-only`) needs nothing but Python and PyYAML. Native compilation needs CMake 3.16 or newer and a C++20 compiler (GCC 12+, Clang 16+, or MSVC 19.30+), plus a cppux/ui SDK or a CPPUX source checkout. VM/hybrid script modes additionally need the upstream `gen-desktop` binary on `PATH`. Packaging beyond tar/zip/cxpkg needs the respective packaging tool. Image assembly needs `grub-mkrescue` and `xorriso` for ISO, and `qemu-img` for virtual-machine formats. Run `doctor` at any time to see exactly which of these are present.

Installation is copying the file. There is no setup step, no package build, and no state written outside the output directory and the asset cache at `~/.cache/gen_desktop/assets`.

### 3. Quick start

```bash
python gen_desktop.py schema > device.yaml     # annotated example definition
python gen_desktop.py doctor                   # probe the environment
python gen_desktop.py lint device.yaml --strict
python gen_desktop.py styles device.yaml --theme dark --state hover
python gen_desktop.py build device.yaml --out out --emit-only
python gen_desktop.py build device.yaml --out out --sdk ../cppux-native
python gen_desktop.py package device.yaml --format cxpkg --out out
python gen_desktop.py image device.yaml --out out \
    --kernel-manifest ../build/kernel-out/kernel_manifest.json
```

---

## Part II — Command Reference

### 4. Global conventions

Every command returns a process exit code drawn from a fixed table: **0** success, **1** validation failure, **2** usage error, **4** compile or link failure, **6** asset failure, **7** acquisition failure, **8** packaging or image failure, **10** missing dependency. Code 10 is reserved and never reused; a CI system can distinguish "your definition is wrong" from "this machine lacks a tool" purely from the exit status.

Diagnostics carry stable codes grouped by domain: `E0xx` schema, `E2xx` target and runtime, `E3xx` styles, tokens, selectors and script policy, `E4xx` components and script bundling, `E6xx` secrets and assets, `E8xx` packaging and images, `E9xx` dependencies. Warnings use `W` prefixes and are promoted to errors by `--strict` wherever that flag is offered. Two commands accept `--report json`, which emits diagnostics as a JSON array on stdout instead of human text on stderr, for machine consumption.

Three commands accept `--dry-run`: `build`, `package`, and `image`. In this mode every external command is printed with a `$` prefix but not executed, and file-writing side effects that depend on external tools are skipped. It is the correct way to audit what a build would do before granting it tool access.

### 5. `doctor` — environment probe

```
gen_desktop.py doctor [--lib auto|cppux|ui] [--sdk DIR ...]
```

`doctor` prints the program version and host platform, confirms Python and PyYAML versions, then probes each external tool the program can invoke: `g++`, `clang++`, `cl`, `cmake`, `ninja`, `make`, `xorriso`, `grub-mkrescue`, `qemu-img`, `cpio`, `dpkg-deb`, and `gen-desktop`. Each is reported `OK` with its resolved path or `MISS`. It then probes for the runtime SDK under **both** names independently, reporting header and library locations for `cppux` and for `ui` separately, so you can see whether a rename has left one of the two discoverable.

`--lib` restricts the SDK probe to one name or leaves it at `auto` (cppux first, then ui). `--sdk` is repeatable and prepends directories to the search roots ahead of the defaults. `doctor` always exits 0; it is a report, not a gate. Use it in CI as an informational step and rely on `build` to enforce dependency presence.

### 6. `lint` — validation gate

```
gen_desktop.py lint FILE [--strict] [--theme NAME] [--report text|json]
```

`lint` is the CI gate. It loads and validates the definition, parses import contracts from referenced scripts, then constructs the style engine for **every declared theme** and computes styles across five interaction states — base, hover, focus, active, disabled. This breadth matters: a malformed declaration hiding in a `:hover` rule or a dark-theme override fails the gate exactly as loudly as one in the base path. If no themes are declared, the picked theme is validated alone.

`--strict` promotes warnings to errors, which is the recommended setting for CI; the most common promotion is `W451`, a script source that does not yet exist. `--theme` does not restrict validation to one theme — it influences theme picking when no themes exist. `--report json` emits the diagnostic array for machine parsing. On success it prints the number of themes validated; on failure it exits 1.

### 7. `schema` — definition template and JSON Schema

```
gen_desktop.py schema [--json]
```

Without flags, `schema` prints a complete, annotated example definition covering tokens, two themes with an extends chain and adaptive block, five style rules including state selectors, a component tree, shell taskbar sugar, both script forms, icons, and an image block. It is the fastest way to start a new device definition and the canonical reference for field spelling.

With `--json` it emits a JSON Schema (draft 2020-12) describing the document: required top-level keys, the eleven device kinds, the metadata name pattern, target enums, runtime library enum, and the permitted image format list. Feed this to an editor for completion and inline validation.

### 8. `migrate` — definition upgrade

```
gen_desktop.py migrate FILE [-o OUTPUT]
```

`migrate` rewrites an older definition to the current schema. It sets `apiVersion` to `cppux/v1` and maps legacy kind aliases (`desktop` → `full_desktop`, `panel` → `dashboard`, `hmi` → `industrial_hmi`). Without `-o` it rewrites the file in place; with `-o` it writes a new file and leaves the original untouched, which is the safer choice in a repository. Style property names are normalized from hyphenated to underscored form at load time, so migration does not need to rewrite declarations.

### 9. `fetch` — asset acquisition and lockfile

```
gen_desktop.py fetch FILE [--download] [--offline]
```

`fetch` walks the `assets:` list. Path assets are hashed in place. URL assets are downloaded into `~/.cache/gen_desktop/assets`, keyed by the SHA-256 of the URL, and verified against the declared `sha256` pin when one is present. The result is written to `cppux.lock.json` beside the definition, recording target path, hash, origin, and cache location for every asset.

`--download` is the explicit authorization to acquire; without it, an uncached URL asset raises `E920` and exits 10. `--offline` forbids network access entirely: an uncached asset becomes `E603` rather than a download attempt. A hash mismatch is `E604` and exits 7. The intended workflow is `fetch --download` once on a connected machine, commit the lockfile, then build with `--offline` everywhere else.

### 10. `themes` — theme inventory

```
gen_desktop.py themes FILE
```

For each declared theme, `themes` resolves its extends chain and reports the merged token count, the concatenated rule count, and the effective adaptive block. This is the fastest way to understand what an inheritance chain actually contributes — particularly when a child theme appears to override nothing because its parent already set the same values.

### 11. `styles` — computed style inspection

```
gen_desktop.py styles FILE [--theme NAME] [--node ID] [--state STATE] [--json]
```

`styles` is the styler's inspection surface and the primary debugging tool. It resolves the full cascade for one theme and one state and prints, for every node, the complete computed style: defaults, inherited values, matched rules in specificity order, inline overrides, token substitutions, and adaptive adjustments, all applied.

`--node` restricts output to a single component id. `--state` selects the interaction state and accepts `base`, `hover`, `focus`, `active`, `disabled`, `checked`, `selected`. `--json` emits a single object containing the theme name, state, the fully resolved token map, and every node's computed style — suitable for diffing between commits to catch unintended visual regressions. Human-readable output prints one block per node with aligned property columns.

### 12. `preview` — headless SVG rendering

```
gen_desktop.py preview FILE OUT.svg [--theme NAME] [--state STATE]
```

`preview` renders an approximation of the styled tree to SVG. It walks the component tree, laying nodes out in a vertical flow, and draws each as a rectangle using its computed background color and corner radius, with text labels drawn using the computed foreground color and font size. It is explicitly an approximation of computed styles, not a pixel-accurate render of the production compositor; use it to verify that a theme produces the intended palette and spacing, and use the native runtime for fidelity. SVG output was chosen because it is produced with no external dependency and is diffable in review.

### 13. `components` — catalog and plugin probe

```
gen_desktop.py components [--plugin-dir DIR ...]
```

Prints the built-in catalog in three groups — device kinds, containers, widgets — then scans plugin directories for shared libraries. For each plugin found it looks for a `describe.json` sidecar (same basename, `.describe.json` extension). A plugin with a readable manifest is reported with its ABI version and method count; a plugin without one is reported as **capabilities unverified** with warning `W404`. The program never assumes an unmanifested plugin is trustworthy. `--plugin-dir` is repeatable; the defaults are `plugins` and `./bin/plugins`.

### 14. `component` — producer scaffolding

```
gen_desktop.py component NAME [--kind KIND] [--from-import FILE] [--out DIR]
```

Scaffolds a component producer: a header declaring a class deriving from the cppux abstract plugin template, an ABI bridge source with the export macros, an implementation source with lifecycle stubs and a typed-failure `invoke`, a `describe.json` manifest, and a `CMakeLists.txt` building a shared library.

`--kind` sets the manifest kind and defaults to `service_component`. `--from-import` reads a device definition, parses its scripts' import declarations, and when a contract matches `NAME` (by module or object name) uses that contract's method signatures to populate the manifest instead of the default single `hello` method. This is the intended path from "a script declares what it needs" to "a producer skeleton that satisfies it." `--out` defaults to `./scaffold`.

### 15. `plugin new` — service plugin scaffolding

```
gen_desktop.py plugin new NAME [--out DIR]
```

A convenience alias for `component NAME --kind service_component`. It exists because plugin authoring is the common case and the shorter spelling reads better in documentation and shell history.

### 16. `icons` — icon registry

```
gen_desktop.py icons list
gen_desktop.py icons add [--dir DIR] FILE.svg ...
```

`list` prints the built-in icon name registry — thirty-eight names covering navigation, actions, status, and media. These names are what `icons.names` and component `icon` props reference; the registry is a naming contract, not artwork.

`add` copies user-supplied SVG files into the icon directory (`icons` by default, override with `--dir`) and prints each file's SHA-256. Only `.svg` files are accepted; others are skipped with a notice. The program never fabricates icon artwork: at build time, a referenced icon that has no file in the icon directory produces warning `W610` and is simply absent from the resource tree.

### 17. `bytecode` — script compilation delegate

```
gen_desktop.py bytecode SCRIPT -o OUTPUT.cxb
```

Invokes the upstream `gen-desktop bytecode` command to compile one `.cx` or `.ps` script to bytecode. If the upstream binary is not on `PATH`, this exits 10 with `E920`. The program deliberately contains no second CXScript parser; this command exists so the pipeline has a single, stable entry point for bytecode while the implementation lives in the compiler that owns the language.

### 18. `build` — emission and native compilation

```
gen_desktop.py build FILE [--out DIR] [--theme NAME] [--strict]
                     [--lib auto|cppux|ui] [--sdk DIR ...]
                     [--script-mode aot|vm|hybrid]
                     [--cppux-source DIR] [--build-cppux-plugin] [--cppux-vm-plugin LIB]
                     [--emit-only] [--download] [--offline] [--dry-run]
                     [--report text|json]
```

`build` is the central command. It validates the definition, resolves the picked theme, parses import contracts and probes plugins against them (unmatched imports produce `W404`), resolves the runtime SDK, fetches or verifies assets, and emits the project. Unless `--emit-only` is given it then configures and compiles with CMake.

`--out` sets the output directory (default `out`). `--theme` overrides theme selection. `--strict` promotes warnings during validation. `--lib` overrides the definition's `runtime.library` preference; `--sdk` prepends SDK search roots ahead of both the definition's `paths.sdk` and the built-in defaults.

`--script-mode` selects the backend: `aot` compiles core scripts into the application and links no VM; `vm` compiles scripts to bytecode and embeds them; `hybrid` keeps core scripts native while marked peripheral scripts become bytecode. Regardless of mode, `.ps` scripts are always VM — the schema forbids any other treatment. When VM or hybrid mode is active, each VM-eligible script is compiled through the upstream delegate and embedded as a byte array; a missing delegate is exit 10.

`--cppux-source` points at a CPPUX CMake source tree; the emitted CMake will `add_subdirectory` it and link the built `cppux` target rather than searching for a prebuilt SDK. `--build-cppux-plugin` additionally requests the `cppux_vm_plugin` target when it exists. `--cppux-vm-plugin` accepts an already-built plugin library path.

`--emit-only` stops after emission, which is the correct mode for CI artifact production and for the `gen_kernel` S8 handoff. `--download` and `--offline` govern asset acquisition as in `fetch`. `--dry-run` prints external commands without running them. When native compilation is requested and CMake, a compiler, or the SDK is absent, the command prints the `E920` list and exits 10 rather than producing a half-built artifact.

### 19. `package` — delivery artifacts

```
gen_desktop.py package FILE --format FMT [--format FMT ...] [--out DIR] [--dry-run]
```

Produces delivery packages from an already-emitted project. The output directory must contain `manifest.json`; otherwise the command exits 2 with `E822` instructing you to build first.

Three formats are implemented natively and require no external tool. `tar` produces a gzipped tarball of the whole output tree. `zip` produces a deflated zip of every file. `cxpkg` produces the pipeline's own package: a gzipped tar containing `manifest.json`, `describe.json`, `cppux.lock.json`, and the `gen`, `resources`, and `deploy` trees — everything needed to rebuild and audit, nothing else.

The remaining formats are tool-gated: `deb` (dpkg-deb), `rpm` (rpmbuild), `appimage` (appimagetool), `flatpak` (flatpak-builder), `snap` (snapcraft), `nsis` (makensis), `msi` (wixl), `dmg` (hdiutil), `pkg` (pkgbuild), `oci` (buildah). For these the program checks tool presence and then reports `E820`: the tool is available but the packaging recipe is not implemented in this program. This is an honest boundary, not a silent failure — those recipes belong to the upstream packager. An unrecognized format name is `E821` and exits 2.

### 20. `image` — bootable media assembly

```
gen_desktop.py image FILE --kernel-manifest PATH [--out DIR] [--formats LIST] [--dry-run]
```

Assembles bootable media from an emitted, compiled project and a `gen_kernel` kernel handoff. `--kernel-manifest` is required and must point at `kernel_manifest.json` inside a kernel-out directory; the program verifies the kernel file's SHA-256 against the manifest and, when a fallback kernel is declared, verifies it too. A missing file or mismatched hash is a validation failure (`E405`/`E406`/`E407`), never a warning.

The native application binary must already exist at `out/build/NAME` or `out/bin/NAME`; if it does not, the command exits 8 with `E830` telling you to build first. The program then stages an initramfs root containing the binary, the resource and deploy trees, and an `init` script implementing the CPU guard, and packs it with `cpio` in newc format.

`--formats` is a comma-separated override of the definition's `image.formats`. `iso` builds a GRUB rescue image containing the native kernel, the initramfs, an optional fallback kernel, and a generated `grub.cfg` with one menu entry per kernel. `raw` is the hybrid ISO byte stream, which is directly writable to media by a privileged tool. `qcow2`, `vmdk`, `vdi`, and `vhdx` are produced by converting that raw stream with `qemu-img`; they are bootable **media** images, not installed disks. Requesting VM formats without `iso` in the list is `E831`, because the ISO is the conversion source.

The footprint gate then sums the produced artifacts and compares against `image.footprint.max_mb`; exceeding it is `E810` and exits 8. Finally `image/image.json` records the produced formats, total bytes, ISA level, manifest path, and CPU-guard status. The command always prints a reminder that no USB was written.

---

## Part III — Definition File Reference

### 21. Document structure

A definition is a YAML mapping with `apiVersion: cppux/v1` and one of eleven `kind` values: `full_desktop`, `kiosk`, `touch_grid`, `embedded`, `signage`, `industrial_hmi`, `greeter`, `dashboard`, `eink`, `widget`, `ai_desktop`. The kind becomes the root node type of the component tree.

`metadata.name` is required and must match `[a-z][a-z0-9_-]{0,63}`; it becomes the CMake project name, the executable name, and the deploy file names, so the constraint is enforced rather than conventional. `metadata.version` is a free string recorded in the manifest.

`target` declares `platform` (`linux`, `windows`, `macos`), `render` (`drm`, `wayland`, `headless`, `auto`), `role` (`shell`, `application`), and `theme` (the default theme name). `runtime.library` selects the SDK name preference: `auto`, `cppux`, or `ui`. `paths` supplies `sdk` (extra SDK search roots), `plugins` (plugin probe directories), `icons` (icon source directory), and `assets`.

### 22. Tokens

Tokens are the single source of design truth, grouped by domain — `color`, `space`, `radius`, `font`, `shadow`, `motion` are conventions, not enforced categories. Any value may reference another token with `{group.name}` syntax. References resolve recursively; a reference cycle is `E312` and an unknown reference is `E310`, so a typo is a build failure rather than an unstyled control.

Shadow tokens may be written as structured maps with `offset_x`, `offset_y`, `blur`, `spread`, and `color`; flattening serializes them into the canonical shadow string. References work inside declarations and inside shorthands — `font: "600 14px/1.4 {font.ui}"` substitutes before validation, so the substituted value is held to exactly the same rules as a literal.

### 23. Themes and adaptation

A theme overrides token groups, appends style rules, and carries an `adaptive` block. `extends` forms a chain merged parent-first; cycles are `E313` and unknown parents are `E314`. Rules concatenate in the same order, so theme rules naturally win specificity ties against base rules.

Theme selection precedence is: CLI `--theme`, then `target.theme`, then `light` if declared, then the first declared theme, then `default`.

The adaptive block makes accessibility declarative. `font_scale` (float, default 1.0) multiplies pixel font sizes across the whole computed tree. `reduced_motion` (bool) strips every transition and animation property from every computed style. `contrast: high` runs a WCAG relative-luminance check on each node's resolved foreground/background pair and, when the ratio falls below 7:1 and the background is opaque, flips the text color to whichever of black or white contrasts better. These are computed-style transforms, not source edits, so one definition serves every user.

### 24. Styles, selectors, and the cascade

A style rule is `{selector, style}`. Selectors support element names, `#id`, `.class`, and `:state` compounds joined by descendant combinators (`window #title`, `panel .primary:hover`). Specificity is the familiar triple flattened to an integer: each id weighs 100, each class and state 10, an element name 1. Ties break by source order, with theme rules ordered after base rules. Inline `style:` on a component instance always wins.

Computation is a root-first traversal so inheritance is real: the inheritable set flows from each parent's **computed** style, meaning a token-substituted, adaptive-scaled value inherits correctly rather than re-resolving. The inheritable properties are `color`, `font_family`, `font_size`, `font_weight`, `font_style`, `line_height`, `letter_spacing`, `word_spacing`, `text_align`, `text_transform`, `white_space`, `direction`, `cursor`, and `visibility`.

Recognized states are `hover`, `focus`, `focus_visible`, `active`, `disabled`, `checked`, `selected`, `root`, `first_child`, `last_child`. The structural three are derived from the tree automatically. An unknown state in a selector is `E321`; an unparseable selector is `E320`.

### 25. Units and colors

Lengths accept `px`, `pt`, `em`, `rem`, `dp`, `vw`, `vh`, and `%`. A bare nonzero number is normalized to pixels so intent is never ambiguous in emitted tables. Properties typed `length_auto` also accept `auto`; properties typed `length_nopct` reject percentages.

Colors accept `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb()`, `rgba()`, `hsl()`, `hsla()`, thirty-one named colors, `transparent`, and `currentcolor`. HSL is converted through the standard HLS transform; alpha is clamped to 0–1.

### 26. Property reference

**Layout.** `display` (block, flex, grid, inline, inline_block, none, contents), `position` (static, relative, absolute, fixed, sticky), `box_sizing` (content_box, border_box), `top`/`right`/`bottom`/`left` (length or auto), `width`/`height`/`min_width`/`max_width`/`min_height`/`max_height` (length or auto), `aspect_ratio` (string), `overflow`/`overflow_x`/`overflow_y` (visible, hidden, auto, scroll, clip), `z_index` (integer).

**Flex and grid.** `flex_direction`, `flex_wrap`, `justify_content`, `align_items`, `align_content`, `align_self`, `flex_grow`, `flex_shrink`, `flex_basis`, `gap`, `row_gap`, `column_gap`, `grid_template_columns`, `grid_template_rows`, `grid_template_areas`, `grid_column`, `grid_row`.

**Spacing.** `margin_top/right/bottom/left` (length or auto), `padding_top/right/bottom/left` (length, no auto).

**Border and outline.** `border_width`/`color`/`style` plus per-side variants; `border_radius` plus four corner variants `border_top_left_radius`, `border_top_right_radius`, `border_bottom_right_radius`, `border_bottom_left_radius`; `outline_width`, `outline_color`, `outline_style`, `outline_offset`. Border styles are none, solid, dashed, dotted, double, groove, ridge.

**Background and effects.** `background_color`, `background_image`, `background_size`, `background_position`, `background_repeat`, `backdrop_filter`, `filter`, `mix_blend_mode`, `opacity` (0–1, range-checked), `box_shadow`, `text_shadow`, `transform`, `transform_origin`, `visibility`, `cursor`, `pointer_events`, `user_select`.

**Text.** `color`, `font_family`, `font_size`, `font_weight` (keyword or 100–900), `font_style`, `line_height`, `letter_spacing`, `word_spacing`, `text_align`, `text_decoration`, `text_transform`, `white_space`, `text_overflow`, `direction`.

**Motion.** `transition_property`, `transition_duration`, `transition_timing_function`, `transition_delay`, `animation`, `animation_duration`, `animation_iteration_count`.

Defaults are conservative and explicit: `display: block`, `position: static`, `opacity: 1`, `color: #111318`, `font_family: Inter, system-ui, sans-serif`, `font_size: 14px`, `font_weight: 400`, `line_height: 1.5`, `background_color: transparent`, `border_style: none`, `border_width: 0px`, `border_radius: 0px`, `visibility: visible`, `cursor: auto`, `z_index: 0`, `flex_grow: 0`, `flex_shrink: 1`, `box_sizing: content_box`. An unstyled tree is therefore still legible.

### 27. Shorthands

Shorthands expand before validation, and every expanded longhand is validated individually, so a malformed shorthand reports the exact offending property.

| Shorthand | Expansion rule |
|---|---|
| `margin`, `padding`, `inset` | one-to-four value clock rule → top/right/bottom/left |
| `border_radius` | one-to-four values → four corners |
| `border` | classifies parts in any order into width/style/color, then fans to sides where unset |
| `font` | `[style] [weight] size[/line-height] family` |
| `background` | color if parseable as color, else image |
| `flex` | one-to-three values → grow, shrink, basis |
| `flex_flow` | direction and wrap keywords in any order |
| `gap` | one or two values → row_gap, column_gap |
| `transition` | comma-separated clauses; two time values are duration then delay |

### 28. Components and the tree

The catalog has three groups. **Kinds** (eleven, listed in §21) root the tree. **Containers** — `window`, `panel`, `grid`, `flex`, `scroll`, `stack`, `group` — accept children. **Widgets** are leaves: `button`, `icon`, `label`, `image`, `textbox`, `slider`, `toggle`, `select`, `progress`, `separator`, `canvas`, `chart`, `clock`, `tooltip`, `webview`, `app_launcher`, `tray`, `workspace_switcher`, `notification_center`, `taskbar_buttons`.

Special child rules override the defaults: `taskbar` accepts widgets plus `menu`; `list` accepts only `list_item`; `menu` accepts `menu_item` and `separator`; `list_item` accepts containers and widgets; `menu_item` accepts nothing. Required props are `image.src`, `webview.url`, and `chart.source`. Component ids must be globally unique; omitted ids are synthesized from type and index.

Each type carries a capability list recorded in `describe.json`: buttons report click/hover/focus/key, canvases report paint/pointer/hit_test, windows report the full move/resize/close/focus/minimize/maximize lifecycle, and so on. Violations produce `E400`–`E404` with the offending path.

`shell.taskbar` is sugar that synthesizes a taskbar node with `position`, `height`, and `auto_hide` props and one child per declared item, validating each item type against the taskbar's allowed set.

### 29. Scripts

`scripts:` entries are either a bare source string or a mapping with `source`, `mode`, `sandbox`, and `fuel`. Extension determines policy: `.cx` may be `aot`, `vm`, or `hybrid` (default `aot`); `.ps` is **VM-only** and any other mode is `E351`; `.py` and `.lowl` pass through with their engine recorded. Unsupported extensions are `E350`. A source that does not exist yet is warning `W451` at lint time but fatal `E452` at build time, matching the rule that nothing is discovered at runtime.

### 30. Imports and capability contracts

The program parses `from "lib:NAME" import OBJ:` declarations and following indented `def` lines from `.cx` and `.ps` sources, producing contracts of module, object, and method signatures. At build time each contract is checked against discovered plugin manifests; an unmatched import produces `W404` rather than a silent assumption. The `component --from-import` command consumes the same parse to scaffold a matching producer.

### 31. Assets, icons, and secrets

Assets are `{path}` or `{url, sha256, target}` entries; see §9 for acquisition semantics. Icons are declared by name in `icons.names` and referenced by component `icon` props; the build tree-shakes to the union of both and copies only those files that exist.

The secret rule is enforced across the whole document: any key matching `password`, `passwd`, `secret`, `token`, `api_key`, `access_key`, or `private_key`, and any value under an `auth:` mapping, must be a reference of the form `vault://…`, `sealed:…`, or `env:…`. A literal is `E601` and fails validation. This makes the definition safe to commit.

### 32. Image and deploy blocks

`image.formats` lists output formats; `usb` is rejected with `E801`. `image.footprint.max_mb` sets the gate. `deploy.systemd` and `deploy.desktop_entry` (both default true) control emission of the unit file and desktop entry; `deploy/launch.sh` is always emitted.

---

## Part IV — Emission, Build, and Runtime Contract

### 33. Emitted artifacts

A build writes: `gen/app.cpp`, `gen/ui_model.hpp`, `gen/ui_theme.cpp`, `gen/ui_tree.cpp`, and — in VM or hybrid mode — `gen/vm_boot.cpp` plus `gen/vm/*.cxb`; `CMakeLists.txt`, `build.sh`, `build.bat`; `resources/scripts/*` and `resources/icons/*`; `deploy/NAME.service`, `deploy/NAME.desktop`, `deploy/launch.sh`; and four JSON documents: `describe.json` (capability manifest), `styles.resolved.json` (base-state computed styles), `cppux.lock.json` (asset provenance), and `manifest.json` (SHA-256 per emitted file). Once emitted, the tree rebuilds with CMake alone — no Python, no network.

### 34. Dual-name runtime resolution

Name resolution happens at three independent layers. At **tool** time the SDK probe searches `cppux.h`/`ui.h` and `libcppux`/`libui` in preference order and passes the discovered root to CMake as `GEN_UI_SDK`. At **CMake** time `GEN_UI_LIB=cppux|ui|auto` selects which `find_path`/`find_library` names are `REQUIRED`. At **compile** time the generated `app.cpp` uses `__has_include(<cppux.h>)` then `<ui.h>` and aliases the found namespace to `ui`, so identical generated source builds against either library on any OS. If neither header exists the compiler emits an explicit `#error` naming both candidates.

CMake cache variables are `GEN_UI_LIB`, `GEN_UI_SDK`, `GEN_CPPUX_SOURCE`, `GEN_BUILD_CPPUX_PLUGIN`, and `GEN_SCRIPT_MODE`; non-AOT modes add the `GEN_SCRIPT_MODE_VM` compile definition.

### 35. Runtime adapter contract

The generated application talks to the runtime through four entry points the runtime must provide: `ui::app::create(argc, argv)`, `ui::app::apply_theme(app, gen::Theme)`, `ui::app::build(app, gen::Node)`, and `ui::app::run(app)`. The `gen::Theme` and `gen::Node` structures are plain, dependency-free types declared in the emitted `ui_model.hpp`. In VM modes `gen::vm_boot(void* app)` is additionally called; its body documents the `ui::vm::load_bytecode(app, data, size, fuel, sandbox)` contract the VM host must satisfy. This mirrors the upstream project's own documented runtime boundary.

---

## Part V — Operations

### 36. Reproducible and offline workflow

Run `fetch --download` once on a connected machine and commit `cppux.lock.json`. Thereafter `build --offline` consumes only cached assets. Commit `styles.resolved.json` alongside the definition so reviewers can diff computed styles directly. The emitted `manifest.json` hashes every generated file, making a rebuild auditable without re-running Python.

### 37. CI recipe

```bash
python gen_desktop.py lint device.yaml --strict --report json
python gen_desktop.py build device.yaml --out out --emit-only --offline
python gen_desktop.py package device.yaml --format cxpkg --out out
```

Gate on exit codes: 1 means the definition is wrong, 10 means the runner lacks a tool, 4 means compilation failed. Image assembly is normally a separate, privileged-adjacent job that also has the kernel handoff available.

### 38. Troubleshooting

`E920` at build with `--emit-only` absent means CMake, a compiler, or the SDK is missing — run `doctor`, then pass `--sdk` or `--cppux-source`. `W901` during emission is informational: no SDK was found, but emission continues and native build will need one. `E830` at image means the binary was never compiled. `E831` means VM formats were requested without `iso`. `E810` means the footprint gate tripped; reduce resources or raise `max_mb`. `E601` on an auth field means a literal secret was committed — replace it with a `vault://` reference.

---

## Appendix A — Diagnostic index

| Code | Meaning |
|---|---|
| E001 / E002 | Definition unreadable / not a mapping |
| E003 / E004 / E010 | apiVersion / kind / metadata.name invalid |
| E201 / E202 | target enum / runtime.library invalid |
| E310 / E312 | Unknown token reference / token cycle |
| E311 / E315 | Bad shorthand / property validation failure |
| E313 / E314 | Theme extends cycle / unknown theme |
| E320 / E321 | Selector unparseable / unknown state |
| E350 / E351 / E352 | Unsupported script form / `.ps` not VM / `.cx` mode invalid |
| E400–E404 | Component mapping / unknown type / child rule / required prop / duplicate id |
| E452 | Script source missing at build time |
| E601–E604 | Literal secret or missing asset path / asset needs url or path / offline uncached / hash mismatch |
| E801 / E810 | USB requested / footprint exceeded |
| E820 / E821 / E822 | Packaging recipe unavailable / unknown format / build first |
| E830 / E831 | Binary not built / VM conversion needs ISO |
| E900 / E920 | PyYAML missing / missing tool or unauthorized download |
| W404 / W451 / W610 / W901 | Unverified plugin or import / script not present yet / icon missing / no SDK found |

## Appendix B — Exit codes

**0** success · **1** validation · **2** usage · **4** compile/link · **6** asset · **7** acquisition · **8** package/image · **10** missing dependency.

---

This manual describes the program as implemented. Where a capability is delegated or not implemented — CXScript compilation, external packaging recipes, USB writing — the manual says so plainly rather than implying coverage, because a production manual's first duty is to be trustworthy about boundaries.
