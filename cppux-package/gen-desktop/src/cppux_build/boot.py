"""Boot/deployment artifacts, board-aware."""
from __future__ import annotations
from pathlib import Path
from .codegen import cpp_identifier


def emit_boot(doc, out: Path, args):
    if args.boot == "none": return
    name = doc["metadata"]["name"]
    deploy = out/"deploy"; deploy.mkdir(parents=True, exist_ok=True)
    exe = f"/opt/cppux/bin/{cpp_identifier(name)}"
    board = doc.get("board") or {}
    env = []
    if args.host=="qt" and args.qpa:
        env.append(f"Environment=QT_QPA_PLATFORM={args.qpa}")
        if args.qpa=="eglfs": env.append("Environment=QT_QPA_EGLFS_INTEGRATION=eglfs_kms")
    if args.host=="gtk": env.append("Environment=GDK_BACKEND=wayland")
    if (board.get("display") or {}).get("rotation"):
        env.append(f"Environment=CPPUX_ROTATION={board['display']['rotation']}")
    if doc.get("target",{}).get("render") == "drm" and board.get("display",{}).get("connector"):
        env.append(f"Environment=CPPUX_DRM_CONNECTOR={board['display']['connector']}")

    if args.boot in ("systemd","kiosk","boot2qt"):
        after = "graphical.target" if args.boot=="systemd" and not args.qpa else "systemd-user-sessions.service"
        (deploy/f"{name}.service").write_text(f"""[Unit]
Description=CPPUX component ({name})
After={after}
{"Conflicts=getty@tty1.service" if args.qpa in ("eglfs","linuxfb") else ""}

[Service]
ExecStart={exe}
{chr(10).join(env)}
Restart={args.restart}
RestartSec=2
User=cppux
SupplementaryGroups=input video render

[Install]
WantedBy=multi-user.target
""")
        if args.boot=="kiosk":
            (deploy/"launch.sh").write_text(f"#!/bin/sh\nexec cage -- {exe}\n")
        if args.boot=="boot2qt":
            (deploy/"boot2qt.inc").write_text(
                f'SYSTEMD_SERVICE:${{PN}} = "{name}.service"\nENVIRONMENT = "QT_QPA_PLATFORM=eglfs"\n')
    if args.boot=="autostart":
        (deploy/f"{name}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\nExec={exe}\nX-GNOME-Autostart-enabled=true\n")
    if args.boot != "kiosk":
        exports = " ".join(e.split("=",1)[1] for e in env)
        (deploy/"launch.sh").write_text(f"#!/bin/sh\n{exports} exec {exe}\n")
