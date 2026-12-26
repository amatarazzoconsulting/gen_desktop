"""Delivery packages. Required tools are gated; missing is fatal unless --download."""
from __future__ import annotations
import json, re, shutil, tarfile, zipfile
from pathlib import Path
from .errors import CppuxError
from .codegen import cpp_identifier
from . import deps

FORMATS = ["cxpkg","tar","zip","deb","rpm","appimage","flatpak","snap",
           "nsis","msi","macapp","dmg","pkg","oci"]
TOOLS = {"deb":["dpkg-deb"],"rpm":["rpmbuild"],"appimage":["appimagetool"],
         "flatpak":["flatpak-builder"],"snap":["snapcraft"],"nsis":["makensis"],
         "msi":["wix"],"dmg":["hdiutil"],"pkg":["pkgbuild"],"oci":["podman"]}
ARCH_MAP = {"x86_64":"amd64","i686":"i386","aarch64":"arm64","armv7":"armhf",
            "riscv64":"riscv64","ppc64le":"ppc64el","s390x":"s390x"}


def _binary(doc) -> str:
    """The executable name emitted by the compiler (identifier-safe)."""
    return cpp_identifier(doc["metadata"]["name"])


def make(fmt, out: Path, doc, args, log):
    if fmt not in FORMATS: raise CppuxError("E901", f"unknown package format '{fmt}'", 8)
    deps.require(TOOLS.get(fmt, []), args, log, f"{fmt} packaging")
    name = doc["metadata"]["name"]; ver = doc["metadata"].get("version","1.0.0")
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", name) or ".." in name:
        raise CppuxError("E020", "metadata.name is not a safe component name", 1)
    exe = out/"bin"/_binary(doc)
    if not exe.is_file():
        raise CppuxError("E900", f"missing executable '{exe}'; run build first", 8)
    pkg = out/"package"; pkg.mkdir(parents=True, exist_ok=True)
    return globals()["_"+fmt](name, ver, out, pkg, out/"bin", out/"resources", doc, args, log)


def _tool(n, args): return deps.which(n, args) or n


def _cxpkg(name,ver,out,pkg,b,r,doc,args,log):
    p = pkg/f"{name}-{ver}.cxpkg"
    with zipfile.ZipFile(p,"w",zipfile.ZIP_DEFLATED) as z:
        for base,arc in ((b,"bin"),(r,"resources")):
            for f in base.rglob("*"):
                if f.is_file(): z.write(f, f"{arc}/{f.relative_to(base)}")
        z.writestr("cxmanifest.json", json.dumps(
            {"name":name,"version":ver,"kind":doc["kind"],"abi":1,
             "board":(doc.get("board") or {}).get("id")}, indent=2))
    return p


def _tar(name,ver,out,pkg,b,r,doc,args,log):
    p = pkg/f"{name}-{ver}-{args.arch}.tar.gz"
    with tarfile.open(p,"w:gz") as t:
        t.add(b, arcname=f"{name}/bin"); t.add(r, arcname=f"{name}/resources")
        if (out/"deploy").exists(): t.add(out/"deploy", arcname=f"{name}/deploy")
    return p


def _zip(name,ver,out,pkg,b,r,doc,args,log):
    p = pkg/f"{name}-{ver}-{args.arch}.zip"
    with zipfile.ZipFile(p,"w",zipfile.ZIP_DEFLATED) as z:
        for base,arc in ((b,"bin"),(r,"resources")):
            for f in base.rglob("*"):
                if f.is_file(): z.write(f, f"{name}/{arc}/{f.relative_to(base)}")
    return p


def _deb(name,ver,out,pkg,b,r,doc,args,log):
    arch = ARCH_MAP[args.arch]
    root = pkg/f"{name}_{ver}_{arch}"; ctl = root/"DEBIAN"; ctl.mkdir(parents=True, exist_ok=True)
    (ctl/"control").write_text(f"""Package: {name}
Version: {ver}
Architecture: {arch}
Maintainer: {args.maintainer or 'unknown <unknown@example.com>'}
Depends: libfreetype6, libfontconfig1
Description: {doc['metadata'].get('description', name)}
 Built with gen-desktop 1.0.
""")
    (root/"usr/bin").mkdir(parents=True, exist_ok=True)
    (root/f"usr/share/{name}").mkdir(parents=True, exist_ok=True)
    bin_name = _binary(doc)
    shutil.copy2(b/bin_name, root/"usr/bin"/bin_name)
    shutil.copytree(r, root/f"usr/share/{name}", dirs_exist_ok=True)
    if (out/"deploy"/f"{name}.service").exists():
        (root/"lib/systemd/system").mkdir(parents=True, exist_ok=True)
        shutil.copy2(out/"deploy"/f"{name}.service", root/"lib/systemd/system")
    p = pkg/f"{name}_{ver}_{arch}.deb"
    if log.run(f"{_tool('dpkg-deb',args)} --build {root} {p}", pkg) != 0:
        raise CppuxError("E902","dpkg-deb failed",8)
    return p


def _rpm(name,ver,out,pkg,b,r,doc,args,log):
    spec = pkg/f"{name}.spec"
    spec.write_text(f"""Name: {name}
Version: {ver}
Release: 1
Summary: {doc['metadata'].get('description', name)}
License: MIT
%description
{doc['metadata'].get('description', name)}
%install
mkdir -p %{{buildroot}}/usr/bin %{{buildroot}}/usr/share/{name}
cp {b/_binary(doc)} %{{buildroot}}/usr/bin/
cp -r {r}/* %{{buildroot}}/usr/share/{name}/
%files
/usr/bin/{_binary(doc)}
/usr/share/{name}
""")
    if log.run(f"{_tool('rpmbuild',args)} -bb {spec}", pkg) != 0:
        raise CppuxError("E903","rpmbuild failed",8)
    return spec


def _appimage(name,ver,out,pkg,b,r,doc,args,log):
    ad = pkg/"AppDir"; (ad/"usr/bin").mkdir(parents=True, exist_ok=True)
    (ad/"usr/share"/name).mkdir(parents=True, exist_ok=True)
    bin_name = _binary(doc)
    shutil.copy2(b/bin_name, ad/"usr/bin"/bin_name)
    shutil.copytree(r, ad/"usr/share"/name, dirs_exist_ok=True)
    (ad/f"{name}.desktop").write_text(
        f"[Desktop Entry]\nType=Application\nName={name}\nExec={_binary(doc)}\nIcon={name}\nCategories=Utility;\n")
    (ad/"AppRun").write_text(f'#!/bin/sh\nHERE=$(dirname "$(readlink -f "$0")")\nexec "$HERE/usr/bin/{_binary(doc)}" "$@"\n')
    (ad/"AppRun").chmod(0o755)
    p = pkg/f"{name}-{ver}-{args.arch}.AppImage"
    if log.run(f"{_tool('appimagetool',args)} {ad} {p}", pkg) != 0:
        raise CppuxError("E904","appimagetool failed",8)
    return p


def _flatpak(name,ver,out,pkg,b,r,doc,args,log):
    appid = doc.get("package",{}).get("app_id", f"org.cppux.{name}")
    mf = pkg/f"{appid}.json"
    mf.write_text(json.dumps({
        "app-id":appid,"runtime":"org.freedesktop.Platform","runtime-version":"23.08",
        "sdk":"org.freedesktop.Sdk","command":name,
        "finish-args":["--share=ipc","--socket=wayland","--socket=fallback-x11","--device=dri"],
        "modules":[{"name":name,"buildsystem":"simple",
                    "build-commands":[f"install -D {name} /app/bin/{name}",
                                      f"cp -r resources /app/share/{name}"],
                    "sources":[{"type":"file","path":str(b/_binary(doc))},
                               {"type":"dir","path":str(r),"dest":"resources"}]}]}, indent=2))
    if log.run(f"{_tool('flatpak-builder',args)} --force-clean build-flatpak {mf}", pkg) != 0:
        raise CppuxError("E905","flatpak-builder failed",8)
    return mf


def _snap(name,ver,out,pkg,b,r,doc,args,log):
    d = pkg/"snap"; d.mkdir(exist_ok=True)
    (d/"snapcraft.yaml").write_text(f"""name: {name}
version: '{ver}'
summary: {doc['metadata'].get('description', name)}
description: {doc['metadata'].get('description', name)}
confinement: strict
base: core22
apps:
  {name}:
    command: bin/{name}
    plugs: [wayland, x11, opengl, network]
parts:
  {name}:
    plugin: dump
    source: {out}
    organize:
      bin/{name}: bin/{name}
      resources: share/{name}
""")
    if log.run(_tool("snapcraft",args), pkg) != 0:
        raise CppuxError("E906","snapcraft failed",8)
    return d/"snapcraft.yaml"


def _nsis(name,ver,out,pkg,b,r,doc,args,log):
    nsi = pkg/f"{name}.nsi"
    nsi.write_text(f"""!include "MUI2.nsh"
Name "{name}"
OutFile "{name}-{ver}-setup.exe"
InstallDir "$PROGRAMFILES64\\{name}"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Section
  SetOutPath "$INSTDIR"
  File /r "{b}\\*"
  File /r "{r}\\*"
  CreateShortcut "$SMPROGRAMS\\{name}.lnk" "$INSTDIR\\{name}.exe"
  WriteUninstaller "$INSTDIR\\uninstall.exe"
SectionEnd
""")
    if log.run(f"{_tool('makensis',args)} {nsi}", pkg) != 0:
        raise CppuxError("E907","makensis failed",8)
    return nsi


def _msi(name,ver,out,pkg,b,r,doc,args,log):
    wxs = pkg/f"{name}.wxs"
    wxs.write_text(f"""<?xml version="1.0"?>
<Wix xmlns="http://schemas.microsoft.com/wix/2006/wi">
 <Product Id="*" Name="{name}" Version="{ver}" Manufacturer="cppux" Language="1033">
  <Package InstallerVersion="500" Compressed="yes"/>
  <Directory Id="TARGETDIR" Name="SourceDir">
   <Directory Id="ProgramFiles64Folder"><Directory Id="INSTALLDIR" Name="{name}"/></Directory>
  </Directory>
  <Feature Id="Main" Level="1"><ComponentGroupRef Id="Files"/></Feature>
 </Product>
</Wix>
""")
    if log.run(f"{_tool('wix',args)} build {wxs} -o {pkg/(name+'-'+ver+'.msi')}", pkg) != 0:
        raise CppuxError("E908","wix failed",8)
    return wxs


def _macapp(name,ver,out,pkg,b,r,doc,args,log):
    app = pkg/f"{name}.app"; mac = app/"Contents/MacOS"; rs = app/"Contents/Resources"
    mac.mkdir(parents=True, exist_ok=True); rs.mkdir(parents=True, exist_ok=True)
    bin_name = _binary(doc)
    shutil.copy2(b/bin_name, mac/bin_name); shutil.copytree(r, rs, dirs_exist_ok=True)
    (app/"Contents/Info.plist").write_text(f"""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>{name}</string>
<key>CFBundleIdentifier</key><string>org.cppux.{name}</string>
<key>CFBundleVersion</key><string>{ver}</string>
<key>CFBundleExecutable</key><string>{_binary(doc)}</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
""")
    return app


def _dmg(name,ver,out,pkg,b,r,doc,args,log):
    app = _macapp(name,ver,out,pkg,b,r,doc,args,log)
    p = pkg/f"{name}-{ver}.dmg"
    if log.run(f"hdiutil create -volname {name} -srcfolder {app} -ov -format UDZO {p}", pkg) != 0:
        raise CppuxError("E909","hdiutil failed",8)
    return p


def _pkg(name,ver,out,pkg,b,r,doc,args,log):
    app = _macapp(name,ver,out,pkg,b,r,doc,args,log)
    p = pkg/f"{name}-{ver}.pkg"
    if log.run(f"pkgbuild --root {app} --identifier org.cppux.{name} --version {ver} "
               f"--install-location /Applications/{name}.app {p}", pkg) != 0:
        raise CppuxError("E90A","pkgbuild failed",8)
    return p


def _oci(name,ver,out,pkg,b,r,doc,args,log):
    df = pkg/"Dockerfile"
    df.write_text(f"""FROM debian:stable-slim
RUN apt-get update && apt-get install -y libfreetype6 libfontconfig1 && rm -rf /var/lib/apt/lists/*
COPY bin/{name} /usr/local/bin/{name}
COPY resources /usr/share/{name}
ENTRYPOINT ["/usr/local/bin/{name}"]
""")
    if log.run(f"{_tool('podman',args)} build -t {name}:{ver} -f {df} {out}", pkg) != 0:
        raise CppuxError("E90B","podman build failed",8)
    return df
