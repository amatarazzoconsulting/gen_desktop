"""Bootable images: board kernel/DTB, drivers, initramfs, session, bootloader, ISO/USB."""
from __future__ import annotations
import json, shutil, subprocess
from pathlib import Path
from .errors import CppuxError
from . import deps
from .codegen import cpp_identifier
from .board import kernel_recipe

BOOTLOADERS = ["grub","systemd-boot","limine"]


def build_image(doc, args, out: Path, log):
    cfg = doc.get("image", {})
    boot = args.boot_mode or cfg.get("boot","both")
    media = args.media or cfg.get("media","iso")
    mode = args.image_mode or cfg.get("mode","live")
    bl = args.bootloader or cfg.get("bootloader","grub")
    if bl not in BOOTLOADERS: raise CppuxError("E912", f"unknown bootloader '{bl}'", 8)
    need = ["mksquashfs","cpio","gzip","dd"]
    if media == "iso": need += ["xorriso"]
    if boot in ("uefi","both"): need += ["mkfs.vfat","mmd","mcopy"]
    if bl == "grub": need += ["grub-mkimage","grub-mkstandalone"]
    if args.kernel_source or cfg.get("kernel_source"): need += ["make"]
    deps.require(need, args, log, "OS image creation")

    img = out/"image"; root = img/"rootfs"
    for d in ("boot","EFI/BOOT","usr/bin","usr/share","etc/cppux","proc","sys","dev","run"):
        (root/d).mkdir(parents=True, exist_ok=True)
    name = doc["metadata"]["name"]; bin_name = cpp_identifier(name)

    log.section("image:kernel"); kver = _kernel(cfg,args,img,root,log)
    log.section("image:drivers"); _drivers(cfg,img,root,log,doc)
    log.section("image:payload")
    shutil.copy2(out/"bin"/bin_name, root/"usr/bin"/bin_name)
    shutil.copytree(out/"resources", root/f"usr/share/{name}", dirs_exist_ok=True)
    _shell(doc,cfg,root,name,bin_name)
    log.section("image:initramfs"); initrd = _initramfs(cfg,args,img,root,kver,name,bin_name,mode,log)
    log.section("image:install"); _tailoring(cfg,args,root,name,mode,doc)
    log.section("image:bootloader"); _bootloader(bl,boot,img,root,name,mode,log)
    if media == "iso":
        log.section("image:iso"); return _iso(img,root,boot,bl,name,args,log)
    log.section("image:usb"); return _usb(img,name,args,log)


def _kernel(cfg,args,img,root,log):
    rec = kernel_recipe(cfg.get("__doc__", {})) if False else {}
    src = args.kernel_source or cfg.get("kernel_source")
    if src:
        ksrc = Path(src)
        if not (ksrc/"Makefile").is_file():
            raise CppuxError("E913", f"kernel source not found at {ksrc}", 8)
        if args.kernel_config or cfg.get("kernel_config"):
            shutil.copy2(args.kernel_config or cfg["kernel_config"], ksrc/".config")
        elif cfg.get("kernel_defconfig"):
            log.run(f"make {cfg['kernel_defconfig']}", ksrc)
        else:
            log.run("make defconfig", ksrc)
        for o in ("CONFIG_DRM","CONFIG_DRM_KMS_HELPER","CONFIG_INPUT_EVDEV","CONFIG_USB_SUPPORT",
                  "CONFIG_BLK_DEV_INITRD","CONFIG_EFI_STUB","CONFIG_DEVTMPFS","CONFIG_DEVTMPFS_MOUNT"):
            log.run(f"scripts/config --enable {o}", ksrc)
        for frag in cfg.get("kernel_fragments", []):
            log.run(f"scripts/kconfig/merge_config.sh -m .config {frag}", ksrc)
        target = "Image" if args.arch == "aarch64" else "bzImage"
        if log.run(f"make -j{args.jobs or 4} {target} modules", ksrc) != 0:
            raise CppuxError("E915","kernel build failed",8)
        log.run(f"make INSTALL_MOD_PATH={root} modules_install", ksrc)
        if cfg.get("kernel_dtb"):
            if log.run(f"make dtbs", ksrc) == 0:
                dtb = ksrc/"arch"/("arm64" if args.arch=="aarch64" else "arm")/"boot/dts"/cfg["kernel_dtb"]
                if dtb.exists():
                    (img/"dtb").mkdir(exist_ok=True); shutil.copy2(dtb, img/"dtb"/Path(cfg["kernel_dtb"]).name)
                else:
                    raise CppuxError("E913", f"device tree {cfg['kernel_dtb']} not produced", 8)
        r = subprocess.run(["make","-s","kernelrelease"], cwd=ksrc, capture_output=True, text=True)
        kver = r.stdout.strip() or "6.0.0"
        bz = ksrc/"arch/arm64/boot/Image" if args.arch=="aarch64" else ksrc/"arch/x86/boot/bzImage"
        shutil.copy2(bz, img/"vmlinuz")
        return kver
    kp = cfg.get("kernel_package","linux-image-amd64")
    log.run(f"apt-get download {kp}", img)
    debs = list(img.glob("linux-image*.deb"))
    if not debs:
        raise CppuxError("E913", f"kernel package '{kp}' unavailable; supply --kernel-source", 8)
    for d in debs: log.run(f"dpkg-deb -x {d} {root}", img)
    mods = sorted((root/"lib/modules").glob("*"))
    if not mods: raise CppuxError("E913","no kernel modules extracted",8)
    cands = list(root.glob("boot/vmlinuz*"))
    if not cands: raise CppuxError("E913","no vmlinuz in kernel package",8)
    shutil.copy2(cands[-1], img/"vmlinuz")
    return mods[-1].name


def _drivers(cfg,img,root,log,doc):
    want = cfg.get("drivers",["mesa","drm","input","firmware"])
    groups = {"mesa":["libgl1-mesa-dri","libegl-mesa0","libgbm1","mesa-vulkan-drivers"],
              "drm":["libdrm2"],"input":["libinput10","libxkbcommon0"],
              "firmware":["firmware-linux-free","firmware-misc-nonfree"],
              "wifi":["firmware-iwlwifi","wpasupplicant"],"audio":["libasound2","alsa-utils","alsa-ucm-conf"]}
    board = doc.get("board") or {}
    pkgs = []
    for g in want:
        if g == "board": pkgs += board.get("drivers", [])
        else: pkgs += groups.get(g, [])
    for p in dict.fromkeys(pkgs):
        log.run(f"apt-get download {p}", img)
    for d in img.glob("*.deb"): log.run(f"dpkg-deb -x {d} {root}", img)


def _shell(doc,cfg,root,name,bin_name):
    role = doc.get("target",{}).get("role","application")
    render = doc.get("target",{}).get("render","wayland")
    s = root/"usr/share/wayland-sessions"; s.mkdir(parents=True, exist_ok=True)
    (s/f"{name}.desktop").write_text(f"[Desktop Entry]\nName={name}\nExec=/usr/bin/{bin_name}\nType=Application\n")
    init = root/"etc/cppux/session.sh"
    if role=="shell" and render=="drm":
        body = f"#!/bin/sh\nexport XDG_RUNTIME_DIR=/run/user/0\nmkdir -p $XDG_RUNTIME_DIR\nexec /usr/bin/{bin_name}\n"
    else:
        comp = cfg.get("compositor","cage")
        body = (f"#!/bin/sh\nexport XDG_RUNTIME_DIR=/run/user/0\nmkdir -p $XDG_RUNTIME_DIR\n"
                f"exec {comp} -- /usr/bin/{bin_name}\n")
    init.write_text(body); init.chmod(0o755)


def _initramfs(cfg,args,img,root,kver,name,bin_name,mode,log):
    if deps.which("dracut", args):
        p = img/"initrd.img"
        if log.run(f"dracut --force --kver {kver} --add 'drm base' {p}", img) == 0 and p.exists():
            return p
    ir = img/"initramfs"
    for d in ("bin","proc","sys","dev","run","mnt","usr/bin","usr/share","etc/cppux","lib"):
        (ir/d).mkdir(parents=True, exist_ok=True)
    bb = deps.which("busybox", args)
    if bb: shutil.copy2(bb, ir/"bin/busybox")
    shutil.copy2(root/"usr/bin"/bin_name, ir/"usr/bin"/bin_name)
    shutil.copytree(root/f"usr/share/{name}", ir/f"usr/share/{name}", dirs_exist_ok=True)
    if (root/"lib/modules").exists():
        shutil.copytree(root/"lib/modules", ir/"lib/modules", dirs_exist_ok=True)
    tail = ("mount /dev/sr0 /mnt 2>/dev/null; switch_root /mnt /sbin/init"
            if mode=="installer" else f"exec /usr/bin/{bin_name}")
    (ir/"init").write_text(f"""#!/bin/sh
mount -t proc none /proc; mount -t sysfs none /sys; mount -t devtmpfs none /dev
export XDG_RUNTIME_DIR=/run/user/0; mkdir -p $XDG_RUNTIME_DIR
{tail}
exec /bin/sh
""")
    (ir/"init").chmod(0o755)
    p = img/"initrd.img"
    if log.run(f"sh -c 'cd {ir} && find . | cpio -o -H newc | gzip -9 > {p}'", img) != 0:
        raise CppuxError("E916","initramfs creation failed",8)
    return p


def _tailoring(cfg,args,root,name,mode,doc):
    i = cfg.get("install", {})
    auto = {"mode":mode, "hostname":i.get("hostname",name), "locale":i.get("locale","en_US.UTF-8"),
            "timezone":i.get("timezone","UTC"), "keyboard":i.get("keyboard","us"),
            "user":{"name":i.get("user","user"),"groups":["video","input","render","audio","wheel"]},
            "disk":{"target":i.get("disk","/dev/sda"),"filesystem":i.get("filesystem","ext4"),
                    "partitioning":i.get("partitioning","auto"),"encrypt":i.get("encrypt",False)},
            "bootloader":{"mode":args.boot_mode or cfg.get("boot","both"),
                          "esp_size_mb":i.get("esp_size_mb",512)},
            "board":(doc.get("board") or {}).get("id"),
            "dtb":cfg.get("kernel_dtb"),
            "packages":i.get("packages",[]),
            "post_install":i.get("post_install",[f"systemctl enable {name}.service"]),
            "confirm":i.get("confirm",True)}
    (root/"etc/cppux/install.json").write_text(json.dumps(auto, indent=2))
    s = root/"usr/bin/cppux-install"
    s.write_text(f"""#!/bin/sh
set -e
CFG=/etc/cppux/install.json
echo "CPPUX installer for {name}"
[ -d /sys/firmware/efi ] && FW=uefi || FW=legacy
echo "Firmware: $FW"
exec /usr/bin/cppux-installer-bin "$CFG" "$FW"
""")
    s.chmod(0o755)


def _bootloader(bl,boot,img,root,name,mode,log):
    (img/"boot").mkdir(parents=True, exist_ok=True)
    shutil.copy2(img/"vmlinuz", img/"boot/vmlinuz")
    shutil.copy2(img/"initrd.img", img/"boot/initrd.img")
    if (img/"dtb").exists(): shutil.copytree(img/"dtb", img/"boot/dtb", dirs_exist_ok=True)
    cmd = f"quiet splash cppux.session={name} cppux.mode={mode}"
    if bl == "grub":
        g = img/"boot/grub"; g.mkdir(parents=True, exist_ok=True)
        (g/"grub.cfg").write_text(f"""set timeout=5
set default=0
menuentry "{name} (live)" {{
  linux /boot/vmlinuz {cmd}
  initrd /boot/initrd.img
}}
menuentry "{name} (install)" {{
  linux /boot/vmlinuz {cmd} cppux.mode=installer
  initrd /boot/initrd.img
}}
""")
        (root/"boot/grub").mkdir(parents=True, exist_ok=True)
        shutil.copy2(g/"grub.cfg", root/"boot/grub/grub.cfg")
    elif bl == "systemd-boot":
        l = img/"loader/entries"; l.mkdir(parents=True, exist_ok=True)
        (img/"loader/loader.conf").write_text("timeout 5\ndefault cppux.conf\n")
        (l/"cppux.conf").write_text(f"title {name}\nlinux /boot/vmlinuz\ninitrd /boot/initrd.img\noptions {cmd}\n")
    else:
        (img/"limine.cfg").write_text(f"""TIMEOUT=5
:{name}
PROTOCOL=linux
KERNEL_PATH=boot:///boot/vmlinuz
KERNEL_CMDLINE={cmd}
MODULE_PATH=boot:///boot/initrd.img
""")


def _iso(img,root,boot,bl,name,args,log):
    iso = img/"iso"; (iso/"boot").mkdir(parents=True, exist_ok=True)
    shutil.copytree(img/"boot", iso/"boot", dirs_exist_ok=True)
    if (img/"loader").exists(): shutil.copytree(img/"loader", iso/"loader", dirs_exist_ok=True)
    if (img/"limine.cfg").exists(): shutil.copy2(img/"limine.cfg", iso/"limine.cfg")
    log.run(f"mksquashfs {root} {iso/'rootfs.squashfs'} -comp zstd -noappend", img)
    if boot in ("uefi","both"):
        efi = img/"efi.img"
        log.run(f"dd if=/dev/zero of={efi} bs=1M count=64", img)
        log.run(f"mkfs.vfat -F 32 {efi}", img)
        log.run(f"mmd -i {efi} ::/EFI ::/EFI/BOOT", img)
        bootx = "BOOTX64.EFI" if args.arch=="x86_64" else "BOOTAA64.EFI"
        if bl == "grub":
            fmt = "x86_64-efi" if args.arch=="x86_64" else "arm64-efi"
            log.run(f"grub-mkstandalone -O {fmt} -o {img/bootx} "
                    f"'boot/grub/grub.cfg={img/'boot/grub/grub.cfg'}'", img)
        else:
            src = Path("/usr/lib/systemd/boot/efi/systemd-bootx64.efi")
            if src.exists(): shutil.copy2(src, img/bootx)
        if (img/bootx).exists():
            log.run(f"mcopy -i {efi} {img/bootx} ::/EFI/BOOT/{bootx}", img)
        else:
            raise CppuxError("E917","no UEFI boot image produced (grub-mkstandalone or systemd-boot required)",8)
    if boot in ("legacy","both"):
        log.run(f"grub-mkimage -O i386-pc -o {img/'core.img'} -p /boot/grub "
                "biosdisk part_msdos iso9660 normal", img)
        if not (img/"core.img").exists():
            raise CppuxError("E918","grub-mkimage failed; legacy boot unavailable",8)
        cdboot = Path("/usr/lib/grub/i386-pc/cdboot.img")
        if not cdboot.exists(): raise CppuxError("E918", f"{cdboot} missing (grub-pc-bin)", 8)
        log.run(f"sh -c 'cat {cdboot} {img/'core.img'} > {iso/'boot/grub/bios.img'}'", img)
    p = img/f"{name}-{args.arch}.iso"
    parts = ["xorriso -as mkisofs", f"-o {p}", "-V CPPUX", "-J -R -joliet-long"]
    if boot in ("legacy","both"):
        parts.append("-b boot/grub/bios.img -no-emul-boot -boot-load-size 4 -boot-info-table")
    if boot == "both": parts.append("-eltorito-alt-boot")
    if boot in ("uefi","both"): parts.append("-e efi.img -no-emul-boot -isohybrid-gpt-basdat")
    parts.append(str(iso))
    if log.run(" ".join(parts), img) != 0:
        raise CppuxError("E919","xorriso failed",8)
    if boot=="both" and deps.which("isohybrid", args):
        log.run(f"isohybrid --uefi {p}", img)
    return p


def _usb(img,name,args,log):
    iso = img/f"{name}-{args.arch}.iso"
    if not args.usb_device:
        s = img/"write-usb.sh"
        s.write_text(f"""#!/bin/sh
# Write the hybrid image directly to USB (destructive).
set -e
[ -z "$1" ] && echo "usage: $0 /dev/sdX" && exit 1
dd if={iso} of="$1" bs=4M status=progress oflag=sync
""")
        s.chmod(0o755); log.info(f"USB writer emitted: {s}")
        return s
    if not iso.exists(): raise CppuxError("E91A","build the ISO before writing USB",8)
    if log.run(f"dd if={iso} of={args.usb_device} bs=4M status=progress oflag=sync", img) != 0:
        raise CppuxError("E91B","USB write failed",8)
    return Path(args.usb_device)
