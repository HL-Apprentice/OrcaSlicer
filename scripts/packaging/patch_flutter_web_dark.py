#!/usr/bin/env python3
"""Patch a known Snapmaker Connect flutter_web bundle for Home/Device dark mode.

The Connect pages ship as compiled Flutter CanvasKit output and force the light
theme. This script selects the bundle's built-in dark theme when the host adds
dark_mode=1, and it leaves camera frames, video, and model thumbnails unfiltered.
It also installs the optional persistent video feed hooks. Those hooks stay idle
unless the page URL has persistent_video=1. Unknown builds are refused.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

MARKER = ".orca-gateway-dark.json"
THEME_SCRIPT_NAME = "gateway_dark_mode.js"
PV_ON = "window.__orcaPersistentVideo===!0"
PV_MARKER = "__orcaPvWanted"
PERSISTENT_SCRIPT = """/* Persistent video feed switch. Reads persistent_video=0/1 from the page URL. No network requests. */
(() => {
  const page = location.pathname;
  const legacy = ["0", "2"].includes(new URLSearchParams(location.search).get("path"));
  const current = /^\\/web\\/flutter_web\\/(home|device_control)\\/?$/.test(page);
  if (!legacy && !current) return;
  window.__orcaPersistentVideo = new URLSearchParams(location.search).get("persistent_video") === "1";
})();
"""

# Compiled identifiers for the Device camera page. Each hook is checked for one match.
VIDEO_BUILDS = {
    "1.10.7": {
        "build": "20261207183104",
        "timer_cb": "bCd",
        "listener": "bDr",
        "stop_page": "CS",
        "page": "a4S",
        "tab_super": "b6",
        "user_stop": ("bDs", "bDt"),
        "stop_ui": "QJ",
        "play": "bDy",
        "err_set": "bC7",
        "retry_btn": "bCh",
    },
    "1.11.4": {
        "build": "20261222150925",
        "timer_cb": "bD_",
        "listener": "bEd",
        "stop_page": "CV",
        "page": "a58",
        "tab_super": "b9",
        "user_stop": ("bEe", "bEf"),
        "stop_ui": "QQ",
        "play": "bEk",
        "err_set": "bCU",
        "retry_btn": "bD3",
    },
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def color(ctor: str, blend: str, r: int, g: int, b: int) -> str:
    return f"new A.{ctor}(1,{r}/255,{g}/255,{b}/255,B.{blend})"


def replace_once(text: str, old: str, new: str, label: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"{label}: expected 1 match, found {count}")
    return text.replace(old, new, 1)


def replace_in_scope(text: str, scope: str, old: str, new: str, count: int, label: str) -> str:
    start = text.find(f"A.{scope}.prototype={{")
    if start < 0:
        raise RuntimeError(f"{label}: scope {scope} missing")
    end = text.find("\nA.", start + 1)
    if end < 0:
        end = len(text)
    part = text[start:end]
    found = part.count(old)
    if found != count:
        raise RuntimeError(f"{label}: expected {count} matches in {scope}, found {found}")
    return text[:start] + part.replace(old, new) + text[end:]


BUILDS = {
    "1.10.7": {
        "build": "20261207183104",
        "main": "4496ea0e61bbabe6422aaa9565c45d59c3ce91371b41b4318ca5213c8d0bee28",
        "index": "77b4d37d2fe3862a6633039e5c74aadd86dd14cd1e533e3e5c4fc94dfe2cb3b6",
        "bootstrap": "dfacffc862a731af300c366d877aba2f9703f0eebbfa190ff8704b0bb0b9f9ad",
        "light": "bwm",
        "dark": "bwn",
        "ctor": "G",
        "blend": "h",
        "background": "B.vA=new A.G(1,0.13725490196078433,0.1568627450980392,0.17647058823529413,B.h)",
        "scheme_prefix": "B.apK=new A.tO(",
        "scheme_map": {"B.mc": (239, 239, 240), "B.me": (190, 190, 198), "B.Ev": (174, 174, 184)},
        "icon_ctor": 'new A.f0("assets/svgs/{name}.svg",20,20,B.B,null,',
        "svg_helper": 'by(a,b,c,d,e,f,g,h,i,j,k){',
        "svg_return": "return new A.f0",
        "image_helper": "m8(a,b,c,d,e,f,g,h,i,j,k){var s=null",
        "placeholder_assign": "e=",
        "blend_from": "this.aC=new A.j2(s,B.dd,null,B.dE)",
        "blend_to": "this.aC=new A.j2(s,window.__orcaDarkActive&&s.__snorcaPlaceholder?B.a7l:B.dd,null,B.dE)",
        "button": "A.c_u(8,r.ax.c,40,B.ao6",
        "panel_hook": "s=i?B.n:B.vF",
        "scopes": {
            "SC": ("A.p(a).ax.c", 2),
            "LS": ("A.p(a).ok.Q", 1),
            "a5v": ("A.p(a).ax.b", 3),
            "arZ_text": ("B.dX", 1),
            "arZ_fill": ("new A.ar(s.x,", 1),
            "boz": ("p=p?B.n:B.v", 1),
        },
        "popup": "new A.ar(B.p_,",
    },
    "1.11.4": {
        "build": "20261222150925",
        "main": "a7bc5c5aea1aca7ae4f9ed410ec65e9e7d47f080c53c7b344d6492daeb66d2dc",
        "index": "77b4d37d2fe3862a6633039e5c74aadd86dd14cd1e533e3e5c4fc94dfe2cb3b6",
        "bootstrap": "dfacffc862a731af300c366d877aba2f9703f0eebbfa190ff8704b0bb0b9f9ad",
        "light": "bxC",
        "dark": "bxD",
        "ctor": "G",
        "blend": "i",
        "background": "B.vL=new A.G(1,0.13725490196078433,0.1568627450980392,0.17647058823529413,B.i)",
        "scheme_prefix": "B.aqy=new A.tZ(",
        "scheme_map": {"B.me": (239, 239, 240), "B.mg": (190, 190, 198), "B.EQ": (174, 174, 184)},
        "icon_ctor": 'new A.eV("assets/svgs/{name}.svg",20,20,B.C,null,',
        "svg_helper": "bz(a,b,c,d,e,f,g,h,i,j,k){",
        "svg_return": "return new A.eV",
        "image_helper": "mc(a,b,c,d,e,f,g,h,i,j,k){var s=null",
        "placeholder_assign": "e=",
        "blend_from": "this.aD=new A.it(s,B.cR,null,B.d1)",
        "blend_to": None,  # dark blend constant is not verified for 1.11.4
        "button": "A.c10(8,r.ax.c,40,B.aoU",
        "panel_hook": "s=i?B.n:B.vQ",
        "scopes": {},
        "popup": None,
    },
}


def patch_main(main: str, spec: dict) -> str:
    panel = color(spec["ctor"], spec["blend"], 62, 62, 69)
    surface = color(spec["ctor"], spec["blend"], 45, 45, 49)
    icon = color(spec["ctor"], spec["blend"], 220, 220, 224)
    dark = lambda normal, value: f"(window.__orcaDarkActive?{value}:{normal})"

    main = replace_once(
        main,
        f"o,n,B.{spec['light']},m,l,k.d",
        f"o,n,{dark('B.' + spec['light'], 'B.' + spec['dark'])},m,l,k.d",
        "theme mode",
    )
    main = replace_once(
        main,
        spec["background"],
        spec["background"].split("=", 1)[0] + "=" + dark(spec["background"].split("=", 1)[1], surface),
        "background",
    )

    start = main.find(spec["scheme_prefix"])
    if start < 0:
        raise RuntimeError("color scheme missing")
    end = main.find(")", start)
    scheme = main[start : end + 1]
    patched_scheme = scheme
    for key, rgb in spec["scheme_map"].items():
        patched_scheme = patched_scheme.replace(key, dark(key, color(spec["ctor"], spec["blend"], *rgb)))
    if patched_scheme == scheme:
        raise RuntimeError("color scheme tokens missing")
    main = replace_once(main, scheme, patched_scheme, "color scheme")

    if spec.get("scopes"):
        main = replace_in_scope(main, "SC", "A.p(a).ax.c", dark("A.p(a).ax.c", panel), 2, "device chrome")
        main = replace_once(main, spec["popup"], "new A.ar(" + dark("B.p_", panel) + ",", "printer popup")
        main = replace_in_scope(main, "LS", "A.p(a).ok.Q", dark("A.p(a).ok.Q", f"A.p(a).ok.Q.ea({color(spec['ctor'], spec['blend'], 190, 190, 198)},12,B.C)"), 1, "home label")
        main = replace_in_scope(main, "a5v", "A.p(a).ax.b", dark("A.p(a).ax.b", color(spec["ctor"], spec["blend"], 128, 191, 255)), 3, "home accent")
        main = replace_in_scope(main, "arZ", "B.dX", dark("B.dX", color(spec["ctor"], spec["blend"], 239, 239, 240)), 1, "header text")
        main = replace_in_scope(main, "arZ", "new A.ar(s.x,", "new A.ar(" + dark("s.x", color(spec["ctor"], spec["blend"], 54, 54, 60)) + ",", 1, "header fill")
        main = replace_in_scope(main, "boz", "p=p?B.n:B.v", "p=p?" + dark("B.n", panel) + ":B.v", 1, "device header")

    main = replace_once(main, spec["button"], spec["button"].replace("r.ax.c", dark("r.ax.c", panel), 1), "toolbar button")
    main = replace_once(
        main,
        spec["panel_hook"],
        "s=" + dark(spec["panel_hook"][2:], f"i?{panel}:{surface}"),
        "control panel",
    )

    for name in ("myDevice", "recentDocuments", "modelStation"):
        old = spec["icon_ctor"].format(name=name)
        main = replace_once(main, old, old.replace(",null,", "," + dark("null", icon) + ",", 1), f"icon {name}")

    svg = spec["svg_helper"]
    main = replace_once(
        main,
        svg + spec["svg_return"],
        svg
        + 'if(window.__orcaDarkActive&&["deviceControl","liveCamera","videoCall","exclamationMark","iconFile"].some(n=>a==="assets/svgs/device/"+n+".svg"))c='
        + icon
        + ";"
        + spec["svg_return"],
        "device icons",
    )

    image = spec["image_helper"]
    main = replace_once(
        main,
        image,
        image
        + ';if(window.__orcaDarkActive&&["assets/images/defaultEmpty.png","assets/images/controlDefault.png","assets/images/deviceNotConnected.webp","assets/images/printtaskDefault.png"].includes(a)){e='
        + color(spec["ctor"], spec["blend"], 210, 210, 206)
        + ";e.__snorcaPlaceholder=true}",
        "placeholder tint",
    )
    if spec.get("blend_from") and spec.get("blend_to"):
        main = replace_once(main, spec["blend_from"], spec["blend_to"], "placeholder blend")
    return main


def identify(web_dir: Path) -> tuple[str, dict]:
    version = json.loads((web_dir / "version.json").read_text(encoding="utf-8"))
    spec = BUILDS.get(str(version.get("version")))
    if spec is None or str(version.get("build_number")) != spec["build"]:
        raise RuntimeError(f"unsupported Connect web build {version}")
    return str(version["version"]), spec


def replace_in_prototype(text: str, scope: str, old: str, new: str, label: str) -> str:
    start_token = f"A.{scope}.prototype={{"
    if text.count(start_token) != 1:
        raise RuntimeError(f"{label}: scope missing")
    start = text.find(start_token)
    end = len(text)
    pos = text.find("\nA.", start + 1)
    while pos != -1:
        name_end = pos + 3
        while name_end < len(text) and (text[name_end].isalnum() or text[name_end] in "_$"):
            name_end += 1
        if text.startswith(".prototype={", name_end):
            end = pos
            break
        pos = text.find("\nA.", pos + 1)
    part = text[start:end]
    if part.count(old) != 1:
        raise RuntimeError(f"{label}: hook changed")
    return text[:start] + part.replace(old, new, 1) + text[end:]


def patch_main_persistent_video(main: str, spec: dict) -> str:
    if PV_MARKER in main:
        return main
    on = PV_ON
    main = replace_in_prototype(main, spec["timer_cb"], "if(q.c){", "if(q.c||" + on + "){", "camera countdown")

    listener_old = (
        f"A.{spec['listener']}.prototype={{\n$2(a,b){{var s\nif(a===!0&&!b){{s=this.a\n"
        f"s.w=!1\ns.{spec['stop_page']}(!1)}}}},"
    )
    listener_new = (
        f"A.{spec['listener']}.prototype={{\n$2(a,b){{var s\nif(a===!0&&!b){{s=this.a\nif({on}"
        f"&&s.w===!0)s.__orcaPvWanted=!0\ns.w=!1\ns.{spec['stop_page']}(!1)}}\nelse if(a!==!0&&b===!0){{s=this.a\nif({on}"
        f"&&s.__orcaPvWanted===!0&&s.w!==!0&&s.y!==!0&&s.a.e===!0){{s.__orcaPvWanted=!1\nnew A.{spec['play']}(s).$0()}}}}}},"
    )
    main = replace_once(main, listener_old, listener_new, "printer online listener")

    tab_old = f"aU(a){{var s=this\ns.{spec['tab_super']}(a)\nif(a.e&&!s.a.e&&s.w){{"
    tab_new = (
        f"aU(a){{var s=this\ns.{spec['tab_super']}(a)\nif(a.e&&!s.a.e&&s.w){{if({on})s.__orcaPvWanted=!0}}\n"
        f"if(!a.e&&s.a.e&&{on}&&s.__orcaPvWanted===!0&&s.w!==!0&&s.y!==!0){{s.__orcaPvWanted=!1\nnew A.{spec['play']}(s).$0()}}\n"
        f"if(a.e&&!s.a.e&&s.w){{"
    )
    main = replace_in_prototype(main, spec["page"], tab_old, tab_new, "device tab switch")

    for callback in spec["user_stop"]:
        old_cb = f"A.{callback}.prototype={{\n$0(){{this.a.{spec['stop_ui']}()}},"
        new_cb = f"A.{callback}.prototype={{\n$0(){{this.a.__orcaPvWanted=!1\nthis.a.{spec['stop_ui']}()}},"
        main = replace_once(main, old_cb, new_cb, "camera stop control")

    err_old = f"A.{spec['err_set']}.prototype={{\n$0(){{this.a.p2=!0}},"
    err_new = (
        f"A.{spec['err_set']}.prototype={{\n$0(){{var p=this.a\np.p2=!0\nif({on}"
        "&&p.__orcaPvRetryTimer==null){p.__orcaPvRetryTimer=setTimeout(function f(){p.__orcaPvRetryTimer=null\n"
        f"if(p.c==null||p.p2!==!0||!({on}))return\nnew A.{spec['retry_btn']}(p).$0()\n"
        "p.__orcaPvRetryTimer=setTimeout(f,10000)},10000)}},"
    )
    main = replace_once(main, err_old, err_new, "frame error retry")
    return main


def restamp(html: str, bootstrap: str, stamp: str) -> tuple[str, str]:
    cache = f"main.dart.js?orcaPatch={stamp}"
    html = re.sub(r'"main\.dart\.js(\?orca[A-Za-z]+=[0-9a-f]+)?"', f'"{cache}"', html)
    html = re.sub(r'href="main\.dart\.js(\?orca[A-Za-z]+=[0-9a-f]+)?"', f'href="{cache}"', html)
    bootstrap = re.sub(
        r'"mainJsPath":"main\.dart\.js(\?orca[A-Za-z]+=[0-9a-f]+)?"',
        f'"mainJsPath":"{cache}"',
        bootstrap,
    )
    if cache not in bootstrap:
        raise RuntimeError("bootstrap hook changed")
    return html, bootstrap


def patch_directory(web_dir: Path, theme_path: Path) -> str:
    version, spec = identify(web_dir)
    video_spec = VIDEO_BUILDS.get(version)
    if video_spec is None or video_spec["build"] != spec["build"]:
        raise RuntimeError(f"unsupported Connect web build {version}")

    files = {
        "main.dart.js": web_dir / "main.dart.js",
        "index.html": web_dir / "index.html",
        "flutter_bootstrap.js": web_dir / "flutter_bootstrap.js",
    }
    main = files["main.dart.js"].read_text(encoding="utf-8")
    html = files["index.html"].read_text(encoding="utf-8")
    bootstrap = files["flutter_bootstrap.js"].read_text(encoding="utf-8")
    dark_done = (web_dir / MARKER).is_file() and "__orcaDarkActive" in main and "Orca gateway dark mode" in html
    video_done = PV_MARKER in main and "Orca persistent video feed" in html
    if dark_done and video_done:
        return "already patched"

    if not dark_done:
        hashes = {name: sha256_file(path) for name, path in files.items()}
        if hashes["main.dart.js"] != spec["main"] or hashes["index.html"] != spec["index"] or hashes["flutter_bootstrap.js"] != spec["bootstrap"]:
            raise RuntimeError("Connect web files do not match the known original hashes")

    theme = theme_path.read_text(encoding="utf-8")
    if "invert(" in theme or "fetch(" in theme or "XMLHttpRequest" in theme:
        raise RuntimeError("theme script failed the local safety check")
    if "fetch(" in PERSISTENT_SCRIPT or "XMLHttpRequest" in PERSISTENT_SCRIPT:
        raise RuntimeError("persistent video script failed the local safety check")

    if not dark_done:
        main = patch_main(main, spec)
        if html.count("</head>") != 1:
            raise RuntimeError("index.html head hook changed")
        html = html.replace("</head>", "<!-- Orca gateway dark mode -->\n<script>\n" + theme + "\n</script>\n</head>", 1)
    if not video_done:
        main = patch_main_persistent_video(main, video_spec)
        if html.count("</head>") != 1:
            raise RuntimeError("index.html head hook changed")
        html = html.replace(
            "</head>",
            "<!-- Orca persistent video feed -->\n<script>\n" + PERSISTENT_SCRIPT + "\n</script>\n</head>",
            1,
        )

    stamp = sha256_bytes((theme + PERSISTENT_SCRIPT + main).encode("utf-8"))[:12]
    html, bootstrap = restamp(html, bootstrap, stamp)
    files["main.dart.js"].write_text(main, encoding="utf-8")
    files["index.html"].write_text(html, encoding="utf-8")
    files["flutter_bootstrap.js"].write_text(bootstrap, encoding="utf-8")
    (web_dir / MARKER).write_text(
        json.dumps({"version": version, "build": spec["build"], "stamp": stamp, "persistent_video": True}),
        encoding="utf-8",
    )
    return f"patched Connect {version}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--web-dir", required=True, type=Path)
    parser.add_argument("--theme", type=Path, default=Path("resources/web/gateway_dark_mode.js"))
    args = parser.parse_args()
    try:
        print(patch_directory(args.web_dir, args.theme))
    except Exception as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
