# Ten Devices, Ten Interaction Styles
## Complete source directories for gen-desktop 1.0

Each project is a self-contained directory ready for the current compiler. Together they cover ten purposes for an operating system and ten distinct ways a human touches it: keypad only, keyboard and mouse, gamepad at ten feet, gloved hands, voice, touch, gestures, MIDI, a command palette, and a display nobody touches at all.

---

## 0. Prerequisites

### 0.1 Verify the environment first

The current compiler gates every external tool. Nothing is silently skipped.

```bash
gen-desktop doctor                 # what is present, what is missing
gen-desktop doctor --download      # what could be fetched
```

If something is missing the build stops with exit code 10 and names the item. Authorize acquisition explicitly:

```bash
gen-desktop build device.yaml --download              # fetch everything permitted
gen-desktop build device.yaml --download fontgen      # fetch one item
```

No schema patching is required. `scripts`, `fonts`, `board`, `interaction`, `state`, and `vm` are all first-class keys in `cppux/v1`.

### 0.2 The interaction block

Every project below declares how it is operated. This is the key that makes the ten devices feel different.

```yaml
interaction:
  pointer: true          # mouse / trackpad
  keyboard: true
  keypad: false          # numeric keypad only, no pointer
  touch: false
  gamepad: false
  voice: false
  midi: false
  focus_ring: standard   # standard | high_contrast | ten_foot | none
  target_min: 44px       # minimum hit target; gloves use 88px
  timeout_s: 0           # inactivity lock, 0 disables
```

### 0.3 Shared sound generator

```python
# tools/gen_wav.py
import math, struct, wave, pathlib

def tone(path, freq=880, ms=180, rate=44100):
    p = pathlib.Path(path); p.parent.mkdir(parents=True, exist_ok=True)
    n = int(rate * ms / 1000)
    with wave.open(str(p), "w") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        for i in range(n):
            env = min(1, i / 200) * max(0, 1 - i / n)
            w.writeframes(struct.pack("<h", int(20000 * env * math.sin(2 * math.pi * freq * i / rate))))

for proj, f in [("vault-atm", 1200), ("arcade-box", 660), ("forge-hmi", 440),
                ("transit-board", 880), ("clinic-intake", 520), ("field-slate", 700)]:
    tone(f"projects/{proj}/assets/tone.wav", f)
print("sounds written")
```

### 0.4 Interaction matrix

| Project | Purpose | Kind | Role | Input | Script mode |
|---|---|---|---|---|---|
| vault-atm | bank teller machine | kiosk | appliance | keypad, no pointer | aot |
| campus-lab | school desktop | full_desktop | shell | keyboard + mouse | hybrid |
| arcade-box | game console | touch_grid | appliance | gamepad, ten foot | aot |
| ledger-server | encrypted database | dashboard | application | command palette | aot |
| clinic-intake | patient intake | kiosk | appliance | touch + voice | aot |
| transit-board | departure board | signage | appliance | none | aot |
| forge-hmi | factory panel | industrial_hmi | appliance | gloved touch | aot |
| studio-daw | music workstation | ai_desktop | shell | MIDI + keyboard | hybrid |
| pocket-phone | phone | mobile | shell | gestures | aot |
| field-slate | offline field tablet | touch_grid | appliance | touch, sunlight | vm |

---

## 1. `vault-atm` — bank teller machine

Keypad only. No pointer, no cursor, no window chrome. Every action is a numbered choice or a physical key. Session state lives on the server; the terminal keeps nothing.

```
projects/vault-atm/
├── device.yaml
├── main.cx
├── apps/transaction.ps
└── assets/{bank.svg, tone.wav}
```

```yaml
apiVersion: cppux/v1
kind: kiosk
metadata: { name: vault_atm, version: 1.0.0, description: "Teller terminal" }
scripts: [main.cx]
target: { platform: linux, arch: x86_64, render: drm, role: appliance, gpu: none, controls: painted }
script_mode: aot

interaction:
  pointer: false
  keyboard: true
  keypad: true
  touch: false
  focus_ring: high_contrast
  target_min: 72px
  timeout_s: 45

kiosk: { primary_app: transaction, hide_cursor: true, idle_return_seconds: 45, pin_exit: true }

tokens:
  color: { primary: "#0B3D91", surface: "#FFFFFF", ink: "#000000", warn: "#B00020" }
  font:  { body: 18pt, title: 28pt }

state:
  persistence: server
  connector:
    endpoint: "wss://core.bank.example/session"
    cache: none                 # no local retention of account data
    offline: deny

capabilities:
  crypto: true
  auth: true
  fs.write: false               # nothing written to disk
  system.run: { allow: [], deny_shell: true }

applications:
  - { name: transaction, source: apps/transaction.ps, category: finance }

build: { optimization: Os }
image: { boot: uefi, media: usb, mode: appliance, bootloader: systemd-boot }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::session" import session
from "lib::input" import input
from "image:assets/bank.svg" import bank
from "material:filled" import icons:
    sizes = [32, 48]
    names = ["check", "warning", "lock"]

on boot:
    input.pointer_enable(False)
    ui.set("#brand", image=bank)
    ui.set("#prompt", text="Insert card or press 1 to begin")
    ui.focus("#choice_1")

on key(k):
    match k.text:
        case "1": launcher.present("transaction")
        case "C": session.lock()
        case _: pass

on idle:
    session.lock()
    ui.set("#prompt", text="Session ended for your security")

on lock:
    ui.set("#prompt", text="Insert card or press 1 to begin")
```

```python
# apps/transaction.ps
from "lib::ui" import ui
from "lib::auth" import auth
from "lib::crypto" import crypto
from "lib::vault" import vault
from "wav:assets/tone.wav" import tone
from "material:filled" import icons:
    names = ["check", "warning"]

pin = ""
amount = 0
step = "pin"

def mask():
    ui.set("#pin", text="*" * len(pin))

def press(d):
    global pin, amount, step
    tone.play(volume=0.3)
    if step == "pin":
        if len(pin) < 6:
            pin = pin + d
            mask()
    else:
        amount = amount * 10 + int(d)
        ui.set("#amount", text=f"${amount}")

async def confirm():
    global pin, step, amount
    if step == "pin":
        ok, user = await auth.verify_pin(pin)
        pin = ""                       # never retained, never logged
        mask()
        if ok:
            step = "amount"
            ui.set("#prompt", text="Enter withdrawal amount")
        else:
            ui.set("#prompt", text="Incorrect PIN", icon=icons.warning)
        return
    # State is committed on the server, encrypted in transit and at rest.
    key = crypto.derive(user.session_key, "atm-txn", 200000)
    box, err = await crypto.encrypt(key, f"{amount}")
    if err != "":
        ui.set("#prompt", text="Secure channel unavailable")
        return
    ok, err2 = await vault.write(f"txn/{user.id}/{time.monotonic()}", box)
    ui.set("#prompt", text="Dispensing" if ok else "Transaction declined")
    amount = 0
    step = "pin"

on create:
    win = ui.window(title="Teller", size=(1024, 768), decorated=False, fullscreen=True)
    col = ui.column(spacing=20, padding=40)
    col.add(ui.label(id="prompt", text="Enter PIN", font_size=28))
    col.add(ui.label(id="pin", text="", font_size=40))
    col.add(ui.label(id="amount", text="$0", font_size=32))
    grid = ui.grid(columns=3, spacing=14)
    for d in ["1","2","3","4","5","6","7","8","9","C","0","OK"]:
        grid.add(ui.button(text=d, height=88, on_click=lambda: confirm() if d == "OK" else press(d)))
    col.add(grid)
    win.add(col)

on key(k):
    if k.text == "Enter":
        confirm()
    elif k.text in "0123456789":
        press(k.text)

on close:
    return False
```

```xml
<!-- assets/bank.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 320 90">
  <rect width="320" height="90" rx="8" fill="#0B3D91"/>
  <text x="160" y="58" font-size="34" fill="#fff" text-anchor="middle" font-family="sans-serif">VAULT BANK</text>
</svg>
```

```bash
gen-desktop build projects/vault-atm/device.yaml --download --out out/atm
gen-desktop preview projects/vault-atm/device.yaml out/atm/preview.png
gen-desktop image projects/vault-atm/device.yaml --media usb --boot-mode uefi \
    --image-mode appliance --out out/atm
```

A production teller machine additionally requires a certified encrypting PIN pad, EMV/PCI evaluation, and physical anti-tamper measures. This is the interface and state design, not a certification.

---

## 2. `campus-lab` — school desktop

Keyboard and mouse. Managed applications, roaming student work, and a sandbox where students may write their own scripts without endangering the machine.

```
projects/campus-lab/
├── device.yaml
├── main.cx
├── apps/{notes.ps, quiz.ps}
└── assets/campus.svg
```

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: campus_lab, version: 1.0.0 }
scripts:
  - { source: main.cx, mode: aot }
  - { source: student.cx, mode: vm, sandbox: strict, fuel: 300000 }
target: { platform: linux, render: wayland, role: shell, gpu: gl, controls: painted }
script_mode: hybrid

interaction: { pointer: true, keyboard: true, focus_ring: standard, target_min: 44px }

vm: { heap_mb: 8, fuel: 300000, stack_depth: 128, sandbox: strict, hot_reload: true }

shell:
  protocol: wayland_layer_shell
  launcher: { style: grid, columns: 5 }
  taskbar: { position: bottom, height: 44px,
             items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}] }

windows:
  focus_policy: click_to_focus
  workspaces: 2
  defaults: { placement: center, decorated: true }
  rules:
    - match: { class: "teacher-console" }
      set: { always_on_top: true, ai: false }

state:
  persistence: server
  connector: { endpoint: "wss://school.example/work", cache: ~/.cache/campus, offline: read_write_queue }

policy: { allow_kinds: [education, productivity], max_programs: 20 }
capabilities: { fs.write: true, vault.write: true, system.run: { allow: [/usr/bin/python3], deny_shell: true } }

applications:
  - { name: notes, source: apps/notes.ps, category: education }
  - { name: quiz,  source: apps/quiz.ps,  category: education }

profiles:
  exam: { policy: { allow_kinds: [education] }, shell: { launcher: { style: grid, columns: 3 } } }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::apps" import apps
from "lib::auth" import auth
from "lib::session" import session
from "lib::vault" import vault
from "image:assets/campus.svg" import campus
from "material:rounded" import icons:
    sizes = [24, 32]
    names = ["apps", "check", "lock", "school"]

on boot:
    ui.set("#wallpaper", image=campus)
    user, err = await auth.pam("cppux-campus")
    if user:
        session.start(user)
    else:
        ui.toast("Sign in with your school account", icon=icons.school)

on login(user):
    launcher.load_profile(user)
    work = await vault.search(f"owner:{user}")
    ui.set("#welcome", text=f"{user} - {len(work)} items in your folder")
    sources.start_all()

on lock:
    ui.toast("Screen locked", icon=icons.lock)

visit apps.list() as app:
    launcher.item(app.name, icon=app.icon, on_click=lambda: apps.launch(app.id))
    on remove: launcher.remove(app.id)
```

```python
# apps/quiz.ps
from "lib::ui" import ui
from "lib::vault" import vault

questions = [
    {"q": "7 x 8", "a": "56"},
    {"q": "12 / 4", "a": "3"},
    {"q": "9 ** 2", "a": "81"},
]
idx = 0
score = 0

def show():
    q = questions[idx]
    ui.set("#question", text=q.q)
    ui.set("#progress", text=f"{idx + 1} of {len(questions)}")

async def answer(text):
    global idx, score
    if text == questions[idx].a:
        score = score + 1
        ui.toast("Correct")
    else:
        ui.toast("Try the next one")
    idx = idx + 1
    if idx >= len(questions):
        await vault.write(f"quiz/{time.date()}", f"{score}/{len(questions)}")
        ui.set("#question", text=f"Finished: {score} of {len(questions)}")
        return
    show()

on create:
    win = ui.window(title="Quiz", size=(560, 380))
    col = ui.column(spacing=16, padding=24)
    col.add(ui.label(id="progress", text="", font_size=14))
    col.add(ui.label(id="question", text="", font_size=32))
    entry = ui.textfield(id="answer", placeholder="your answer")
    col.add(entry)
    col.add(ui.button(text="Submit", on_click=lambda: answer(ui.get("#answer").text)))
    win.add(col)
    show()

on close:
    return True
```

```bash
gen-desktop build projects/campus-lab/device.yaml --download --boot systemd --out out/campus
gen-desktop build projects/campus-lab/device.yaml --profile exam --out out/campus-exam
gen-desktop package projects/campus-lab/device.yaml --format deb --out out/campus
```

Student scripts run on the embedded VM with a strict sandbox and a fuel budget. A runaway loop is a catchable error, never a frozen lab machine.

---

## 3. `arcade-box` — game console

Ten-foot interface. No pointer at all. A gamepad moves a focus ring; one button confirms, one goes back.

```
projects/arcade-box/
├── device.yaml
├── main.cx
├── apps/saves.ps
└── assets/{arcade.svg, tone.wav}
```

```yaml
apiVersion: cppux/v1
kind: touch_grid
metadata: { name: arcade_box, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, arch: x86_64, render: drm, role: appliance, gpu: vulkan, controls: painted }
script_mode: aot

interaction:
  pointer: false
  keyboard: false
  gamepad: true
  focus_ring: ten_foot
  target_min: 120px
  timeout_s: 0

grid: { columns: 4, rows: 2, tile_gap_px: 28, paging: true, tile_shape: rounded }

tokens:
  color: { primary: "#7C4DFF", surface: "#0A0A12", ink: "#FFFFFF", dim: "#8A8AA3" }
  font:  { body: 20pt, title: 40pt }

windows: { defaults: { decorated: false, fullscreen: true, close_action: hide } }
capabilities: { system.run: { allow: [/opt/games/*], deny_shell: true }, fs.write: true }
applications:
  - { name: saves, source: apps/saves.ps, category: games }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::apps" import apps
from "lib::input" import input
from "lib::power" import power
from "image:assets/arcade.svg" import arcade
from "wav:assets/tone.wav" import tone
from "material:rounded" import icons:
    sizes = [48, 64]
    names = ["apps", "sports_esports", "settings", "check"]

on boot:
    input.pointer_enable(False)
    input.gestures(False)
    ui.set("#brand", image=arcade)
    launcher.present("grid")
    ui.focus_first()

on gamepad(g):
    match g.button:
        case "dpad_left":  ui.focus_prev(); tone.play(volume=0.2)
        case "dpad_right": ui.focus_next(); tone.play(volume=0.2)
        case "dpad_up":    ui.focus_row(-1)
        case "dpad_down":  ui.focus_row(1)
        case "a":          ui.activate_focused()
        case "b":          launcher.present("grid")
        case "start":      launcher.present("tiles")
        case _: pass

on power.thermal_throttle:
    ui.set("#perf", text="Performance limited")
```

```python
# apps/saves.ps
from "lib::ui" import ui
from "lib::fs" import fs
from "lib::vault" import vault

slots = []

async def load():
    global slots
    slots = await vault.search("kind:savegame")
    ui.set("#count", text=f"{len(slots)} saved games")

async def backup(slot):
    ok, err = await vault.sync()
    ui.toast("Backed up" if ok else f"Backup failed: {err}")

on create:
    win = ui.window(title="Saved Games", size=(1920, 1080), decorated=False, fullscreen=True)
    col = ui.column(spacing=24, padding=64)
    col.add(ui.label(text="Saved Games", font_size=40))
    col.add(ui.label(id="count", text="", font_size=20))
    grid = ui.grid(columns=4, spacing=28)
    for s in slots:
        grid.add(ui.button(text=s.name, height=160, on_click=lambda: backup(s)))
    col.add(grid)
    win.add(col)
    load()

on close:
    return False
```

```bash
gen-desktop build projects/arcade-box/device.yaml --gpu vulkan --download --out out/arcade
gen-desktop image projects/arcade-box/device.yaml --media usb --boot-mode both \
    --image-mode appliance --bootloader grub --out out/arcade
```

---

## 4. `ledger-server` — encrypted database with long-term editing

A keyboard-driven console for a database server. Records are encrypted with envelope keys, edits are revisioned, and state is authoritative on the server with a local connector for continuity.

```
projects/ledger-server/
├── device.yaml
├── main.cx
├── apps/{record.ps, keys.ps}
└── assets/ledger.svg
```

```yaml
apiVersion: cppux/v1
kind: dashboard
metadata: { name: ledger_server, version: 1.0.0, description: "Encrypted record console" }
scripts: [main.cx]
target: { platform: auto, render: auto, role: application, controls: hybrid }
script_mode: aot

interaction: { pointer: true, keyboard: true, focus_ring: standard, target_min: 36px }

shell: { launcher: { style: search } }

state:
  persistence: server
  durability: revisioned          # append-only revision log, never destructive
  retention_years: 25
  connector:
    endpoint: "wss://ledger.example/state"
    cache: ~/.cache/ledger
    sync: on_change
    conflict: manual
    offline: read_write_queue
    resume: true                  # long editing sessions survive disconnects

security:
  at_rest: aes-256-gcm
  key_derivation: pbkdf2-sha256
  iterations: 600000
  envelope: true                  # per-record data key wrapped by a master key
  rotation_days: 90
  audit: append_only

capabilities:
  crypto: true
  vault.write: true
  fs.write: true
  auth: true

windows:
  defaults: { decorated: true, placement: center }
  rules:
    - match: { class: "ledger-keys" }
      set: { ai: false, always_on_top: true }

applications:
  - { name: record, source: apps/record.ps, category: database }
  - { name: keys,   source: apps/keys.ps,   category: security }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::vault" import vault
from "lib::session" import session
from "lib::notify" import notify
from "image:assets/ledger.svg" import ledger
from "material:sharp" import icons:
    sizes = [16, 24]
    names = ["search", "lock", "check", "warning"]

on create:
    session.single_instance("ledger")
    ui.set("#brand", image=ledger)
    st = vault.index_status()
    ui.set("#status", text=f"index epoch {st.epoch}, {st.coverage}% covered")

on command(cmd):                      # Ctrl+K palette
    match cmd:
        case "sync":    vault.sync()
        case "rotate":  launcher.present("keys")
        case "audit":   ui.show("#audit")
        case _:         ui.toast("Unknown command")

on connector.offline:
    ui.set("#mode", text="Offline - edits queued")
    notify.send("Ledger offline", "Edits are queued and will sync.")

on connector.conflict(c):
    ui.dialog(title="Conflicting revision", body=c.summary, actions=["mine", "theirs", "merge"])
```

```python
# apps/record.ps
from "lib::ui" import ui
from "lib::crypto" import crypto
from "lib::vault" import vault
from "lib:cppux-ledger" import ledger:
    def open(table: str) -> handle
    def revisions(key: str) -> array
    def commit(key: str, blob: object, base_rev: number) -> object callback done(ok: object, err: string)

table = None
current = ""
base_rev = 0
master = None

async def open_record(key):
    global current, base_rev, master
    current = key
    revs = ledger.revisions(key)
    base_rev = revs[0].rev if len(revs) > 0 else 0
    master = crypto.derive(session.passphrase(), "ledger-master", 600000)
    box = revs[0].blob
    text, err = await crypto.decrypt(master, box.nonce, box.ciphertext, box.tag)
    if err != "":
        ui.toast("Cannot decrypt record")
        return
    ui.set("#editor", text=text)
    ui.set("#rev", text=f"revision {base_rev}, {len(revs)} in history")

async def save():
    # Envelope encryption: a fresh data key per commit, wrapped by the master key.
    dk = crypto.random_bytes(32)
    box, err = await crypto.encrypt(dk, ui.get("#editor").text)
    if err != "":
        ui.toast("Encryption failed")
        return
    wrapped, e2 = await crypto.encrypt(master, dk)
    ok, err2 = await ledger.commit(current, {"blob": box, "wrapped": wrapped}, base_rev)
    if ok:
        ui.toast("Committed")
        open_record(current)
    else:
        ui.dialog(title="Base revision moved", body=err2, actions=["reload", "merge"])

on create:
    win = ui.window(title="Record", size=(900, 640))
    col = ui.column(spacing=12, padding=20)
    col.add(ui.label(id="rev", text="", font_size=13))
    col.add(ui.textfield(id="editor", multiline=True))
    bar = ui.row()
    bar.add(ui.button(text="Commit", on_click=lambda: save()))
    bar.add(ui.button(text="History", on_click=lambda: ui.show("#history")))
    col.add(bar)
    win.add(col)

on key(k):
    if k.ctrl and k.text == "s":
        save()

on close:
    return True
```

```bash
gen-desktop build projects/ledger-server/device.yaml --download --out out/ledger
gen-desktop build projects/ledger-server/device.yaml --target windows --controls native --out out/ledger-win
gen-desktop build projects/ledger-server/device.yaml --target macos --controls native --out out/ledger-mac
gen-desktop package projects/ledger-server/device.yaml --format deb --format msi --format dmg --out out/ledger
```

Long-term editing is a durability property, not a UI trick: append-only revisions, optimistic concurrency on `base_rev`, queued offline writes, and manual conflict resolution. Nothing is silently overwritten.

---

## 5. `clinic-intake` — accessible patient intake

Touch first, voice optional, very large type, and a privacy posture that keeps no local record.

```
projects/clinic-intake/
├── device.yaml
├── main.cx
├── apps/intake.ps
└── assets/{clinic.svg, tone.wav}
```

```yaml
apiVersion: cppux/v1
kind: kiosk
metadata: { name: clinic_intake, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: appliance, gpu: gl, controls: painted }
script_mode: aot

interaction:
  pointer: false
  touch: true
  voice: true
  focus_ring: high_contrast
  target_min: 88px
  timeout_s: 90

kiosk: { primary_app: intake, hide_cursor: true, idle_return_seconds: 90, pin_exit: true }

tokens:
  color: { primary: "#00695C", surface: "#FFFFFF", ink: "#10201C" }
  font:  { body: 22pt, title: 34pt }

accessibility: { screen_reader: true, reduce_motion: true, high_contrast: true }

state: { persistence: server, connector: { endpoint: "wss://clinic.example/intake", cache: none, offline: deny } }
capabilities: { speech: true, vault.write: true, fs.write: false }
applications:
  - { name: intake, source: apps/intake.ps, category: health }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::speech" import speech
from "lib::session" import session
from "image:assets/clinic.svg" import clinic
from "material:rounded" import icons:
    sizes = [32, 48]
    names = ["check", "mic", "warning"]

on boot:
    ui.set("#brand", image=clinic)
    speech.speak("Welcome. Touch the screen or say begin.")
    speech.wake_word("begin")

on speech.final(t):
    if "begin" in t:
        launcher.present("intake")

on idle:
    session.lock()
    ui.set("#prompt", text="Touch to begin")
```

```python
# apps/intake.ps
from "lib::ui" import ui
from "lib::speech" import speech
from "lib::vault" import vault
from "wav:assets/tone.wav" import tone

answers = {}
step = 0
fields = ["reason", "duration", "pain"]

def ask():
    q = fields[step]
    ui.set("#question", text=q.capitalize() + "?")
    speech.speak(q + "?")

async def record(text):
    global step
    answers[fields[step]] = text
    tone.play(volume=0.3)
    step = step + 1
    if step >= len(fields):
        ok, err = await vault.write(f"intake/{time.monotonic()}", answers)
        ui.set("#question", text="Thank you. Please take a seat.")
        speech.speak("Thank you. Please take a seat.")
        return
    ask()

on create:
    win = ui.window(title="Intake", size=(1080, 1920), decorated=False, fullscreen=True)
    col = ui.column(spacing=32, padding=48)
    col.add(ui.label(id="question", text="", font_size=34))
    for choice in ["A little", "Moderate", "Severe"]:
        col.add(ui.button(text=choice, height=110, on_click=lambda: record(choice)))
    col.add(ui.button(text="Speak answer", height=110, icon="material/mic",
                      on_click=lambda: speech.listen()))
    win.add(col)
    ask()

on speech.final(t):
    record(t)

on close:
    return False
```

```bash
gen-desktop build projects/clinic-intake/device.yaml --download --out out/clinic
gen-desktop image projects/clinic-intake/device.yaml --media iso --image-mode appliance --out out/clinic
```

---

## 6. `transit-board` — departure board nobody touches

A display, not an interface. Scheduled content, spoken announcements, and a watchdog.

```
projects/transit-board/
├── device.yaml
├── main.cx
├── apps/board.ps
└── assets/{transit.svg, tone.wav}
```

```yaml
apiVersion: cppux/v1
kind: signage
metadata: { name: transit_board, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: appliance, gpu: gl }
script_mode: aot

interaction: { pointer: false, keyboard: false, touch: false, voice: false, focus_ring: none }

signage:
  zones: [{ id: rows, rect: [0, 0, 1920, 960] }, { id: ticker, rect: [0, 960, 1920, 120] }]
  watchdog: { reboot_after_ms: 120000 }
  schedule: [{ from: "05:00", to: "23:30" }]

tokens:
  color: { primary: "#FFB300", surface: "#000000", ink: "#FFFFFF" }
  font: { body: 26pt, title: 44pt }

capabilities: { speech: true, net: true }
applications:
  - { name: board, source: apps/board.ps, category: transit }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::time" import time
from "lib::net" import net
from "image:assets/transit.svg" import transit
from "material:filled" import icons:
    sizes = [32]; names = ["warning", "check"]

on create:
    ui.set("#brand", image=transit)

on tick(30000ms):
    ui.set("#clock", text=time.now("HH:mm"))

on net.change:
    if net.status() == "offline":
        ui.set("#ticker", text="Live times unavailable - showing schedule")
```

```python
# apps/board.ps
from "lib::ui" import ui
from "lib::speech" import speech
from "lib::vault" import vault
from "wav:assets/tone.wav" import tone

rows = []

async def refresh():
    global rows
    hits = await vault.search("kind:departure")
    rows = hits
    text = ""
    for r in rows:
        text = text + f"{r.time}  {r.destination}  {r.platform}\n"
    ui.set("#rows", text=text)

def announce(r):
    tone.play(volume=0.4)
    speech.speak(f"{r.destination}, departing {r.time}, platform {r.platform}")

on create:
    win = ui.window(title="Departures", size=(1920, 1080), decorated=False, fullscreen=True)
    win.add(ui.label(id="rows", text="", font_size=26))
    win.add(ui.label(id="ticker", text="", font_size=26))
    refresh()

on tick(20000ms):
    refresh()

on tick(120000ms):
    if len(rows) > 0:
        announce(rows[0])

on close:
    return False
```

```bash
gen-desktop build projects/transit-board/device.yaml --download --boot systemd --restart always --out out/transit
gen-desktop image projects/transit-board/device.yaml --media iso --image-mode appliance --out out/transit
```

---

## 7. `forge-hmi` — factory panel operated with gloves

Eighty-eight pixel targets, no small text, alarm handling that cannot be missed, and a PLC link over Modbus.

```
projects/forge-hmi/
├── device.yaml
├── main.cx
├── apps/panel.ps
└── assets/{plant.svg, tone.wav}
```

```yaml
apiVersion: cppux/v1
kind: industrial_hmi
metadata: { name: forge_hmi, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, arch: aarch64, render: drm, role: appliance, gpu: gl }
script_mode: aot

interaction: { pointer: false, touch: true, focus_ring: high_contrast, target_min: 88px, timeout_s: 0 }

hmi:
  protocol: modbus_tcp
  endpoint: 192.168.1.50:502
  tags:
    - { name: furnace_c, register: 40001, type: float32, unit: "C", widget: gauge }
    - { name: conveyor, coil: 100, type: bool, widget: relay_toggle }
  trends: [{ tags: [furnace_c], window_s: 3600 }]
  alarms:
    - { tag: furnace_c, high: 1200, severity: critical, message: "Furnace over temperature" }

tokens:
  color: { primary: "#F2AA4C", surface: "#101820", ink: "#FFFFFF", alarm: "#FF3B30" }
  font: { body: 24pt, title: 40pt }

build: { optimization: Os }
capabilities: { serial: true }
applications:
  - { name: panel, source: apps/panel.ps, category: industrial }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::time" import time
from "lib::net" import net
from "image:assets/plant.svg" import plant
from "material:filled" import icons:
    sizes = [32, 48]; names = ["warning", "check"]

on create:
    ui.set("#plant", image=plant)

on tick(1000ms):
    ui.set("#stamp", text=time.now("HH:mm:ss"))

on net.change:
    if net.status() == "offline":
        ui.toast("PLC link lost", icon=icons.warning)
```

```python
# apps/panel.ps
from "lib::ui" import ui
from "lib::serial" import serial
from "wav:assets/tone.wav" import alarm

plc = None
history = []
acknowledged = False

async def poll():
    global history
    regs, err = await serial.read_registers(plc, 40001, 1)
    if err != "":
        ui.set("#link", text="LINK DOWN")
        return
    temp = regs[0]
    history.append(temp)
    if len(history) > 240:
        history.pop(0)
    ui.set("#temp", value=temp)
    ui.set("#trend", series=history)
    if temp > 1200 and not acknowledged:
        alarm.play(volume=1.0)
        ui.set("#alarm", text="OVER TEMPERATURE - ACKNOWLEDGE")

def ack():
    global acknowledged
    acknowledged = True
    ui.set("#alarm", text="acknowledged")

on create:
    plc = serial.modbus_tcp("192.168.1.50:502")
    win = ui.window(title="Forge", size=(1280, 800), decorated=False, fullscreen=True)
    col = ui.column(spacing=20, padding=32)
    col.add(ui.gauge(id="temp", range=[0, 1400], unit="C"))
    col.add(ui.trend_chart(id="trend", window_s=3600))
    col.add(ui.label(id="alarm", text="", font_size=28))
    col.add(ui.button(text="ACKNOWLEDGE", height=96, on_click=lambda: ack()))
    col.add(ui.label(id="link", text="LINK OK", font_size=20))
    win.add(col)

on tick(500ms):
    poll()

on close:
    return False
```

```bash
gen-desktop build projects/forge-hmi/device.yaml --arch aarch64 --compiler clang++ \
    --sysroot /opt/sysroots/arm64 --download --opt Os --out out/forge
gen-desktop image projects/forge-hmi/device.yaml --arch aarch64 --media usb \
    --image-mode appliance --boot-mode uefi --out out/forge
```

---

## 8. `studio-daw` — music workstation with a MIDI controller

The AI server composes the arrangement view. Audio and MIDI stay native. One key removes AI from the room.

```
projects/studio-daw/
├── device.yaml
├── main.cx
├── apps/{transport.ps, mixer.ps}
└── assets/studio.svg
```

```yaml
apiVersion: cppux/v1
kind: ai_desktop
metadata: { name: studio_daw, version: 1.0.0 }
scripts:
  - { source: main.cx, mode: aot }
  - { source: arrange.cx, mode: vm, sandbox: standard }
target: { platform: linux, render: wayland, role: shell, gpu: gl }
script_mode: hybrid

interaction: { pointer: true, keyboard: true, midi: true, focus_ring: standard, target_min: 40px }

shell:
  presentation: hybrid
  fallback: static
  taskbar: { items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}] }

copilot:
  endpoints: { session: "wss://ai.studio.example/session" }
  capabilities: [ui.stream]
  policy: { default: enabled, confirm_actions: true }

windows:
  rules:
    - match: { class: "daw-mixer" }
      set: { ai: false }

audio: { backend: pipewire, rate: 48000, block: 128, rt_priority: 80 }
capabilities: { ai: true, midi: true, audio: true, fs.write: true }
applications:
  - { name: transport, source: apps/transport.ps, category: music }
  - { name: mixer,     source: apps/mixer.ps,     category: music }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::midi" import midi
from "lib::ai" import ai
from "image:assets/studio.svg" import studio
from "material:rounded" import icons:
    sizes = [24]; names = ["check", "warning", "piano"]

on boot:
    ui.set("#brand", image=studio)
    ports = midi.ports()
    if len(ports) == 0:
        ui.toast("No MIDI controller found", icon=icons.warning)
    else:
        midi.open(ports[0].id)
        ui.toast(f"Controller: {ports[0].name}", icon=icons.piano)

on key(k):
    if k.text == "F12":
        ui.ai("#window", False)
        ui.toast("Performance mode - AI off")

on ai.off:
    ui.set("#badge", text="AI off")
```

```python
# apps/transport.ps
from "lib::ui" import ui
from "lib::midi" import midi
from "lib:cppux-audio" import audio:
    def open(backend: str, rate: number, block: number) -> object
    def transport_play() -> bool
    def transport_stop() -> bool
    def note_on(note: number, velocity: number) -> bool
    def note_off(note: number) -> bool
    def meters() -> array
    def xruns() -> number

playing = False
c = None

def toggle():
    global playing
    if playing:
        audio.transport_stop()
    else:
        audio.transport_play()
    playing = not playing

def draw():
    levels = audio.meters()
    i = 0
    for m in levels:
        h = math.max(2, m.peak * 120)
        c.fill(c.rounded_rect(12 + i * 26, 140 - h, 18, h, 3), c.solid(token.color.primary))
        i = i + 1
    c.invalidate(0, 0, c.width, 150)

on create:
    st = audio.open("pipewire", 48000, 128)
    if not st.ok:
        ui.toast("Audio engine unavailable")
        return
    c = ui.canvas(id="meters", size=(320, 160), frame_ms=16)
    ui.add(c)

on midi.note_on(note, velocity, channel):
    audio.note_on(note, velocity)

on midi.note_off(note, channel):
    audio.note_off(note)

on tick(16ms):
    draw()
    if audio.xruns() > 0:
        ui.set("#xruns", text=f"xruns {audio.xruns()}")

on key(k):
    if k.text == " ":
        toggle()

on close:
    return True
```

```bash
gen-desktop build projects/studio-daw/device.yaml --script-mode hybrid --download --out out/studio
gen-desktop preview projects/studio-daw/device.yaml out/studio/arrange.png
gen-desktop preview projects/studio-daw/device.yaml out/studio/static.png --offline
gen-desktop package projects/studio-daw/device.yaml --format deb --format flatpak --out out/studio
```

---

## 9. `pocket-phone` — a phone tailored to its motherboard

Gestures, safe areas, one-handed reach, and a board file that decides the kernel, drivers, and panel geometry.

```
projects/pocket-phone/
├── device.yaml
├── boards/sm8550.yaml
├── main.cx
├── apps/dialer.ps
└── assets/pocket.svg
```

```yaml
# boards/sm8550.yaml
board:
  id: qcom-sm8550
  arch: aarch64
  cpu_flags: ["-march=armv8.2-a+crypto+fp16"]
  gpu:     { vendor: adreno, model: 740, driver: freedreno, api: vulkan }
  display: { connector: DSI-1, width: 1080, height: 2400, dpi: 395, refresh_hz: 120,
             safe_area: { top: 96, bottom: 64 } }
  touch:   { controller: goodix-gt9916, bus: i2c, points: 10 }
  modem:   { stack: modemmanager, protocol: qmi, device: /dev/cdc-wdm0 }
  audio:   { card: sm8550-snd, ucm: WCD9385, rate: 48000, block: 128 }
  sensors: [accel, gyro, proximity, ambient]
  power:   { battery: qcom-pmic, thermal_zones: [cpu, gpu, battery] }
  kernel:  { defconfig: sm8550_defconfig, dtb: qcom/sm8550-mtp.dtb,
             fragments: [cppux-mobile.config] }
  drivers: [mesa-freedreno, adreno-firmware, goodix, qmi, alsa-ucm-conf]
```

```yaml
# device.yaml
apiVersion: cppux/v1
kind: mobile
metadata: { name: pocket, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, arch: aarch64, render: drm, role: shell, gpu: vulkan }
script_mode: aot

interaction: { pointer: false, touch: true, keyboard: false, focus_ring: none, target_min: 56px }

mobile:
  status_bar: { height: 32px, items: [signal, wifi, battery, clock] }
  navigation: gestures
  drawer: { columns: 4, icon_size: 56px }
  quick_settings: [airplane, wifi, bluetooth, flashlight, dnd]
  reach: one_handed
  haptics: true

icons: { set: material, style: rounded, sizes: [24, 32] }
capabilities: { telephony: true, sensors: true, power: true, fs.write: true }
applications:
  - { name: dialer, source: apps/dialer.ps, category: telephony }
image: { boot: uefi, media: usb, mode: appliance, bootloader: systemd-boot }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::apps" import apps
from "lib::net" import net
from "lib::telephony" import telephony
from "lib::power" import power
from "lib::sensors" import sensors
from "lib::haptics" import haptics
from "material:rounded" import icons:
    sizes = [24, 32]
    names = ["wifi", "signal", "battery", "apps", "phone"]

def status():
    ui.set("#signal", value=telephony.signal())
    ui.set("#wifi", value=net.status())
    ui.set("#battery", value=power.percent())

on boot:
    ui.safe_area(board.display.safe_area)
    status()

on tick(30000ms):
    status()

on gesture(g):
    match g.kind:
        case "swipe_up":   launcher.present("drawer"); haptics.tap()
        case "swipe_down": ui.show("#shade")
        case "swipe_left": apps.back(); haptics.tap()
        case _: pass

on power.low:
    ui.set("#refresh", value=60)
    ui.toast("Battery saver")

on sensors.proximity(near):
    if near:
        ui.screen_off()

on suspend:
    ui.frame_ms = 0

on resume:
    status()
    ui.frame_ms = 16
```

```python
# apps/dialer.ps
from "lib::ui" import ui
from "lib::telephony" import telephony
from "lib::haptics" import haptics

number = ""

def press(d):
    global number
    number = number + d
    ui.set("#number", text=number)
    haptics.tap()
    telephony.dtmf(d)

async def call():
    if number != "":
        ok, err = await telephony.dial(number)
        if not ok:
            ui.toast(err)

on create:
    win = ui.window(title="Phone", decorated=False, fullscreen=True)
    col = ui.column(spacing=16, padding=24)
    col.add(ui.label(id="number", text="", font_size=34, align="center"))
    grid = ui.grid(columns=3, spacing=12)
    for d in ["1","2","3","4","5","6","7","8","9","*","0","#"]:
        grid.add(ui.button(text=d, height=76, on_click=lambda: press(d)))
    col.add(grid)
    col.add(ui.button(text="Call", height=72, anchor="bottom", on_click=lambda: call()))
    win.add(col)

on close:
    return False
```

```bash
gen-desktop build projects/pocket-phone/device.yaml \
    --board projects/pocket-phone/boards/sm8550.yaml --compiler clang++ --download --out out/pocket
gen-desktop image projects/pocket-phone/device.yaml \
    --board projects/pocket-phone/boards/sm8550.yaml --media usb --boot-mode uefi --out out/pocket
```

---

## 10. `field-slate` — offline-first field tablet

Sunlight palette, gloved targets, forms that hot-reload on the VM, and a connector that queues everything until there is signal.

```
projects/field-slate/
├── device.yaml
├── main.cx
├── forms/survey.ps
└── assets/{slate.svg, tone.wav}
```

```yaml
apiVersion: cppux/v1
kind: touch_grid
metadata: { name: field_slate, version: 1.0.0 }
scripts:
  - { source: main.cx, mode: aot }
  - { source: forms/survey.ps, mode: vm, sandbox: standard, fuel: 800000 }
target: { platform: linux, arch: aarch64, render: wayland, role: appliance, gpu: gl, controls: painted }
script_mode: hybrid

interaction: { pointer: false, touch: true, focus_ring: high_contrast, target_min: 72px, timeout_s: 0 }

grid: { columns: 3, rows: 2, tile_gap_px: 24, paging: true, tile_shape: rounded }

tokens:
  color: { primary: "#0057B7", surface: "#FFFFFF", ink: "#000000", dim: "#4A4A4A" }
  font: { body: 18pt, title: 28pt }

vm: { hot_reload: true, sandbox: standard, heap_mb: 16 }

state:
  persistence: server
  connector:
    endpoint: "wss://field.example/collect"
    cache: ~/.cache/slate
    sync: on_reconnect
    conflict: manual
    offline: read_write_queue

capabilities: { vault.write: true, fs.write: true, sensors: true }
applications:
  - { name: survey, source: forms/survey.ps, category: field }
build: { optimization: Os }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::net" import net
from "lib::vault" import vault
from "lib::power" import power
from "image:assets/slate.svg" import slate
from "material:filled" import icons:
    sizes = [32, 48]; names = ["check", "warning", "cloud_off"]

pending = 0

async def sync():
    global pending
    st = await vault.sync()
    pending = st.pending
    ui.set("#pending", text=f"{pending} records queued")

on create:
    ui.set("#brand", image=slate)
    launcher.present("grid")
    sync()

on net.change:
    if net.status() == "online":
        sync()
        ui.toast("Synced", icon=icons.check)
    else:
        ui.set("#mode", text="Offline - recording locally", icon=icons.cloud_off)

on power.low:
    ui.set("#refresh", value=30)
```

```python
# forms/survey.ps  (runs on the embedded VM; hot-reloadable in the field)
from "lib::ui" import ui
from "lib::vault" import vault
from "lib::sensors" import sensors
from "wav:assets/tone.wav" import tone

answers = {}
step = 0
fields = ["site", "condition", "notes"]

def ask():
    ui.set("#question", text=fields[step].capitalize())

async def record(value):
    global step
    answers[fields[step]] = value
    tone.play(volume=0.3)
    step = step + 1
    if step >= len(fields):
        answers["gps"] = sensors.read("location") ?? "unavailable"
        ok, err = await vault.write(f"survey/{time.monotonic()}", answers)
        ui.set("#question", text="Saved. It will upload when you have signal.")
        step = 0
        answers.clear()
        return
    ask()

on create:
    win = ui.window(title="Survey", size=(1280, 800), decorated=False, fullscreen=True)
    col = ui.column(spacing=24, padding=40)
    col.add(ui.label(id="question", text="", font_size=28))
    for choice in ["Good", "Fair", "Poor"]:
        col.add(ui.button(text=choice, height=96, on_click=lambda: record(choice)))
    win.add(col)
    ask()

on close:
    return False
```

```bash
gen-desktop build projects/field-slate/device.yaml --arch aarch64 --compiler clang++ \
    --download --vm-hot-reload --out out/slate
gen-desktop image projects/field-slate/device.yaml --arch aarch64 --media usb \
    --image-mode appliance --out out/slate
```

---

## 11. Master build script

```bash
#!/usr/bin/env bash
# build_all.sh
set -euo pipefail
python tools/gen_wav.py

declare -A FLAGS=(
  [vault-atm]="--render drm --role appliance --gpu none --opt Os"
  [campus-lab]="--render wayland --role shell --gpu gl --script-mode hybrid --boot systemd"
  [arcade-box]="--render drm --role appliance --gpu vulkan"
  [ledger-server]="--target linux --controls hybrid"
  [clinic-intake]="--render wayland --role appliance --gpu gl"
  [transit-board]="--render wayland --role appliance --gpu gl --boot systemd --restart always"
  [forge-hmi]="--arch aarch64 --compiler clang++ --sysroot /opt/sysroots/arm64 --render drm --role appliance --opt Os"
  [studio-daw]="--render wayland --role shell --gpu gl --script-mode hybrid"
  [pocket-phone]="--board projects/pocket-phone/boards/sm8550.yaml --compiler clang++"
  [field-slate]="--arch aarch64 --compiler clang++ --render wayland --role appliance --vm-hot-reload"
)

for proj in "${!FLAGS[@]}"; do
  echo "=== $proj ==="
  gen-desktop lint  "projects/$proj/device.yaml" --strict
  gen-desktop fetch "projects/$proj/device.yaml"
  gen-desktop build "projects/$proj/device.yaml" ${FLAGS[$proj]} \
      --download --offline --out "out/$proj" --verbose
  gen-desktop preview "projects/$proj/device.yaml" "out/$proj/preview.png"
done
echo "Ten devices built. Previews in out/*/preview.png"
```

Fetch once, then build offline: every asset is cached and pinned, so the second run needs no network and produces identical bytes.

---

## 12. Packaging and images

```bash
# Desktop and console deliverables
gen-desktop package projects/campus-lab/device.yaml   --format deb --format flatpak --out out/campus-lab
gen-desktop package projects/ledger-server/device.yaml --format deb --format msi --format dmg --out out/ledger-server
gen-desktop package projects/studio-daw/device.yaml    --format deb --format appimage --out out/studio-daw

# Appliance images
gen-desktop image projects/vault-atm/device.yaml    --media usb --boot-mode uefi --image-mode appliance --out out/vault-atm
gen-desktop image projects/arcade-box/device.yaml   --media iso --boot-mode both --image-mode appliance --out out/arcade-box
gen-desktop image projects/forge-hmi/device.yaml    --arch aarch64 --media usb --image-mode appliance --out out/forge-hmi
gen-desktop image projects/pocket-phone/device.yaml --board projects/pocket-phone/boards/sm8550.yaml --media usb --out out/pocket-phone
```

---

## 13. What each build produces

```
out/<project>/
├── gen/
│   ├── app.cpp                 entry point, identical on every OS
│   ├── host_registry.cpp       shared bindings for AOT and VM
│   ├── abi/component.hpp       standard abstract template
│   ├── imports/*.hpp           generated bridges
│   ├── <name>.cpp              AOT-lowered scripts
│   ├── vm/<name>_bc.cpp        embedded bytecode arrays
│   └── vm_boot.cpp             VM instantiated inside main()
├── resources/
│   ├── icons/    images/    sounds/    fonts/
│   ├── manifest.json           origin, license, sha256, bytes
│   └── component.json          kind, mode, arch, driver
├── bin/<name>  bin/plugins/*.so
├── deploy/                     systemd unit, .desktop, launch.sh
├── package/                    delivery artifacts
├── image/                      kernel, initramfs, rootfs, ISO or USB
├── CMakeLists.txt              rebuildable without Python
└── preview.png
```

---

## 14. What the ten devices teach

| Lesson | Where it is demonstrated |
|---|---|
| Input model is a design decision, not a default | `interaction` in every project |
| Some devices must never keep local state | vault-atm, clinic-intake |
| Some must keep working with no network | field-slate, campus-lab |
| Long-term editing needs revisions and conflicts | ledger-server |
| Untrusted user code needs a sandbox and a fuel budget | campus-lab, field-slate |
| Real-time work never touches the AI plane | studio-daw |
| The motherboard is part of the definition | pocket-phone, forge-hmi |
| A display with no input is still a device | transit-board |
| Gloved and low-vision users need bigger everything | forge-hmi, clinic-intake |
| One source, many operating systems | ledger-server |

Run `build_all.sh` and you have ten purposes for an operating system, ten interaction styles, and one compiler contract holding them together.
