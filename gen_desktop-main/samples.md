Below are twelve complete `cppux/v1` definitions in the exact format `gen_desktop.py` consumes: **ten PC desktops** (including the AI desktop), **one phone shell**, and **one headless server profile**. Every kind, component type, style property, selector state, and icon name is drawn from the catalog the program actually validates.

| File | Kind | Role | Purpose |
|---|---|---|---|
| `classic-workstation.yaml` | full_desktop | shell | Taskbar-bottom office PC |
| `modern-dock.yaml` | full_desktop | shell | Top bar + blurred dock |
| `tiling-keyboard.yaml` | full_desktop | shell | Keyboard-driven tiling grid |
| `ai-desktop.yaml` | **ai_desktop** | shell | Local-model assistant workspace |
| `devops-dashboard.yaml` | dashboard | shell | Metrics, services, alerts |
| `public-kiosk.yaml` | kiosk | shell | Locked-down public terminal |
| `retail-pos.yaml` | touch_grid | shell | Grocery / retail point of sale |
| `industrial-hmi.yaml` | industrial_hmi | shell | SCADA mimic, alarms, trends |
| `transit-signage.yaml` | signage | shell | Departures board, no input |
| `eink-reader.yaml` | eink | shell | Monochrome, zero-animation reader |
| `phone-shell.yaml` | touch_grid | shell | Handset home / shade / dock |
| `server-headless.yaml` | dashboard | application | Headless admin surface for gen_webserver |

**One validator patch first.** The secret regex in v2.0.0 matches the substring `token`, so it wrongly treats the design-token section `tokens:` as credential-bearing. Apply this before linting:

```python
SECRET_KEY_RE = re.compile(
    r"(^|_)(password|passwd|secret|token|api_key|access_key|private_key)(_|$)", re.I)
```

---

### 1. Classic Workstation

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: classic-workstation, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: light }
runtime: { library: auto }
paths: { sdk: [../cppux-native, ../ui-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#eef2f7", surface: "#ffffff", ink: "#111318", accent: "#0078D4", line: "#d7dde5" }
  space: { xs: 4px, sm: 8px, md: 16px, lg: 24px }
  radius: { sm: 6px, md: 12px }
  font: { ui: "Inter, system-ui, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  light:
    tokens: { color: { surface: "#ffffff", ink: "#111318", bg: "#eef2f7" } }
  dark:
    extends: light
    tokens: { color: { surface: "#1a1f2b", ink: "#ECEFF4", bg: "#0b1220", line: "#2a3242" } }
    adaptive: { contrast: normal, font_scale: 1.0, reduced_motion: false }
styles:
  - selector: window
    style: { background: "{color.surface}", border_radius: "{radius.md}", padding: "{space.md}",
             border: "1px solid {color.line}", box_shadow: "0 8px 24px rgba(0,0,0,0.22)" }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 14px, line_height: "1.5" }
  - selector: button
    style: { background: "{color.accent}", color: white, padding: "10px 18px", border: none,
             border_radius: "{radius.sm}", cursor: pointer, transition: "background 0.2s ease" }
  - selector: "button:hover"
    style: { background: "#3391DD" }
  - selector: "button:disabled"
    style: { opacity: 0.5, cursor: not_allowed }
  - selector: taskbar
    style: { background: "{color.surface}", padding: "0 {space.md}",
             border_top_width: 1px, border_top_style: solid, border_top_color: "{color.line}" }
  - selector: "#title"
    style: { font_size: 20px, font_weight: "700" }
components:
  - type: window
    id: main
    props: { title: "Workstation" }
    children:
      - { type: label, id: title, props: { text: "Good morning" } }
      - type: panel
        id: actions
        style: { display: flex, gap: "{space.sm}", margin_top: "{space.md}" }
        children:
          - { type: button, id: files, props: { text: "Files", icon: folder } }
          - { type: button, id: term, props: { text: "Terminal", icon: terminal } }
          - { type: button, id: prefs, props: { text: "Settings", icon: settings } }
shell:
  taskbar:
    position: bottom
    height: 48px
    items:
      - { type: app_launcher, props: { icon: apps } }
      - { type: taskbar_buttons }
      - { type: tray }
      - { type: clock, props: { format: "%H:%M" } }
scripts:
  - { source: main.cx, mode: aot }
  - { source: user.ps, mode: vm, sandbox: strict, fuel: 300000 }
icons: { names: [apps, folder, terminal, settings, search, power, notifications] }
assets: []
image: { formats: [iso, qcow2], footprint: { max_mb: 250 } }
deploy: { systemd: true, desktop_entry: true }
```

### 2. Modern Dock

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: modern-dock, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#0a0a0f", surface: "#14161f", ink: "#ECEFF4", accent: "#0A84FF", line: "#2a2f3d" }
  space: { sm: 8px, md: 16px, lg: 24px }
  radius: { sm: 10px, md: 16px, lg: 28px }
  font: { ui: "Inter, system-ui, sans-serif" }
themes:
  light:
    tokens: { color: { bg: "#f2f4f8", surface: "#ffffff", ink: "#111318", line: "#dfe4ec" } }
  dark:
    extends: light
    tokens: { color: { bg: "#0a0a0f", surface: "#14161f", ink: "#ECEFF4", line: "#2a2f3d" } }
    adaptive: { contrast: normal, font_scale: 1.0, reduced_motion: false }
styles:
  - selector: panel
    style: { background: "{color.surface}", border_radius: "{radius.lg}", padding: "{space.md}" }
  - selector: "#topbar"
    style: { position: fixed, top: 0, left: 0, width: 100%, height: 32px, display: flex,
             align_items: center, justify_content: space_between, padding: "0 {space.md}",
             backdrop_filter: "blur(20px)", background: "rgba(20,22,31,0.72)", z_index: 100 }
  - selector: "#dock"
    style: { display: flex, gap: "{space.md}", justify_content: center, align_items: center,
             padding: "{space.sm} {space.lg}", border_radius: "{radius.lg}",
             backdrop_filter: "blur(28px)", background: "rgba(20,22,31,0.6)",
             box_shadow: "0 10px 30px rgba(0,0,0,0.45)" }
  - selector: icon
    style: { width: 40px, height: 40px, cursor: pointer, transition: "transform 0.18s ease" }
  - selector: "icon:hover"
    style: { transform: "scale(1.15)" }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 13px }
components:
  - type: panel
    id: topbar
    children:
      - { type: label, id: activities, props: { text: "Activities" } }
      - { type: clock, id: barclock, props: { format: "%a %H:%M" } }
      - { type: tray, id: bartray }
  - type: grid
    id: workspace
    style: { display: grid, grid_template_columns: "1fr 1fr", gap: "{space.lg}",
             padding: "{space.lg}", margin_top: 40px }
    children:
      - { type: canvas, id: preview_a, style: { height: 220px, border_radius: "{radius.md}" } }
      - { type: canvas, id: preview_b, style: { height: 220px, border_radius: "{radius.md}" } }
  - type: panel
    id: dock
    children:
      - { type: icon, id: d_files, props: { icon: folder } }
      - { type: icon, id: d_web, props: { icon: language } }
      - { type: icon, id: d_term, props: { icon: terminal } }
      - { type: icon, id: d_apps, props: { icon: apps } }
shell:
  taskbar: { position: bottom, height: 72px, auto_hide: true, items: [ { type: app_launcher } ] }
scripts:
  - { source: shell.cx, mode: aot }
  - { source: gestures.ps, mode: vm, sandbox: strict, fuel: 200000 }
icons: { names: [folder, language, terminal, apps, search, notifications, volume_up, network_wifi] }
assets: []
image: { formats: [iso, qcow2], footprint: { max_mb: 240 } }
deploy: { systemd: true, desktop_entry: true }
```

### 3. Tiling Keyboard-Driven

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: tiling-keyboard, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#10131a", surface: "#161a22", ink: "#d6dae2", accent: "#7aa2f7", line: "#2b3040" }
  space: { gap: 6px, pad: 10px }
  radius: { tile: 4px }
  font: { mono: "JetBrains Mono, monospace", ui: "Inter, sans-serif" }
themes:
  dark:
    tokens: { color: { bg: "#10131a", surface: "#161a22", ink: "#d6dae2" } }
    adaptive: { contrast: high, font_scale: 1.0, reduced_motion: true }
styles:
  - selector: "#tiles"
    style: { display: grid, grid_template_columns: "2fr 1fr", grid_template_rows: "1fr 1fr",
             grid_template_areas: "\"main side\" \"main stack\"", gap: "{space.gap}",
             height: 100%, padding: "{space.gap}" }
  - selector: window
    style: { background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.tile}", padding: "{space.pad}", overflow: hidden }
  - selector: "window:focus"
    style: { border_color: "{color.accent}", border_width: 2px }
  - selector: "#main"
    style: { grid_area: main, grid_column: "1", grid_row: "1 / 3" }
  - selector: "#status"
    style: { display: flex, justify_content: space_between, align_items: center, height: 22px,
             font_family: "{font.mono}", font_size: 12px, color: "{color.ink}",
             background: "{color.bg}", padding: "0 {space.pad}" }
  - selector: label
    style: { font_family: "{font.mono}", font_size: 12px, color: "{color.ink}" }
components:
  - type: panel
    id: status
    children:
      - { type: label, id: ws, props: { text: "1:code  2:web  3:mail" } }
      - { type: label, id: load, props: { text: "cpu 12%  mem 3.1G" } }
      - { type: clock, id: tclock, props: { format: "%H:%M:%S" } }
  - type: grid
    id: tiles
    children:
      - { type: window, id: main, props: { title: "editor" } }
      - { type: window, id: side, props: { title: "terminal" } }
      - { type: window, id: stack, props: { title: "logs" } }
shell:
  taskbar: { position: top, height: 22px, items: [ { type: workspace_switcher } ] }
scripts:
  - { source: tiling.cx, mode: aot }
  - { source: keys.ps, mode: vm, sandbox: strict, fuel: 150000 }
icons: { names: [terminal, folder, close, menu] }
assets: []
image: { formats: [iso, qcow2], footprint: { max_mb: 180 } }
deploy: { systemd: true, desktop_entry: true }
```

### 4. AI Desktop

```yaml
apiVersion: cppux/v1
kind: ai_desktop
metadata: { name: ai-desktop, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native, ../ui-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#0b0f17", surface: "#141a24", ink: "#E6EDF3", accent: "#00D9FF",
           muted: "#8b98a8", line: "#243040" }
  space: { sm: 8px, md: 16px, lg: 24px }
  radius: { sm: 8px, md: 14px, pill: 24px }
  font: { ui: "Inter, system-ui, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  light:
    tokens: { color: { bg: "#f6f8fb", surface: "#ffffff", ink: "#111318", muted: "#5b6672" } }
  dark:
    extends: light
    tokens: { color: { bg: "#0b0f17", surface: "#141a24", ink: "#E6EDF3", muted: "#8b98a8" } }
    adaptive: { contrast: high, font_scale: 1.0, reduced_motion: false }
styles:
  - selector: "#prompt"
    style: { width: 100%, padding: "14px 18px", font_size: 16px, color: "{color.ink}",
             background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.pill}" }
  - selector: "#prompt:focus"
    style: { border_color: "{color.accent}", outline_width: 2px, outline_color: "{color.accent}" }
  - selector: "#agents"
    style: { width: 300px, background: "{color.surface}", border_radius: "{radius.md}",
             padding: "{space.md}", overflow_y: auto }
  - selector: "#transcript"
    style: { flex_grow: 1, background: "{color.surface}", border_radius: "{radius.md}",
             padding: "{space.lg}", overflow_y: auto, line_height: "1.65" }
  - selector: list_item
    style: { padding: "{space.sm}", border_radius: "{radius.sm}", cursor: pointer }
  - selector: "list_item:selected"
    style: { background: "rgba(0,217,255,0.14)" }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 14px }
  - selector: ".muted"
    style: { color: "{color.muted}", font_size: 12px }
  - selector: button
    style: { background: "{color.accent}", color: "#04121a", font_weight: "600",
             padding: "10px 20px", border: none, border_radius: "{radius.sm}", cursor: pointer }
components:
  - type: panel
    id: header
    style: { display: flex, justify_content: space_between, align_items: center, padding: "{space.md}" }
    children:
      - { type: label, id: model, props: { text: "local · assistant-8B · offline" } }
      - { type: progress, id: ctx, props: { value: 34, max: 100 } }
      - { type: toggle, id: tools, props: { label: "Tool use", checked: false } }
  - type: flex
    id: body
    style: { display: flex, gap: "{space.md}", padding: "0 {space.md}", height: 620px }
    children:
      - type: list
        id: agents
        children:
          - { type: list_item, id: a_writer, props: { text: "Writing assistant" } }
          - { type: list_item, id: a_code, props: { text: "Code review" } }
          - { type: list_item, id: a_data, props: { text: "Data analysis" } }
          - { type: list_item, id: a_ops, props: { text: "System operations" } }
      - type: panel
        id: transcript
        children:
          - { type: label, id: t_head, props: { text: "Session" } }
          - { type: canvas, id: viz, style: { height: 180px, margin_top: "{space.md}" } }
          - { type: chart, id: usage, props: { source: "gen_container://system/ai_usage", kind: line },
              style: { height: 160px, margin_top: "{space.md}" } }
  - type: panel
    id: composer
    style: { display: flex, gap: "{space.sm}", align_items: center, padding: "{space.md}" }
    children:
      - { type: textbox, id: prompt, props: { placeholder: "Describe the task…", multiline: true } }
      - { type: button, id: run, props: { text: "Run", icon: search } }
      - { type: button, id: stop, props: { text: "Stop", icon: close } }
shell:
  taskbar:
    position: bottom
    height: 44px
    items: [ { type: app_launcher }, { type: taskbar_buttons }, { type: tray }, { type: clock } ]
connections:
  points:
    - name: local_model
      kind: inference
      endpoint: http://127.0.0.1:8081/v1
      auth: { api_key: vault://ai/local_key }
      encryption: { transit: none, at_rest: "gcgen:vault_cipher" }
scripts:
  - { source: ai_shell.cx, mode: hybrid }
  - { source: ai_policy.ps, mode: vm, sandbox: strict, fuel: 300000 }
  - { source: agents.py }
icons: { names: [search, edit, info, settings, apps, close, check, warning, terminal] }
assets: []
image: { formats: [iso, qcow2], footprint: { max_mb: 400 } }
deploy: { systemd: true, desktop_entry: true }
```

### 5. DevOps Dashboard

```yaml
apiVersion: cppux/v1
kind: dashboard
metadata: { name: devops-dashboard, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#0d1117", surface: "#161b22", ink: "#c9d1d9", accent: "#2ea043",
           warn: "#d29922", bad: "#f85149", line: "#30363d" }
  space: { sm: 8px, md: 16px }
  radius: { card: 10px }
  font: { ui: "Inter, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  dark:
    tokens: { color: { bg: "#0d1117", surface: "#161b22", ink: "#c9d1d9" } }
    adaptive: { contrast: normal, font_scale: 1.0, reduced_motion: true }
styles:
  - selector: "#grid"
    style: { display: grid, grid_template_columns: "repeat(3, 1fr)", gap: "{space.md}",
             padding: "{space.md}" }
  - selector: panel
    style: { background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.card}", padding: "{space.md}" }
  - selector: chart
    style: { height: 180px, width: 100% }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 13px }
  - selector: ".metric"
    style: { font_family: "{font.mono}", font_size: 26px, font_weight: "700" }
  - selector: ".bad"
    style: { color: "{color.bad}" }
  - selector: list_item
    style: { display: flex, justify_content: space_between, padding: "6px 0",
             border_bottom_width: 1px, border_bottom_style: solid, border_bottom_color: "{color.line}" }
components:
  - type: grid
    id: grid
    children:
      - type: panel
        id: cpu
        children:
          - { type: label, id: cpu_l, props: { text: "CPU" } }
          - { type: label, id: cpu_v, classes: [metric], props: { text: "31%" } }
          - { type: chart, id: cpu_c, props: { source: "gen_container://metrics/cpu", kind: line } }
      - type: panel
        id: mem
        children:
          - { type: label, id: mem_l, props: { text: "Memory" } }
          - { type: label, id: mem_v, classes: [metric], props: { text: "12.4 GiB" } }
          - { type: chart, id: mem_c, props: { source: "gen_container://metrics/mem", kind: area } }
      - type: panel
        id: net
        children:
          - { type: label, id: net_l, props: { text: "Requests/s" } }
          - { type: label, id: net_v, classes: [metric], props: { text: "1 842" } }
          - { type: chart, id: net_c, props: { source: "gen_container://metrics/rps", kind: bar } }
  - type: panel
    id: services
    style: { margin: "{space.md}" }
    children:
      - { type: label, id: svc_h, props: { text: "Services" } }
      - type: list
        id: svc_list
        children:
          - { type: list_item, id: s_web, props: { text: "gen_webserver", status: "healthy" } }
          - { type: list_item, id: s_db, props: { text: "postgresql", status: "healthy" } }
          - { type: list_item, id: s_q, props: { text: "worker-queue", status: "degraded" } }
      - { type: progress, id: rollout, props: { value: 72, max: 100 } }
connections:
  points:
    - name: metrics
      kind: database
      engine: postgresql
      endpoint: metrics.internal:5432
      auth: { user: vault://db/metrics_user, password: vault://db/metrics_pass }
      tls: { verify: full, ca: vault://certs/internal_ca }
scripts:
  - { source: dashboard.cx, mode: aot }
  - { source: alerts.ps, mode: vm, sandbox: strict, fuel: 200000 }
  - { source: probe.py }
icons: { names: [warning, info, check, restart, settings, notifications] }
assets: []
image: { formats: [iso, qcow2], footprint: { max_mb: 200 } }
deploy: { systemd: true, desktop_entry: true }
```

### 6. Public Kiosk

```yaml
apiVersion: cppux/v1
kind: kiosk
metadata: { name: public-kiosk, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: light }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#f4f6f9", surface: "#ffffff", ink: "#101418", accent: "#1a73e8", line: "#d6dbe2" }
  space: { md: 20px, lg: 32px }
  radius: { btn: 14px }
  font: { ui: "Inter, system-ui, sans-serif" }
themes:
  light:
    tokens: { color: { bg: "#f4f6f9", surface: "#ffffff", ink: "#101418" } }
    adaptive: { contrast: high, font_scale: 1.25, reduced_motion: true }
styles:
  - selector: "#home"
    style: { display: flex, flex_direction: column, align_items: center, justify_content: center,
             gap: "{space.lg}", height: 100%, background: "{color.bg}" }
  - selector: button
    style: { min_width: 320px, min_height: 96px, font_size: 22px, font_weight: "600",
             background: "{color.accent}", color: white, border: none,
             border_radius: "{radius.btn}", cursor: pointer }
  - selector: "button:focus"
    style: { outline_width: 4px, outline_color: "#101418", outline_offset: 3px }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 20px, text_align: center }
  - selector: webview
    style: { width: 100%, height: 100%, border: none }
components:
  - type: panel
    id: home
    children:
      - { type: label, id: welcome, props: { text: "Library Catalog" } }
      - { type: button, id: search, props: { text: "Search the catalog", icon: search } }
      - { type: button, id: account, props: { text: "My account", icon: lock } }
      - { type: button, id: help, props: { text: "Ask for help", icon: help } }
      - { type: label, id: notice, props: { text: "Session ends after 5 minutes of inactivity" } }
  - type: webview
    id: catalog
    props: { url: "https://catalog.local/" }
    style: { visibility: hidden }
scripts:
  - { source: kiosk.cx, mode: aot }
  - { source: session_reset.ps, mode: vm, sandbox: strict, fuel: 100000 }
icons: { names: [search, lock, help, home, arrow_back] }
assets: []
image: { formats: [iso], footprint: { max_mb: 120 } }
deploy: { systemd: true, desktop_entry: false }
```

### 7. Retail Point of Sale

```yaml
apiVersion: cppux/v1
kind: touch_grid
metadata: { name: retail-pos, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: light }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#eef1f4", surface: "#ffffff", ink: "#14181d", accent: "#2e7d32", line: "#d3d9df" }
  space: { sm: 8px, md: 16px }
  radius: { tile: 12px }
  font: { ui: "Inter, system-ui, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  light:
    tokens: { color: { bg: "#eef1f4", surface: "#ffffff", ink: "#14181d" } }
    adaptive: { contrast: high, font_scale: 1.1, reduced_motion: true }
styles:
  - selector: "#layout"
    style: { display: grid, grid_template_columns: "2fr 1fr", gap: "{space.md}",
             height: 100%, padding: "{space.md}" }
  - selector: "#products"
    style: { display: grid, grid_template_columns: "repeat(4, 1fr)", gap: "{space.sm}",
             overflow_y: auto }
  - selector: button
    style: { min_height: 104px, font_size: 16px, font_weight: "600", background: "{color.surface}",
             color: "{color.ink}", border: "1px solid {color.line}",
             border_radius: "{radius.tile}", cursor: pointer }
  - selector: "button:active"
    style: { background: "{color.accent}", color: white }
  - selector: "#total"
    style: { font_family: "{font.mono}", font_size: 34px, font_weight: "700", text_align: right }
  - selector: list_item
    style: { display: flex, justify_content: space_between, padding: "10px 0", font_size: 16px }
components:
  - type: grid
    id: layout
    children:
      - type: grid
        id: products
        children:
          - { type: button, id: p1, props: { text: "Produce" } }
          - { type: button, id: p2, props: { text: "Bakery" } }
          - { type: button, id: p3, props: { text: "Dairy" } }
          - { type: button, id: p4, props: { text: "Meat" } }
          - { type: button, id: p5, props: { text: "Grains" } }
          - { type: button, id: p6, props: { text: "Canned" } }
          - { type: button, id: p7, props: { text: "Frozen" } }
          - { type: button, id: p8, props: { text: "Household" } }
      - type: panel
        id: cart
        style: { background: "{color.surface}", border_radius: "{radius.tile}", padding: "{space.md}" }
        children:
          - { type: label, id: cart_h, props: { text: "Current sale" } }
          - type: list
            id: lines
            children:
              - { type: list_item, id: l1, props: { text: "Organic Apples", amount: "3.99" } }
              - { type: list_item, id: l2, props: { text: "Whole Wheat Bread", amount: "4.50" } }
          - { type: separator, id: sep }
          - { type: label, id: total, props: { text: "8.49" } }
          - type: flex
            id: tender
            style: { display: flex, gap: "{space.sm}", margin_top: "{space.md}" }
            children:
              - { type: button, id: cash, props: { text: "Cash" } }
              - { type: button, id: card, props: { text: "Card" } }
              - { type: button, id: void, props: { text: "Void", icon: delete } }
connections:
  points:
    - name: store_db
      kind: database
      engine: postgresql
      endpoint: db.internal:5432
      database: grocery
      auth: { user: vault://db/pos_user, password: vault://db/pos_pass }
      tls: { verify: full, ca: vault://certs/internal_ca }
scripts:
  - { source: pos.cx, mode: aot }
  - { source: receipt.ps, mode: vm, sandbox: strict, fuel: 150000 }
icons: { names: [delete, check, close, store, search, lock] }
assets: []
image: { formats: [iso, raw], footprint: { max_mb: 140 } }
deploy: { systemd: true, desktop_entry: false }
```

### 8. Industrial HMI

```yaml
apiVersion: cppux/v1
kind: industrial_hmi
metadata: { name: industrial-hmi, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#0a0e12", surface: "#121820", ink: "#dbe3ea", accent: "#00b894",
           warn: "#ffb020", alarm: "#ff4d4f", line: "#26313d" }
  space: { sm: 8px, md: 16px }
  radius: { panel: 6px }
  font: { ui: "Inter, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  dark:
    tokens: { color: { bg: "#0a0e12", surface: "#121820", ink: "#dbe3ea" } }
    adaptive: { contrast: high, font_scale: 1.15, reduced_motion: true }
styles:
  - selector: "#mimic"
    style: { height: 420px, background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.panel}" }
  - selector: panel
    style: { background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.panel}", padding: "{space.md}" }
  - selector: ".value"
    style: { font_family: "{font.mono}", font_size: 28px, font_weight: "700" }
  - selector: ".alarm"
    style: { color: "{color.alarm}", font_weight: "700" }
  - selector: slider
    style: { width: 100%, min_height: 48px, cursor: pointer }
  - selector: toggle
    style: { min_height: 48px, min_width: 96px }
  - selector: list_item
    style: { display: flex, justify_content: space_between, padding: "8px 0", font_size: 15px }
components:
  - type: canvas
    id: mimic
    props: { scene: "line-1" }
  - type: grid
    id: panels
    style: { display: grid, grid_template_columns: "repeat(3, 1fr)", gap: "{space.md}",
             margin_top: "{space.md}" }
    children:
      - type: panel
        id: setpoints
        children:
          - { type: label, id: sp_l, props: { text: "Reactor setpoint" } }
          - { type: label, id: sp_v, classes: [value], props: { text: "72.5 °C" } }
          - { type: slider, id: sp, props: { min: 40, max: 120, value: 72.5, step: 0.5 } }
          - { type: toggle, id: pump, props: { label: "Pump P-101", checked: true } }
      - type: panel
        id: trends
        children:
          - { type: label, id: tr_l, props: { text: "Trend · 60 min" } }
          - { type: chart, id: trend, props: { source: "gen_container://hmi/trend", kind: line },
              style: { height: 200px } }
      - type: panel
        id: alarms
        children:
          - { type: label, id: al_l, classes: [alarm], props: { text: "Active alarms" } }
          - type: list
            id: alarm_list
            children:
              - { type: list_item, id: a1, classes: [alarm], props: { text: "P-102 pressure high" } }
              - { type: list_item, id: a2, props: { text: "Filter ΔP rising" } }
          - { type: button, id: ack, props: { text: "Acknowledge", icon: check } }
connections:
  points:
    - name: plc
      kind: fieldbus
      provider: opcua
      endpoint: opc.tcp://plc1.internal:4840
      auth: { user: vault://ot/hmi_user, password: vault://ot/hmi_pass }
      encryption: { transit: tls13 }
scripts:
  - { source: hmi.cx, mode: aot }
  - { source: interlocks.ps, mode: vm, sandbox: strict, fuel: 120000 }
icons: { names: [warning, check, lock, settings, power, info] }
assets: []
image: { formats: [iso, raw], footprint: { max_mb: 120 } }
deploy: { systemd: true, desktop_entry: false }
```

### 9. Transit Signage

```yaml
apiVersion: cppux/v1
kind: signage
metadata: { name: transit-signage, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#000000", surface: "#0b0b0b", ink: "#ffd400", accent: "#00e0ff", line: "#1c1c1c" }
  space: { md: 24px, lg: 40px }
  radius: { row: 4px }
  font: { ui: "Inter, system-ui, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  dark:
    tokens: { color: { bg: "#000000", ink: "#ffd400" } }
    adaptive: { contrast: high, font_scale: 1.6, reduced_motion: true }
styles:
  - selector: "#board"
    style: { display: flex, flex_direction: column, height: 100%, background: "{color.bg}",
             padding: "{space.lg}", cursor: none, pointer_events: none, user_select: none }
  - selector: "#head"
    style: { display: flex, justify_content: space_between, align_items: center,
             margin_bottom: "{space.md}" }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.mono}", font_size: 30px,
             letter_spacing: 1px, text_transform: uppercase }
  - selector: list_item
    style: { display: grid, grid_template_columns: "120px 1fr 200px 140px", align_items: center,
             padding: "14px 0", border_bottom_width: 1px, border_bottom_style: solid,
             border_bottom_color: "{color.line}" }
  - selector: "#ticker"
    style: { margin_top: "{space.md}", color: "{color.accent}", font_size: 24px,
             white_space: nowrap, overflow: hidden, text_overflow: ellipsis }
components:
  - type: panel
    id: board
    children:
      - type: panel
        id: head
        children:
          - { type: label, id: station, props: { text: "Central Station · Departures" } }
          - { type: clock, id: bigclock, props: { format: "%H:%M" } }
      - type: list
        id: rows
        children:
          - { type: list_item, id: r1, props: { time: "14:05", dest: "Northbound Express",
                                               platform: "3", status: "On time" } }
          - { type: list_item, id: r2, props: { time: "14:12", dest: "Harbour Line",
                                               platform: "1", status: "2 min late" } }
          - { type: list_item, id: r3, props: { time: "14:20", dest: "Airport Link",
                                               platform: "7", status: "Boarding" } }
      - { type: label, id: ticker, props: { text: "Service update · escalator maintenance at east concourse" } }
scripts:
  - { source: signage.cx, mode: aot }
  - { source: feed.ps, mode: vm, sandbox: strict, fuel: 100000 }
icons: { names: [info, warning, arrow_forward] }
assets: []
image: { formats: [iso, qcow2], footprint: { max_mb: 100 } }
deploy: { systemd: true, desktop_entry: false }
```

### 10. E-Ink Reader

```yaml
apiVersion: cppux/v1
kind: eink
metadata: { name: eink-reader, version: 1.0.0 }
target: { platform: linux, render: drm, role: shell, theme: light }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#f7f7f5", surface: "#ffffff", ink: "#111111", accent: "#333333", line: "#cccccc" }
  space: { sm: 8px, md: 20px, lg: 32px }
  radius: { none: 0px }
  font: { ui: "Inter, sans-serif", read: "Georgia, serif" }
themes:
  light:
    tokens: { color: { bg: "#f7f7f5", surface: "#ffffff", ink: "#111111" } }
    adaptive: { contrast: high, font_scale: 1.2, reduced_motion: true }
styles:
  - selector: panel
    style: { background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.none}", padding: "{space.md}" }
  - selector: "#reader"
    style: { font_family: "{font.read}", font_size: 19px, line_height: "1.75",
             color: "{color.ink}", max_width: 720px, margin: "0 auto", overflow_y: auto }
  - selector: button
    style: { background: "{color.surface}", color: "{color.ink}", border: "1px solid {color.ink}",
             border_radius: "{radius.none}", padding: "12px 20px", font_size: 16px, cursor: pointer }
  - selector: "button:focus"
    style: { outline_width: 3px, outline_color: "{color.ink}", outline_offset: 2px }
  - selector: list_item
    style: { padding: "12px 0", border_bottom_width: 1px, border_bottom_style: solid,
             border_bottom_color: "{color.line}", font_size: 16px }
components:
  - type: flex
    id: layout
    style: { display: flex, gap: "{space.lg}", padding: "{space.lg}", height: 100% }
    children:
      - type: panel
        id: library
        style: { width: 280px }
        children:
          - { type: label, id: lib_h, props: { text: "Library" } }
          - type: list
            id: books
            children:
              - { type: list_item, id: b1, props: { text: "Kernel Notes" } }
              - { type: list_item, id: b2, props: { text: "Field Manual" } }
              - { type: list_item, id: b3, props: { text: "Collected Papers" } }
      - type: panel
        id: reader
        children:
          - { type: label, id: chapter, props: { text: "Chapter 4 — Scheduling" } }
          - type: flex
            id: nav
            style: { display: flex, justify_content: space_between, margin_top: "{space.md}" }
            children:
              - { type: button, id: prev, props: { text: "Previous", icon: arrow_back } }
              - { type: button, id: next, props: { text: "Next", icon: arrow_forward } }
scripts:
  - { source: reader.cx, mode: aot }
  - { source: pagination.ps, mode: vm, sandbox: strict, fuel: 80000 }
icons: { names: [arrow_back, arrow_forward, folder, search, settings, star] }
assets: []
image: { formats: [iso, raw], footprint: { max_mb: 90 } }
deploy: { systemd: true, desktop_entry: false }
```

### 11. Phone Shell

```yaml
apiVersion: cppux/v1
kind: touch_grid
metadata: { name: phone-shell, version: 1.0.0, labels: { form: phone, role: handset } }
target: { platform: linux, render: drm, role: shell, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#08090d", surface: "#14161d", ink: "#F2F5F8", accent: "#0A84FF",
           muted: "#8e97a3", line: "#232733" }
  space: { sm: 8px, md: 16px, lg: 24px }
  radius: { icon: 16px, card: 20px, pill: 28px }
  font: { ui: "Inter, system-ui, sans-serif" }
themes:
  light:
    tokens: { color: { bg: "#f3f5f8", surface: "#ffffff", ink: "#111318", muted: "#5c6672" } }
  dark:
    extends: light
    tokens: { color: { bg: "#08090d", surface: "#14161d", ink: "#F2F5F8", muted: "#8e97a3" } }
    adaptive: { contrast: normal, font_scale: 1.1, reduced_motion: false }
styles:
  - selector: "#status"
    style: { display: flex, justify_content: space_between, align_items: center, height: 28px,
             padding: "0 {space.md}", font_size: 12px, color: "{color.ink}" }
  - selector: "#home"
    style: { display: grid, grid_template_columns: "repeat(4, 1fr)", gap: "{space.lg}",
             padding: "{space.lg}", align_content: start }
  - selector: icon
    style: { width: 56px, height: 56px, border_radius: "{radius.icon}", cursor: pointer }
  - selector: "#dock"
    style: { position: fixed, bottom: 12px, left: 12px, right: 12px, display: flex,
             justify_content: space_around, align_items: center, padding: "{space.md}",
             border_radius: "{radius.pill}", backdrop_filter: "blur(24px)",
             background: "rgba(20,22,29,0.7)" }
  - selector: "#shade"
    style: { position: fixed, top: 0, left: 0, right: 0, padding: "{space.lg}",
             border_bottom_left_radius: "{radius.card}", border_bottom_right_radius: "{radius.card}",
             background: "{color.surface}", visibility: hidden, z_index: 200 }
  - selector: toggle
    style: { min_width: 84px, min_height: 84px, border_radius: "{radius.card}" }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 12px, text_align: center }
components:
  - type: panel
    id: status
    children:
      - { type: clock, id: sclock, props: { format: "%H:%M" } }
      - { type: icon, id: net, props: { icon: network_wifi } }
      - { type: icon, id: bat, props: { icon: battery_full } }
  - type: grid
    id: home
    children:
      - { type: icon, id: h_phone, props: { icon: apps } }
      - { type: icon, id: h_msg, props: { icon: edit } }
      - { type: icon, id: h_cam, props: { icon: photo } }
      - { type: icon, id: h_music, props: { icon: music_note } }
      - { type: icon, id: h_files, props: { icon: folder } }
      - { type: icon, id: h_cal, props: { icon: calendar_today } }
      - { type: icon, id: h_maps, props: { icon: search } }
      - { type: icon, id: h_set, props: { icon: settings } }
  - type: panel
    id: shade
    children:
      - { type: label, id: shade_h, props: { text: "Quick settings" } }
      - type: flex
        id: toggles
        style: { display: flex, flex_wrap: wrap, gap: "{space.sm}", margin_top: "{space.md}" }
        children:
          - { type: toggle, id: t_wifi, props: { label: "Wi-Fi", checked: true } }
          - { type: toggle, id: t_bt, props: { label: "Bluetooth", checked: false } }
          - { type: toggle, id: t_dnd, props: { label: "Do not disturb", checked: false } }
          - { type: toggle, id: t_night, props: { label: "Night light", checked: true } }
      - { type: slider, id: bright, props: { min: 0, max: 100, value: 62 } }
      - { type: notification_center, id: notes }
  - type: panel
    id: dock
    children:
      - { type: icon, id: d_call, props: { icon: apps } }
      - { type: icon, id: d_web, props: { icon: language } }
      - { type: icon, id: d_msg, props: { icon: edit } }
      - { type: icon, id: d_cam, props: { icon: photo } }
scripts:
  - { source: phone_shell.cx, mode: hybrid }
  - { source: gestures.ps, mode: vm, sandbox: strict, fuel: 200000 }
  - { source: power_policy.py }
icons: { names: [apps, edit, photo, music_note, folder, calendar_today, search, settings,
                 network_wifi, battery_full, bluetooth, nightlight, notifications, lock] }
assets: []
image: { formats: [iso, raw], footprint: { max_mb: 110 } }
deploy: { systemd: true, desktop_entry: false }
```

### 12. Server Profile (Headless)

```yaml
apiVersion: cppux/v1
kind: dashboard
metadata: { name: server-headless, version: 1.0.0, labels: { role: server, form: rack } }
target: { platform: linux, render: headless, role: application, theme: dark }
runtime: { library: auto }
paths: { sdk: [../cppux-native], plugins: [plugins], icons: icons }
tokens:
  color: { bg: "#0d1117", surface: "#161b22", ink: "#c9d1d9", accent: "#2ea043",
           warn: "#d29922", bad: "#f85149", line: "#30363d" }
  space: { sm: 8px, md: 16px }
  radius: { card: 8px }
  font: { ui: "Inter, sans-serif", mono: "JetBrains Mono, monospace" }
themes:
  dark:
    tokens: { color: { bg: "#0d1117", surface: "#161b22", ink: "#c9d1d9" } }
    adaptive: { contrast: normal, font_scale: 1.0, reduced_motion: true }
styles:
  - selector: "#admin"
    style: { display: grid, grid_template_columns: "260px 1fr", gap: "{space.md}",
             padding: "{space.md}", min_height: 100% }
  - selector: panel
    style: { background: "{color.surface}", border: "1px solid {color.line}",
             border_radius: "{radius.card}", padding: "{space.md}" }
  - selector: menu_item
    style: { padding: "10px 12px", border_radius: "{radius.card}", cursor: pointer }
  - selector: "menu_item:selected"
    style: { background: "rgba(46,160,67,0.16)" }
  - selector: label
    style: { color: "{color.ink}", font_family: "{font.ui}", font_size: 13px }
  - selector: ".mono"
    style: { font_family: "{font.mono}", font_size: 12px }
  - selector: chart
    style: { height: 160px, width: 100% }
components:
  - type: grid
    id: admin
    children:
      - type: menu
        id: nav
        children:
          - { type: menu_item, id: n_over, props: { text: "Overview" } }
          - { type: menu_item, id: n_svc, props: { text: "Services" } }
          - { type: menu_item, id: n_db, props: { text: "Data points" } }
          - { type: menu_item, id: n_cert, props: { text: "Certificates" } }
          - { type: menu_item, id: n_audit, props: { text: "Audit trail" } }
      - type: panel
        id: main
        children:
          - { type: label, id: head, props: { text: "gen_webserver · node-01" } }
          - type: grid
            id: cards
            style: { display: grid, grid_template_columns: "repeat(2, 1fr)", gap: "{space.md}",
                     margin_top: "{space.md}" }
            children:
              - { type: chart, id: rps, props: { source: "gen_container://metrics/rps", kind: line } }
              - { type: chart, id: lat, props: { source: "gen_container://metrics/latency", kind: area } }
          - type: list
            id: services
            style: { margin_top: "{space.md}" }
            children:
              - { type: list_item, id: s1, props: { text: "gen_webserver", state: "running" } }
              - { type: list_item, id: s2, props: { text: "gen_container", state: "running" } }
              - { type: list_item, id: s3, props: { text: "vault", state: "sealed" } }
          - { type: label, id: foot, classes: [mono],
              props: { text: "no local console · served over h2 :8443" } }
connections:
  defaults: { encryption: tls13, charset: utf-8, transfer_codec: organic }
  points:
    - name: pg_main
      kind: database
      engine: postgresql
      endpoint: db.internal:5432
      database: app
      auth: { user: vault://db/pg_user, password: vault://db/pg_pass }
      tls: { verify: full, ca: vault://certs/internal_ca }
    - name: redis_cache
      kind: database
      engine: redis
      endpoint: cache.internal:6379
      auth: { password: vault://db/redis_pass }
    - name: cloud_s3
      kind: object_store
      provider: s3
      endpoint: https://s3.us-east-1.amazonaws.com
      bucket: lowl-images
      auth: { access_key: vault://cloud/aws_access, secret: vault://cloud/aws_secret }
      encryption: { transit: tls13, at_rest: "gcgen:vault_cipher" }
scripts:
  - { source: admin.cx, mode: aot }
  - { source: ops_policy.ps, mode: vm, sandbox: strict, fuel: 150000 }
  - { source: healthcheck.py }
icons: { names: [settings, info, warning, check, lock, restart, power] }
assets: []
image: { formats: [iso, qcow2, raw, vhdx], footprint: { max_mb: 90 } }
deploy: { systemd: true, desktop_entry: false }
```

---

### Building and chaining

```bash
# validate one, or all twelve
python gen_desktop.py lint profiles/ai-desktop.yaml --strict
for f in profiles/*.yaml; do python gen_desktop.py lint "$f" || exit 1; done

# inspect the styler's decisions before compiling
python gen_desktop.py styles profiles/industrial-hmi.yaml --theme dark --state focus
python gen_desktop.py preview profiles/modern-dock.yaml out/dock.svg --theme dark

# emit, compile, package, assemble media
python gen_desktop.py build profiles/ai-desktop.yaml --out out/ai --emit-only
python gen_desktop.py build profiles/ai-desktop.yaml --out out/ai --sdk ../cppux-native
python gen_desktop.py package profiles/ai-desktop.yaml --format cxpkg --out out/ai
python gen_desktop.py image profiles/server-headless.yaml --out out/srv \
    --kernel-manifest build/kernel-out/kernel_manifest.json --formats iso,qcow2,vhdx
```

Point `gen_kernel` at any of them by swapping one line in the system definition:

```yaml
desktop:
  tool: gen_desktop
  definition: profiles/ai-desktop.yaml
  script_mode: hybrid
  cppux_source: ../cppux-native
  style: { theme: dark }
```

The kernel-side labels that pair naturally: `role: desktop` for the first four, `role: gaming` with `scx_lavd` for a gaming variant of classic/modern, `role: kiosk` for kiosk/POS/signage, `role: industrial` with the real-time config fragment for the HMI, `role: server` with `scx_layered` and no GPU drivers for the headless profile.

**Three honest notes.** The schema has no `phone` kind, so the handset uses `touch_grid` with `form: phone` labels — that is a real constraint, not a shortcut. Every `scripts:` entry names a file you must create; `--strict` promotes the missing-source warning to an error, so drop `--strict` on the first lint or add the sources first. And none of these definitions can write to a USB device — `image` produces files only, and removable media remains the separate privileged `gen_media` process.
