# CPPUX 1.0 — AI Co-Piloted Desktop Manual

**Scope:** building an OS desktop that is co-piloted by AI through text and speech — from boot and login, over a defined socket protocol, rendering binary interactive content, backed by a hybrid local/cloud file system, with per-window AI isolation and inline AI in edit controls.

---

## 1. Architecture and trust tiers

The AI plane is a **client of the desktop, never its owner**. The shell renders; the server proposes.

```
 boot ──▶ boot channel (no user data)
 login ─▶ session channel (user-scoped)
             │
             ▼
   AI chat server  ── live web tools ──▶ internet (egress allow-list)
             │      ── vault index ───▶ local cache + cloud objects
             ▼
   CXAI frames  ──▶ CXUI-B binary UI stream
             ▼
   cppux renderer (sandboxed surface) ──▶ desktop items, panels, apps
             ▲
   shared ui.copilot component (same in shell and every AI-enabled app)
```

| Tier | Principal | May see | May do |
|---|---|---|---|
| **T0 system** | shell | boot state, locale, a11y | greet, language, accessibility |
| **T1 user** | logged-in session | user vault, apps, settings | propose UI, run allow-listed actions |
| **T2 app** | one window | that window's shared context | scoped suggestions |
| **T3 untrusted** | retrieved web/file text | nothing | **nothing** — data only, never instructions |

**Invariant:** T3 content can never become a tool call or a UI action without passing T1 policy. This is the prompt-injection boundary.

---

## 2. Connection model: boot, login, session

### 2.1 Definition

```yaml
copilot:
  endpoints:
    boot:    "wss://ai.local:8443/boot"
    session: "wss://ai.local:8443/session"
  transport: websocket          # websocket | unix | tcp
  unix_path: /run/cppux/ai.sock
  auth:
    boot: system_token          # /etc/cppux/boot.token, root-owned 0600
    session: pam_delegated      # derived at login, user-scoped, short-lived
  tls:
    verify: true
    ca: /etc/cppux/ca.pem
    pin_sha256: "3b7e…"
  reconnect: { backoff_ms: [500, 30000], jitter: true }
  capabilities: [ui.stream, vault.read, web.search, app.launch]
  policy:
    default: enabled
    confirm_actions: true
    egress_allow: ["*.wikipedia.org", "api.open-meteo.com"]
    offline_fallback: local_model
  speech:
    wake_word: "hey atrium"
    engine: local
    push_to_talk: "Super+Space"
```

### 2.2 Channel lifecycle

| Phase | Channel | Established | Scope |
|---|---|---|---|
| Boot | `boot` | shell start, before authentication | T0 only — greeter help, locale, accessibility |
| Login | — | PAM success | token derivation, no data yet |
| Session | `session` | immediately after `on login(user)` | T1 — vault, apps, settings |
| App | `session` substream | window opens with AI enabled | T2 — `stream_id` bound to that window |
| Logout / lock | — | session closed, keys wiped | boot channel only |

The boot channel **must not** carry user data. It is authenticated with a system token and is restricted to T0 capabilities.

---

## 3. Socket connection format

### 3.1 Endpoint URL

```
wss://host:port/{boot|session}?v=1&client=cppux&os=linux&role=shell
```

| Element | Value |
|---|---|
| Scheme | `wss` (TLS) or `ws+unix` over `/run/cppux/ai.sock` |
| WebSocket subprotocol | `cppux.ai.v1` |
| `Authorization` | `Bearer <token>` |
| `X-CPPUX-Session` | session UUID |
| `X-CPPUX-Window` | window id (app-scoped substreams) |
| `X-CPPUX-Caps` | comma-separated capability list |

Local servers may use a Unix socket with peer-credential authentication (`SO_PEERCRED`) instead of a bearer token.

### 3.2 Frame header (binary, little-endian)

```
offset size field
0      4    magic  'C','X','A','I'
4      2    version = 1
6      2    flags        (bit0 FRAG_MORE, bit1 COMPRESSED, bit2 ENCRYPTED)
8      4    msg_type
12     4    seq          (monotonic per channel)
16     4    stream_id    (0 = channel control, else window/app stream)
20     4    payload_len
24     N    payload
```

Maximum frame: 4 MiB. Larger UI streams are fragmented with `FRAG_MORE`.

### 3.3 Message types

| Code | Name | Direction | Payload |
|---|---|---|---|
| 0x01 | `HELLO` | C→S | client caps, OS, locale, version |
| 0x02 | `AUTH` | C→S | token, session, user hint |
| 0x03 | `READY` | S→C | granted caps, policy, model id |
| 0x10 | `USER_TEXT` | C→S | UTF-8 prompt + context refs |
| 0x11 | `AUDIO_IN` | C→S | Opus/PCM frames, 20 ms |
| 0x12 | `TRANSCRIPT` | S→C | partial/final ASR text |
| 0x13 | `AUDIO_OUT` | S→C | TTS frames |
| 0x20 | `AI_TEXT` | S→C | streamed assistant text (delta) |
| 0x21 | `UI_STREAM` | S→C | **CXUI-B binary** (§4) |
| 0x22 | `CITATION` | S→C | source id, url, title, tier |
| 0x30 | `TOOL_CALL` | S→C | verb, args, requires_confirm |
| 0x31 | `TOOL_RESULT` | C→S | ok, data, error |
| 0x40 | `VAULT_QUERY` | C→S | semantic query, scope |
| 0x41 | `VAULT_HITS` | S→C | paths, scores, snippets |
| 0x42 | `INDEX_UPDATE` | S→C | index epoch, delta stats |
| 0x50 | `POLICY` | C→S | per-window enable/disable, redaction |
| 0x60 | `CANCEL` | either | cancel stream/turn |
| 0x70 | `PING`/`PONG` | either | keepalive |
| 0x7F | `ERROR` | either | code, message, fatal |

### 3.4 Handshake sequence

```
C → HELLO   {caps:[ui.stream,vault.read], os:"linux", locale:"en_US"}
C → AUTH    {token:"…", session:"…"}
S → READY   {granted:[ui.stream,vault.read], policy:{confirm_actions:true}, model:"…"}
C → USER_TEXT / AUDIO_IN …
S → AI_TEXT deltas … UI_STREAM … CITATION …
```

Ungranted capabilities are simply absent from `READY`; the client must not assume them.

---

## 4. CXUI-B — the binary UI stream

This is the **binary-compatible output format** the chatbot emits to render interactive content, graphics, models, and dialogs. It is a *declarative display list*, not code. **There is no script opcode.**

### 4.1 Container

```
offset size field
0      4    magic 'C','X','U','B'
4      2    version = 1
6      2    flags       (bit0 REPLACE, bit1 SANDBOXED, bit2 NEEDS_CONFIRM)
8      4    node_budget
12     4    string_table_bytes
16     4    asset_table_bytes
20     4    ops_bytes
24     …    string table | asset table | ops
```

**String table:** `u32 count`, then per entry `u16 len` + UTF-8 bytes.
**Asset table:** `u32 count`, then per entry `{u32 id, u8 kind, u32 name_stridx, u32 byte_len, u8 sha256[32]}`. Kinds: `0=image, 1=model(glTF), 2=audio, 3=font`. Assets are fetched by hash over a side channel and verified before use.

### 4.2 Opcode encoding

Each op: `u8 opcode, u8 flags, u16 operand_count`, then operands (`varint`, `f32`, or `stridx`).

| Opcode | Name | Operands | Effect |
|---|---|---|---|
| 0x01 | `BEGIN_TREE` | root_id | start a layout tree |
| 0x02 | `NODE` | type, id, parent | create element (`column,row,grid,label,button,input,canvas,panel`) |
| 0x03 | `ATTR` | node, key, value | set property (size, align, color token) |
| 0x04 | `TEXT` | node, stridx | text content |
| 0x05 | `IMAGE` | node, asset_id | verified image |
| 0x06 | `ICON` | node, name, tint | Material icon |
| 0x10 | `CANVAS_BEGIN` | node, w, h | open vector surface |
| 0x11–0x15 | `MOVE/LINE/CUBIC/ARC/CLOSE` | coords | path construction |
| 0x16 | `FILL` | brush_id, rule | fill path |
| 0x17 | `STROKE` | brush_id, width, cap | stroke path |
| 0x18–0x1A | `GRAD_LINEAR/RADIAL/CONIC` | params, stops | brushes |
| 0x1B–0x1E | `TRANSFORM/SAVE/RESTORE/CLIP` | matrix / path | state |
| 0x20 | `MODEL3D` | asset_id, camera, light | glTF model viewer |
| 0x30 | `DIALOG` | kind, title, body, actions | modal / confirm / toast |
| 0x31 | `BUTTON` | node, label, action_id | interactive control |
| 0x32 | `INPUT` | node, placeholder, bind_id | text entry |
| 0x40 | `BIND` | node, prop, source | bind to a data source |
| 0x41 | `ACTION` | action_id, verb, args | **gated** command (§7) |
| 0x42 | `ANIMATE` | node, prop, from, to, ms, easing | timeline tween |
| 0x50 | `PATCH` | node, attr, value | incremental update |
| 0x51 | `REMOVE` | node | delete subtree |
| 0x52 | `REPLACE_TREE` | root_id | swap presentation |
| 0x60 | `SEMANTICS` | node, label, role, value | accessibility |
| 0x70 | `CITATION` | node, url_stridx | attach source |
| 0xF0 | `END` | — | commit frame |

### 4.3 Validation (before anything is applied)

| Rule | Rejection |
|---|---|
| `node_budget` exceeded (default 4096) | E701 |
| Tree depth > 64 | E702 |
| String index out of range | E703 |
| Asset hash mismatch / unknown id | E704 |
| Unknown opcode or operand count | E705 |
| `ACTION` verb not in granted capabilities | E706 |
| Any attempt to emit script/native code | E707 (format has none) |
| Depth/size of decompressed payload > cap | E708 |

Frames are parsed into an immutable tree, validated, then atomically committed. A rejected frame renders an error card — never a partial UI.

### 4.4 Worked example

A weather card the assistant renders inline:

```
BEGIN_TREE root
  NODE panel #card root
  ATTR #card radius 14
  NODE column #col #card
    NODE label #city #col ; TEXT #city "Paris"
    NODE canvas #dial #col ; CANVAS_BEGIN #dial 120 120
      GRAD_CONIC … ; ARC 60 60 50 -1.57 3.1 ; STROKE
    NODE label #temp #col ; TEXT #temp "12°"
    NODE button #open #col ; TEXT #open "Open Weather"
      ACTION a1 app.launch {"app":"weather"}     ← gated, confirm if policy
  SEMANTICS #card "Weather card" img "12 degrees, Paris"
  CITATION #city "https://api.open-meteo.com/…"
END
```

---

## 5. AI-driven desktop presentation

A new kind: **`ai_desktop`** — a desktop whose layout mechanics *and* item content come from the AI plane.

```yaml
apiVersion: cppux/v1
kind: ai_desktop
metadata: { name: atrium_ai, version: 1.0.0 }
scripts: [desktop.ps]
target: { platform: linux, render: wayland, role: shell, gpu: gl }
shell:
  presentation: ai            # static | ai | hybrid
  fallback: static            # used when offline / AI disabled
  taskbar: { items: [{type: app_launcher}, {type: taskbar_buttons}, {type: copilot}, {type: clock}] }
copilot: { … §2.1 … }
windows:
  rules:
    - match: { class: "cppux-banking" }
      set: { ai: false }      # hard per-window disable
```

| Presentation | Behavior |
|---|---|
| `static` | classic declarative desktop; AI only in the copilot panel |
| `ai` | AI supplies layout trees for desktop surface, panels, and item content |
| `hybrid` | static chrome (taskbar, launcher) + AI-driven content regions |

**Always ship a `fallback`.** If the server is unreachable, disabled, or offline, the shell renders the static definition. An AI-driven desktop must never be a blank screen.

AI-supplied trees render into a **sandboxed surface**: they may lay out and display, but every `ACTION` passes §7 gating, and they cannot reach outside their region.

---

## 6. The shared copilot component

One component, reused by the shell and by every AI-enabled application.

```python
chat = ui.copilot(id="chat", scope="window", context={"doc": current_path})
```

| Parameter | Values | Meaning |
|---|---|---|
| `scope` | `desktop`, `window`, `selection` | data boundary sent to the server |
| `context` | record | explicit, minimal context refs |
| `capabilities` | list | subset of the session grant |
| `voice` | bool | show mic / wake-word affordance |

**Component anatomy:** transcript (streaming deltas), **binary UI render area** (CXUI-B), citation strip, tool-call disclosure, input box with mic and push-to-talk, cancel button, and an **AI on/off toggle** in its header.

**Events:** `on submit(text)`, `on action(id, verb, args)`, `on cancel`, `on toggle(enabled)`.

Because the same component is embedded in apps, an AI-enabled application gets chat, voice, binary rendering, citations, and the off switch **for free** — with `scope="window"` automatically limiting what leaves the machine.

---

## 7. Actions: how the OS reacts to server commands

`ACTION` ops and `TOOL_CALL` messages carry a **verb**, not code.

| Verb | Capability | Default confirm |
|---|---|---|
| `ui.navigate`, `ui.patch` | `ui.stream` | no |
| `vault.search`, `vault.read` | `vault.read` | no |
| `web.search` | `web.search` | no (egress allow-list applies) |
| `app.launch` | `app.launch` | **yes** |
| `file.open` | `vault.read` | yes for writes |
| `vault.write`, `file.save` | `vault.write` | **yes** |
| `settings.set` | `settings.write` | **yes** |
| `system.run` | *never granted to AI* | — |

**Execution pipeline:** validate verb → check capability → check per-window policy → confirm if required → execute → **audit log** → `TOOL_RESULT`. Every step is recorded with timestamp, window, verb, args hash, and user decision.

---

## 8. Speech and text input

```python
from "lib::speech" import speech
speech.wake_word("hey atrium")          # local, offline detector
speech.on_wake = lambda: chat.listen()
speech.on_partial = lambda t: chat.set_draft(t)
speech.on_final = lambda t: chat.submit(t)
speech.speak(reply)                      # TTS
speech.barge_in(True)                    # user speech interrupts TTS
```

| Concern | Rule |
|---|---|
| Wake word | Always **local**; never streams audio before wake or PTT |
| Push-to-talk | `Super+Space` default; works even when AI is off for a window (routes to desktop scope) |
| Mic indicator | Persistent shell indicator whenever capture is active |
| Hardware mute | Respected absolutely; software cannot override |
| Per-window | `ai: false` also disables mic capture for that window |
| Barge-in | Cancels `AUDIO_OUT` and the current turn |

---

## 9. The Vault: hybrid local/cloud files with AI indexing

```python
from "lib::vault" import vault
hits = await vault.search("quarterly budget notes")     # semantic, AI-indexed
doc  = await vault.read(hits[0].path)                    # hydrates from cloud if needed
await vault.write("notes/summary.md", text)
st = vault.index_status()                                # epoch, pending, coverage
```

| Property | Design |
|---|---|
| Addressing | content-addressed objects; paths are a namespace over hashes |
| Tiers | local cache (hot) + cloud (authoritative), transparent hydration |
| Index | AI-managed semantic + keyword index; epoch-versioned |
| Offline | local tier fully readable; writes queue and sync on reconnect |
| Conflicts | version vectors; conflicting writes surface as a dialog, never silent loss |
| Eviction | LRU by size budget; pinned paths never evicted |
| Privacy | index entries carry scope; T2 windows see only their scope |

The AI server manages indexing and cloud placement; the **client owns the cache and the truth about what is local**.

---

## 10. Live information gathering

The server may fan out to multiple live sources. The client constrains it:

- **Egress allow-list** (`copilot.policy.egress_allow`) — domains the server may fetch on the user's behalf.
- **Citations mandatory** — every factual claim rendered from the web carries a `CITATION` op; uncited content is styled as unverified.
- **Trust tiering** — retrieved text is T3. It is displayed, never executed, and cannot spawn actions.
- **Freshness** — `CITATION` carries retrieved-at; stale sources are marked.

---

## 11. Security and privacy

### 11.1 Turning AI off for a window

Three equivalent paths:

```yaml
windows:
  rules:
    - match: { class: "cppux-banking" }
      set: { ai: false }
```
```python
ui.ai("#window", False)          # runtime toggle
```
…or the **AI toggle in the copilot header / titlebar**, which every AI-enabled window carries.

When `ai: false` for a window:

| Effect | Result |
|---|---|
| Context | nothing from that window is sent |
| Screenshot | never captured |
| Mic | capture disabled for that window |
| CXUI-B | frames targeting that window are rejected (E709) |
| Actions | verbs targeting that window are refused |
| Indicator | titlebar shows a clear "AI off" badge |

### 11.2 Global controls

| Control | Behavior |
|---|---|
| `Super+Alt+A` | global AI kill switch — closes session channel, wipes keys |
| Hardware mic mute | absolute, cannot be overridden |
| `copilot.policy.default: disabled` | opt-in per window |
| Offline mode | local model fallback or AI fully off |

### 11.3 Additional guarantees

- **No code from the model.** CXUI-B has no script opcode; the format cannot express execution.
- **Explicit sharing only.** Window content is sent only when the user attaches it or scope permits.
- **Redaction.** Patterns (account numbers, tokens) are stripped client-side before transmission.
- **Prompt-injection boundary.** T3 data is quoted and labeled; the policy engine never treats it as instructions.
- **Audit.** Every action, grant, and toggle is logged locally and reviewable.
- **Key hygiene.** Session tokens are derived at login, held in memory only, and destroyed at logout/lock.

---

## 12. AI inside edit controls

Inline refinement and expansion, with the user always in control.

```python
editor = ui.textfield(id="body", multiline=True, ai=True)
editor.ai_commands = ["refine", "expand", "summarize", "translate", "tone", "grammar"]
```

| Interaction | Behavior |
|---|---|
| Invoke | `Ctrl+K` on selection, or the inline spark button |
| Preview | **ghost text** / diff overlay — the buffer is never mutated |
| Accept | `Tab` applies; `Esc` discards |
| Streaming | tokens fill a shadow buffer, not the document |
| Scope | `scope="selection"` — only the selected text leaves |
| Disable | `ai=False` on the control, or the window's AI toggle |

The control sends the selection plus the instruction; the server returns replacement text as a **proposal**. Undo is a single step, and the original is always recoverable.

---

## 13. Script components

### 13.1 The shared copilot panel (`copilot.ps`)

```python
from "lib::ui" import ui
from "lib::ai" import ai
from "lib::speech" import speech
from "material:rounded" import icons:
    names = ["mic", "send", "close", "shield"]

chat = None
enabled = True

on create:
    chat = ui.copilot(id="chat", scope="window", voice=True)
    chat.on_submit = lambda t: ai.send(t)
    chat.on_action = lambda i, v, a: ai.confirm(i, v, a)
    chat.on_toggle = lambda e: toggle(e)
    ui.add(chat)
    ai.on_text = lambda d: chat.append(d)
    ai.on_ui = lambda frame: chat.render(frame)      # CXUI-B, validated then committed
    ai.on_citation = lambda c: chat.cite(c)
    speech.on_final = lambda t: chat.submit(t)

def toggle(e):
    global enabled
    enabled = e
    ui.ai("#window", e)
    chat.set_badge("AI on" if e else "AI off", icon=icons.shield)

on close:
    return False
```

### 13.2 AI-assisted editor (`editor.ps`)

```python
from "lib::ui" import ui
from "lib::ai" import ai

editor = None

on create:
    win = ui.window(title="Writer", size=(720, 560))
    editor = ui.textfield(id="body", multiline=True, ai=True)
    editor.ai_commands = ["refine", "expand", "summarize", "tone"]
    win.add(editor)
    bar = ui.row()
    bar.add(ui.button(text="Refine", on_click=lambda: assist("refine")))
    bar.add(ui.button(text="Expand", on_click=lambda: assist("expand")))
    win.add(bar)

async def assist(kind):
    sel = editor.selection()
    if sel == "":
        ui.toast("Select text first")
        return
    proposal, err = await ai.edit(kind, sel, scope="selection")
    if err == "":
        editor.show_ghost(proposal)      # preview only; Tab accepts, Esc discards

on key(k):
    if k.text == "\t" and editor.has_ghost():
        editor.accept_ghost()
    elif k.text == "Escape":
        editor.discard_ghost()
```

### 13.3 Build

```bash
cppux-build lint desktop.yaml --strict
cppux-build build desktop.yaml --target linux --render wayland --role shell --gpu gl \
    --boot systemd --out out/atrium-ai
cppux-build preview desktop.yaml out/atrium-ai/preview.png --offline   # static fallback render
```

---

## 14. Testing and operations

| Test | Method |
|---|---|
| Protocol conformance | mock server replaying recorded CXAI frames |
| Binary validation | fuzz CXUI-B: bad indices, oversized trees, unknown opcodes → must reject |
| Offline | `--offline` preview must render the static fallback |
| Per-window off | assert no frames sent, mic disabled, badge visible |
| Injection | feed T3 content containing instructions; assert no action fires |
| Speech | wake-word false-positive rate; barge-in latency |
| Vault | offline read/write queue, sync conflict dialog |
| Determinism | `preview --at` + recorded transcript for golden images |

---

## 15. Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| Blank AI desktop | no `shell.fallback` | always define a static fallback |
| UI frame rejected | E701–E708 | check node budget, tables, hashes, opcode arity |
| Action refused | E706 / per-window off | verify capability grant and window policy |
| Frames refused for a window | E709 | that window has `ai: false` — expected |
| No mic | hardware mute or window AI off | check indicator and policy |
| Stale answers | citation freshness | check retrieved-at; refresh sources |
| Cloud file missing offline | not hydrated | pin the path or hydrate before going offline |

---

## 16. Pre-ship checklist

- [ ] Boot channel carries **no** user data
- [ ] Session tokens derived at login, wiped at logout/lock
- [ ] TLS verified + pinned; Unix socket uses peer creds
- [ ] `shell.fallback` defined and tested offline
- [ ] CXUI-B validator rejects all malformed frames in fuzz suite
- [ ] Every action verb gated, confirmed where required, and audited
- [ ] Per-window `ai: false` verified: no context, no mic, no frames, visible badge
- [ ] Global kill switch and hardware mute respected
- [ ] Citations attached to all live-sourced content
- [ ] T3 content proven unable to trigger actions
- [ ] Edit-control AI previews only; accept is explicit and undoable
- [ ] Vault offline queue and conflict dialog tested

---

**The design in one line:** the AI server *proposes* validated declarative UI and gated verbs over an authenticated, scoped socket; the desktop *disposes* — rendering binary content, executing only permitted actions, sharing one copilot component across every app, and giving the user a visible, immediate way to turn it all off, per window or everywhere.
