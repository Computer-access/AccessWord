"""Makes the Microsoft Store package from the four programs in build: build/AccessibleOffice-<version>.msix.

    python store/make_msix.py

The Store signs the package itself, so no certificate is needed. The identity comes from Partner Center (the
app's "Product identity" page): from environment variables, or else from store/identity.txt.
    MSIX_IDENTITY_NAME           Package/Identity/Name
    MSIX_PUBLISHER               Package/Identity/Publisher (CN=...)
    MSIX_PUBLISHER_DISPLAY_NAME  Package/Properties/PublisherDisplayName
    MSIX_DISPLAY_NAME            the reserved name of the app, when it is not Accessible Office
Without the first three a test package is made (its name ends in -test.msix), which the Store refuses.

Only Python and the Windows SDK (makeappx.exe, makepri.exe; both are on GitHub's Windows computers) are needed.
"""
import glob
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib
from xml.etree import ElementTree
from xml.sax.saxutils import escape

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import make_icon  # noqa: E402  the icon of the program, drawn in any size

TEST_IDENTITY = ("ComputerAccess.AccessibleOffice.Test", "CN=AccessibleOfficeTest", "Computer Access group")
# id in the package, the word after the name, program, icon, groups of store/filetypes.txt, words about it. Doc has the
# id of the one program that version 3.0.0 was.
APPS = [("App", "Doc", "AccessibleDoc.exe", "app", ["word"], "Word documents for screen reader users"),
        ("Sheet", "Sheet", "AccessibleSheet.exe", "sheet", ["sheet"], "Excel workbooks for screen reader users"),
        ("Slide", "Slide", "AccessibleSlide.exe", "slide", ["slides"], "PowerPoint presentations for screen reader users"),
        ("PDF", "PDF", "AccessiblePDF.exe", "pdf", ["pdf"], "PDF files as text for screen reader users")]
FILES = [(f"build/{a[2]}", a[2]) for a in APPS] + [("build/nvdaControllerClient64.dll", "nvdaControllerClient64.dll"),
         ("Instruction.txt", "Instruction.txt"), ("LICENSE", "LICENSE.txt")]


def version():
    """2.5.0 in src/resource.h -> 2.5.0.0 (the Store wants four numbers, the last one 0)."""
    with open(os.path.join(ROOT, "src", "resource.h"), encoding="utf-8") as f:
        v = re.search(r'APP_VERSION_STR\s+"(\d+(?:\.\d+)*)"', f.read()).group(1)
    parts = v.split(".")
    if len(parts) > 3:
        raise SystemExit(f"The Store keeps the fourth number of a version for itself, but src/resource.h says {v}.")
    return ".".join(parts + ["0"] * (4 - len(parts)))


def setting(key):
    if os.environ.get(key, "").strip():
        return os.environ[key].strip()
    with open(os.path.join(ROOT, "store", "identity.txt"), encoding="utf-8-sig") as f:
        for line in f:
            if line.startswith(key + "="):
                return line.split("=", 1)[1].strip()
    return ""


def identity():
    v = [setting(k) for k in ("MSIX_IDENTITY_NAME", "MSIX_PUBLISHER", "MSIX_PUBLISHER_DISPLAY_NAME")]
    if any(v) and not all(v):
        raise SystemExit("Only some of MSIX_IDENTITY_NAME, MSIX_PUBLISHER and MSIX_PUBLISHER_DISPLAY_NAME are set: set all three.")
    return (tuple(v), False) if all(v) else (TEST_IDENTITY, True)


def display_name():
    return setting("MSIX_DISPLAY_NAME") or "Accessible Office"


def file_types():
    """[(group, words, [endings])] of store/filetypes.txt."""
    out = []
    with open(os.path.join(ROOT, "store", "filetypes.txt"), encoding="utf-8") as f:
        for line in f:
            if line.strip() and not line.startswith("#"):
                group, words, ends = (p.strip() for p in line.split("|"))
                out.append((group, words, ends.lower().split()))
    return out


def manifest():
    (name, publisher, shown), _ = identity()
    groups = {}
    for group, words, ends in file_types():
        icon = next(a[3] for a in APPS if group in a[4])
        types = "".join(f"\n              <uap:FileType>{escape(e)}</uap:FileType>" for e in ends)
        groups[group] = (f"""        <uap:Extension Category="windows.fileTypeAssociation">
          <uap:FileTypeAssociation Name="accessibleoffice.{group}">
            <uap:DisplayName>{escape(words)}</uap:DisplayName>
            <uap:Logo>Assets\\{icon}\\Square44x44Logo.png</uap:Logo>
            <uap:SupportedFileTypes>{types}
            </uap:SupportedFileTypes>
          </uap:FileTypeAssociation>
        </uap:Extension>""")
    apps = []
    for ident, word, exe, icon, kinds, about in APPS:
        extensions = "\n".join(groups[g] for g in kinds)
        apps.append(f"""    <Application Id="{ident}" Executable="{exe}" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName="{escape(display_name(), {'"': "&quot;"})} {word}" Description="{about}"
        BackgroundColor="transparent" Square150x150Logo="Assets\\{icon}\\Square150x150Logo.png" Square44x44Logo="Assets\\{icon}\\Square44x44Logo.png">
        <uap:DefaultTile Wide310x150Logo="Assets\\{icon}\\Wide310x150Logo.png" />
      </uap:VisualElements>
      <Extensions>
{extensions}
      </Extensions>
    </Application>""")
    with open(os.path.join(ROOT, "store", "AppxManifest.xml.in"), encoding="utf-8") as f:
        text = f.read()
    text = re.sub(r"<!--.*?-->\s*", "", text, count=1, flags=re.S)
    quote = {'"': "&quot;"}
    for key, value in (("{IDENTITY_NAME}", escape(name, quote)), ("{PUBLISHER}", escape(publisher, quote)),
                       ("{PUBLISHER_DISPLAY_NAME}", escape(shown, quote)), ("{DISPLAY_NAME}", escape(display_name(), quote)),
                       ("{VERSION}", version()), ("{APPLICATIONS}", "\n".join(apps))):
        text = text.replace(key, value)
    ElementTree.fromstring(text.encode("utf-8"))  # well formed, or stop here
    if re.search(r"\{[A-Z_]+\}", text):
        raise SystemExit("A place of AppxManifest.xml.in was not filled in.")
    return text


def png(path, side, width=None, share=1.0):
    """The icon as a PNG; with a width, in the middle of a wider picture; share: how much of the height it takes."""
    n = max(1, round(side * share))
    icon = make_icon.render(n)
    width = width or side
    left, top = (width - n) // 2, (side - n) // 2
    raw = bytearray()
    for y in range(side):
        raw.append(0)
        row = bytearray(4 * width)
        if top <= y < top + n:
            line = bytearray()
            for r, g, b, a in icon[y - top]:
                line += bytes(int(v + 0.5) for v in (r, g, b, a))
            row[4 * left:4 * (left + n)] = line
        raw += row

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, side, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def assets(folder):
    os.makedirs(folder)
    for scale in (100, 200):
        png(os.path.join(folder, f"StoreLogo.scale-{scale}.png"), 50 * scale // 100)
    for app in APPS:
        make_icon.KIND = app[3]
        app_assets(os.path.join(folder, app[3]))
    make_icon.KIND = "app"


def app_assets(folder):
    os.makedirs(folder)
    for scale in (100, 200):
        k = scale // 100
        png(os.path.join(folder, f"Square44x44Logo.scale-{scale}.png"), 44 * k)
        png(os.path.join(folder, f"Square150x150Logo.scale-{scale}.png"), 150 * k, share=0.66)
        png(os.path.join(folder, f"Wide310x150Logo.scale-{scale}.png"), 150 * k, 310 * k, share=0.66)
    for n in (16, 24, 32, 48, 256):  # the taskbar, the Start menu, file icons: without a plate behind them
        png(os.path.join(folder, f"Square44x44Logo.targetsize-{n}.png"), n)
        for form in ("unplated", "lightunplated"):
            shutil.copy(os.path.join(folder, f"Square44x44Logo.targetsize-{n}.png"),
                        os.path.join(folder, f"Square44x44Logo.targetsize-{n}_altform-{form}.png"))


def sdk(tool):
    base = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Windows Kits", "10", "bin")
    found = glob.glob(os.path.join(base, "10.*", "x64", tool))
    if not found:
        raise SystemExit(f"{tool} was not found: install the Windows SDK (https://developer.microsoft.com/windows/downloads/windows-sdk).")
    return max(found, key=lambda p: [int(x) for x in p.split(os.sep)[-3].split(".")])


def run(*command):
    r = subprocess.run(command, capture_output=True, text=True, errors="replace")
    if r.returncode:
        print(r.stdout, r.stderr)
        raise SystemExit(f"{os.path.basename(command[0])} failed ({r.returncode}).")


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    _, test = identity()
    layout = os.path.join(ROOT, "build", "msix")
    shutil.rmtree(layout, ignore_errors=True)
    os.makedirs(layout)
    for src, dst in FILES:
        if not os.path.isfile(os.path.join(ROOT, src)):
            raise SystemExit(f"{src} is missing: run build.cmd first.")
        shutil.copy(os.path.join(ROOT, src), os.path.join(layout, dst))
    assets(os.path.join(layout, "Assets"))
    with open(os.path.join(layout, "AppxManifest.xml"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write(manifest())
    config = os.path.join(ROOT, "build", "priconfig.xml")
    run(sdk("makepri.exe"), "createconfig", "/cf", config, "/dq", "en-US", "/o")
    # one resources.pri for all sizes: the package is not divided into parts
    with open(config, encoding="utf-8") as f:
        text = re.sub(r"<packaging>.*?</packaging>", "", f.read(), flags=re.S)
    with open(config, "w", encoding="utf-8") as f:
        f.write(text)
    run(sdk("makepri.exe"), "new", "/pr", layout, "/cf", config, "/mn", os.path.join(layout, "AppxManifest.xml"),
        "/of", os.path.join(layout, "resources.pri"), "/o")
    out = os.path.join(ROOT, "build", f"AccessibleOffice-{version()[:-2]}{'-test' if test else ''}.msix")
    run(sdk("makeappx.exe"), "pack", "/o", "/h", "SHA256", "/d", layout, "/p", out)
    print(f"[OK] {out} ({os.path.getsize(out) // 1024} KB), {display_name()} {version()}")
    if test:
        print("This is a test package, which the Store refuses: MSIX_IDENTITY_NAME, MSIX_PUBLISHER and MSIX_PUBLISHER_DISPLAY_NAME are not set.")


if __name__ == "__main__":
    main()
