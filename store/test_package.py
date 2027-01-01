"""Installs the Store package on this computer and uses it, the way Windows starts it for a user.

    python store/test_package.py selftest-windows | selftest-own | use | files | nvda | shots

For a computer that is thrown away afterwards (GitHub's): it needs administrator rights, trusts a certificate made for
the moment, and removes the program with its settings at the end. The package in build/ is signed with that
certificate first; nothing else in it changes. In the Store, Microsoft's signature takes that place.
"""
import ctypes
import glob
import os
import re
import shutil
import subprocess
import sys
import time
import winreg
import zipfile
from ctypes import wintypes as w
from xml.etree import ElementTree

sys.stdout.reconfigure(encoding="utf-8")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, "build", "test")
u, k = ctypes.windll.user32, ctypes.windll.kernel32
P = ctypes.c_void_p
k.OpenProcess.restype = P
k.GetPackageFullName.argtypes = [P, ctypes.POINTER(w.UINT), w.LPWSTR]
k.TerminateProcess.argtypes = [P, w.UINT]
k.WaitForSingleObject.argtypes = [P, w.DWORD]
k.GetExitCodeProcess.argtypes = [P, ctypes.POINTER(w.DWORD)]
u.SendMessageW.argtypes = [w.HWND, w.UINT, P, P]
u.SetForegroundWindow.argtypes = [w.HWND]
u.GetForegroundWindow.restype = w.HWND
u.PostMessageW.argtypes = [w.HWND, w.UINT, P, P]
failures = []


def check(ok, what):
    print(("ok    " if ok else "FAIL  ") + what, flush=True)
    if not ok:
        failures.append(what)
    return ok


def ids(name):
    with open(os.path.join(ROOT, "src", "resource.h"), encoding="utf-8") as f:
        return int(re.search(rf"#define {name}\s+(\d+)", f.read()).group(1))


# ---------------------------------------------------------------- Windows
def powershell(script):
    env = {k: v for k, v in os.environ.items() if k.upper() != "PSMODULEPATH"}  # that of PowerShell 7 hides the parts of this one
    r = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", "$ErrorActionPreference='Stop'; [Console]::OutputEncoding=[Text.Encoding]::UTF8; " + script],
                       capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode:
        raise SystemExit(f"FAIL  {script}\n{r.stdout}\n{r.stderr}")
    return r.stdout.strip()


class Com:
    """A COM object, called by the place of the function in its table."""
    def __init__(self, p):
        self.p = p

    def call(self, index, *args, types=()):
        table = ctypes.cast(ctypes.cast(self.p, ctypes.POINTER(P))[0], ctypes.POINTER(P))
        return ctypes.WINFUNCTYPE(ctypes.c_long, P, *types)(table[index])(self.p, *args)


def guid(text):
    g = (ctypes.c_ubyte * 16)()
    ctypes.windll.ole32.CLSIDFromString(ctypes.c_wchar_p("{" + text + "}"), g)
    return g


class Package:
    def __init__(self):
        found = glob.glob(os.path.join(ROOT, "build", "AccessibleOffice-*.msix"))
        if len(found) != 1:
            raise SystemExit(f"One package is expected in build, not {found}.")
        with zipfile.ZipFile(found[0]) as z:
            tree = ElementTree.fromstring(z.read("AppxManifest.xml"))
        ns = "{http://schemas.microsoft.com/appx/manifest/foundation/windows10}"
        self.name = tree.find(ns + "Identity").get("Name")
        publisher = tree.find(ns + "Identity").get("Publisher")
        self.title = tree.find(f"{ns}Properties/{ns}DisplayName").text
        signed = os.path.join(ROOT, "build", "signed-for-test.msix")
        shutil.copy(found[0], signed)
        tool = max(glob.glob(r"C:\Program Files (x86)\Windows Kits\10\bin\10.*\x64\signtool.exe"))
        powershell(f"""
          $c = New-SelfSignedCertificate -Type Custom -Subject '{publisher.replace("'", "''")}' -KeyUsage DigitalSignature -FriendlyName 'package test' `
               -CertStoreLocation Cert:\\CurrentUser\\My -TextExtension @('2.5.29.37={{text}}1.3.6.1.5.5.7.3.3', '2.5.29.19={{text}}')
          Export-Certificate -Cert $c -FilePath '{ROOT}\\build\\test.cer' | Out-Null
          Import-Certificate -FilePath '{ROOT}\\build\\test.cer' -CertStoreLocation Cert:\\LocalMachine\\TrustedPeople | Out-Null
          & '{tool}' sign /q /fd SHA256 /sha1 $c.Thumbprint '{signed}'
          if ($LASTEXITCODE) {{ throw 'signtool' }}
          Add-AppxPackage -Path '{signed}'""")
        self.signed = signed
        self.look()

    def look(self):
        self.family, self.folder, status, self.full = powershell(
            f"$p = Get-AppxPackage -Name '{self.name}'; $p.PackageFamilyName; $p.InstallLocation; $p.Status; $p.PackageFullName").splitlines()
        check(status == "Ok", f"installed: {self.full}")
        self.data = os.path.join(os.environ["LOCALAPPDATA"], "Packages", self.family)
        self.kept = os.path.join(self.data, "LocalCache", "Roaming", "Accessible Office")

    def start(self, arguments="", wait=True, app="App"):
        """As the Start menu does it. Gives the process."""
        send(0x87, 0, 0)  # F24: whoever had the last key may bring a program to the front
        send(0x87, 0, 2)
        time.sleep(0.2)
        u.AllowSetForegroundWindow(-1)
        o, pid = P(), w.DWORD()
        ctypes.windll.ole32.CoCreateInstance(guid("45BA127D-10A8-46EA-8AB7-56EA9078943C"), None, 4, guid("2E941141-7F97-4756-BA1D-9DECDE894A3D"), ctypes.byref(o))
        ctypes.windll.ole32.CoAllowSetForegroundWindow(o, None)
        r = Com(o).call(3, self.family + "!" + app, arguments, 0, ctypes.byref(pid), types=(w.LPCWSTR, w.LPCWSTR, ctypes.c_int, P))
        if r:
            raise SystemExit(f"FAIL  the program does not start: {r & 0xffffffff:08x}")
        p = Program(pid.value)
        if wait:
            front(p.window(" - ", 20))
        return p

    def ours(self):
        """The processes of this package."""
        out = powershell("(Get-Process AccessibleDoc, AccessibleSheet, AccessibleSlide, AccessiblePDF -ErrorAction SilentlyContinue).Id -join ' '")
        return [p for p in (Program(int(x)) for x in out.split()) if p.package() == self.full]

    def open_with(self, path, app):
        """Open with this program, as from the menu of File Explorer. "" when Windows took it."""
        ending, classes = os.path.splitext(path)[1], r"Software\Classes"
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, rf"{classes}\{ending}\OpenWithProgids") as x:
            names = [winreg.EnumValue(x, i)[0] for i in range(winreg.QueryInfoKey(x)[1])]
        for name in names:
            try:
                with winreg.OpenKey(winreg.HKEY_CURRENT_USER, rf"{classes}\{name}\Application") as x:
                    if winreg.QueryValueEx(x, "AppUserModelID")[0] != self.family + "!" + app:
                        continue
            except OSError:
                continue
            i = ShellExecuteInfo(ctypes.sizeof(ShellExecuteInfo), 0x501, None, "open", path, None, None, 1, None, None, name)
            return "" if ctypes.windll.shell32.ShellExecuteExW(ctypes.byref(i)) else f"error {k.GetLastError()}"
        return f"no entry for this program in {names}"

    def handlers(self, ending):
        """What File Explorer offers under Open with: [(name, Com)]."""
        e, out = P(), []
        if ctypes.windll.shell32.SHAssocEnumHandlers(ctypes.c_wchar_p(ending), 0, ctypes.byref(e)):
            return out
        while True:
            h, n, name = P(), w.ULONG(), w.LPWSTR()
            if Com(e).call(3, 1, ctypes.byref(h), ctypes.byref(n), types=(w.ULONG, P, P)) or not n.value:
                return out
            Com(h).call(4, ctypes.byref(name), types=(P,))
            out.append((name.value, Com(h)))


class ShellExecuteInfo(ctypes.Structure):
    _fields_ = [("size", w.DWORD), ("mask", w.ULONG), ("window", w.HWND), ("verb", w.LPCWSTR), ("file", w.LPCWSTR), ("parameters", w.LPCWSTR),
                ("directory", w.LPCWSTR), ("show", ctypes.c_int), ("instance", w.HINSTANCE), ("ids", P), ("name", w.LPCWSTR), ("key", P),
                ("hotkey", w.DWORD), ("icon", P), ("process", P)]


class Program:
    def __init__(self, pid):
        self.pid = pid
        self.h = k.OpenProcess(0x1F0FFF, False, pid)

    def package(self):
        n, b = w.UINT(300), ctypes.create_unicode_buffer(300)
        return b.value if k.GetPackageFullName(self.h, ctypes.byref(n), b) == 0 else ""

    def windows(self):
        out = []

        @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, P)
        def each(h, _):
            pid = w.DWORD()
            u.GetWindowThreadProcessId(h, ctypes.byref(pid))
            if pid.value == self.pid and u.IsWindowVisible(h):
                out.append((h, title(h)))
            return True
        u.EnumWindows(each, None)
        return out

    def window(self, words, seconds=10):
        end = time.time() + seconds
        while time.time() < end:
            for h, t in self.windows():
                if words in t:
                    return h
            time.sleep(0.2)
        check(False, f"a window with '{words}' (there are {[t for _, t in self.windows()]})")
        return None

    def wait(self, seconds):
        """The exit code; None when it still runs."""
        code = w.DWORD()
        if k.WaitForSingleObject(self.h, int(seconds * 1000)):
            return None
        k.GetExitCodeProcess(self.h, ctypes.byref(code))
        return code.value

    def kill(self):
        k.TerminateProcess(self.h, 1)
        self.wait(5)


def app_id(p):
    n, b = w.UINT(300), ctypes.create_unicode_buffer(300)
    k.GetApplicationUserModelId.argtypes = [P, ctypes.POINTER(w.UINT), w.LPWSTR]
    return b.value if k.GetApplicationUserModelId(p.h, ctypes.byref(n), b) == 0 else ""


def image(p):
    n, b = w.DWORD(1000), ctypes.create_unicode_buffer(1000)
    k.QueryFullProcessImageNameW.argtypes = [P, w.DWORD, w.LPWSTR, ctypes.POINTER(w.DWORD)]
    return os.path.basename(b.value) if k.QueryFullProcessImageNameW(p.h, 0, b, ctypes.byref(n)) else ""


def front(h):
    """To the front, as the Start menu would have it. Windows allows it after a key."""
    end = time.time() + 15
    while u.GetForegroundWindow() != h and time.time() < end:
        if title(u.GetForegroundWindow()) == "Search":  # Windows opens it by itself on a new computer
            key("esc")
        send(0x87, 0, 0)  # F24, which means nothing to any program
        send(0x87, 0, 2)
        u.SetForegroundWindow(h)
        time.sleep(0.3)
    check(u.GetForegroundWindow() == h, f"in front: {title(h)}" + ("" if u.GetForegroundWindow() == h else f", but this is: {title(u.GetForegroundWindow())}"))
    time.sleep(0.3)


def title(h):
    b = ctypes.create_unicode_buffer(1000)
    u.GetWindowTextW(h, b, 1000)
    return b.value


def control(parent, number):
    """The text of a control."""
    b = ctypes.create_unicode_buffer(100000)
    u.SendMessageW(u.GetDlgItem(parent, number), 0x0D, 100000, ctypes.cast(b, P))
    return b.value


class KI(ctypes.Structure):
    _fields_ = [("vk", w.WORD), ("scan", w.WORD), ("flags", w.DWORD), ("time", w.DWORD), ("extra", ctypes.c_size_t)]


class INPUT(ctypes.Structure):
    class U(ctypes.Union):
        _fields_ = [("ki", KI), ("pad", ctypes.c_ubyte * 32)]
    _fields_ = [("type", w.DWORD), ("u", U)]


KEYS = dict(ctrl=0x11, shift=0x10, alt=0x12, down=0x28, up=0x26, left=0x25, right=0x27, enter=0x0D, tab=0x09, esc=0x1B, home=0x24, end=0x23, f7=0x76)


def send(vk, scan, flags):
    i = INPUT(1)
    i.u.ki = KI(vk, scan, flags, 0, 0)
    u.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))


def key(combination, pause=0.5):
    codes = [KEYS.get(x) or ord(x.upper()) for x in combination.split("+")]
    for c in codes:
        send(c, u.MapVirtualKeyW(c, 0), 1 if 0x23 <= c <= 0x28 else 0)
        time.sleep(0.03)
    for c in reversed(codes):
        send(c, u.MapVirtualKeyW(c, 0), (1 if 0x23 <= c <= 0x28 else 0) | 2)
        time.sleep(0.03)
    time.sleep(pause)


def write(text, pause=0.5, into=None):
    """into: the window that gets it. When Windows puts another one in front meanwhile, that is said, and writing goes on in the right one."""
    for c in text:
        if into and u.GetForegroundWindow() != into:
            print(f"      another window came in front before {c!r}: {title(u.GetForegroundWindow())!r}")
            front(into)
        send(0, ord(c), 4)
        send(0, ord(c), 6)
        time.sleep(0.02)
    time.sleep(pause)


def documents():
    b = ctypes.create_unicode_buffer(300)
    ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, b)
    return b.value


def samples():
    os.makedirs(WORK, exist_ok=True)
    for s in ("word", "excel", "powerpoint", "pdf"):
        subprocess.run([sys.executable, os.path.join(ROOT, "tests", f"make_{s}_like.py"), WORK], check=True, stdout=subprocess.DEVNULL)
    for old in glob.glob(os.path.join(ROOT, "tests", "old", "*")):
        shutil.copy(old, WORK)


# ---------------------------------------------------------------- the parts
def selftest(package, editor):
    samples()
    log = os.path.join(WORK, f"package_{editor}.txt")
    p = package.start(f'--editor {editor} --selftest "{log}" "{WORK}"', wait=False)
    check(p.package() == package.full, "the self-test runs inside the package")
    code = p.wait(500)
    if code is None:
        p.kill()
    with open(log, encoding="utf-8") as f:
        text = f.read()
    print("\n".join(x for x in text.splitlines() if "FAIL" in x or not x.startswith("PASS")))
    check(code == 0, f"self-test with the {editor} editor, {text.count('PASS')} checks passed (exit code {code})")


def use(package):
    first, second = "The first line of a new document", "ನ್ಯಾಯಶಾಸ್ತ್ರ ಪ್ರವೇಶ"
    edit = ids("IDC_EDIT")
    path = os.path.join(documents(), "ಪರೀಕ್ಷೆ one.docx")
    if os.path.exists(path):
        os.remove(path)
    plain = os.path.join(os.environ["APPDATA"], "Accessible Office")
    fresh = not os.path.exists(plain)
    p = package.start()
    main = p.window(" - Accessible Office Doc")
    check(p.package() == package.full, "it runs inside the package")

    u.PostMessageW(main, 0x111, ids("IDM_HELP_GUIDE"), None)
    guide = p.window("User Guide")
    check("ಬಳಕೆಯ ಸೂಚನೆ" in control(guide, ids("IDC_TEXT_BODY")), "the user guide in the package opens from the Help menu")
    key("esc")
    u.PostMessageW(main, 0x111, ids("IDM_HELP_CHECK"), None)
    print(control(p.window("on This Computer"), ids("IDC_TEXT_BODY")))
    key("esc")

    front(main)  # the text window may take a while to go
    write(first, into=main)
    key("enter")
    write(second, 1, into=main)
    typed = control(main, edit)
    check(first in typed and second in typed, f"both lines are written: {typed!r}")
    time.sleep(75)  # a copy of unsaved work is made after a minute
    copies = glob.glob(os.path.join(package.kept, "Recovery", "*"))
    check(any(c.endswith(".docx") for c in copies), f"a copy of unsaved work is kept: {[os.path.basename(c) for c in copies]}")
    p.kill()
    p = package.start(wait=False)
    time.sleep(4)
    box = [h for h, t in p.windows() if u.GetDlgItem(h, 6)]  # the question: Yes is button 6
    check(bool(box), "after a sudden end the copy is offered")
    if box:
        u.SendMessageW(box[0], 0x111, 6, None)
    main = p.window(" - Accessible Office Doc")
    time.sleep(2)
    front(main)
    text = control(main, edit)
    check(first in text and second in text, f"the copy has the words that were not saved: {text!r}")
    key("ctrl+s", 2)
    write(path)
    key("enter", 2)
    check(os.path.isfile(path), f"saved in Documents: {path}")
    with zipfile.ZipFile(path) as z:
        xml = z.read("word/document.xml").decode("utf-8")
    check(first in xml and second in xml, "the file has both lines")
    u.PostMessageW(main, 0x10, None, None)
    check(p.wait(10) is not None, "it closes")
    settings = os.path.join(package.kept, "settings.ini")
    check(os.path.isfile(settings), "the settings are kept with the package")
    if fresh:
        check(not os.path.exists(plain), "nothing is left outside the package")
    p = package.start()
    main = p.window(" - Accessible Office Doc")
    u.PostMessageW(main, 0x10, None, None)
    check(p.wait(10) is not None, "it starts and closes again")

    powershell(f"Remove-AppxPackage '{package.full}'")
    time.sleep(3)
    check(not os.path.exists(package.data) and not os.path.exists(package.folder), "removing it takes the program and its settings away")
    check(os.path.isfile(path), "and leaves the documents")

    os.makedirs(plain, exist_ok=True)  # somebody who had the setup program before
    with open(os.path.join(plain, "settings.ini"), "w") as f:
        f.write("[General]\nFont=Nirmala UI\nSize=20\nStatusBar=0\n")
    powershell(f"Add-AppxPackage -Path '{package.signed}'")
    package.look()
    p = package.start()
    u.PostMessageW(p.window(" - Accessible Office Doc"), 0x10, None, None)
    p.wait(10)
    # Windows keeps new files with the package, and lets the program go on with files that were there before
    used = settings if os.path.isfile(settings) else os.path.join(plain, "settings.ini")
    with open(used, "rb") as f:
        raw = f.read()
    text = raw.decode("utf-16" if raw[:2] == b"\xff\xfe" else "utf-8", "replace")
    check("Size=20" in text and "ArrowTurn=" in text, f"the settings of the setup version are taken over ({used})")


def files(package):
    samples()
    sys.path.insert(0, os.path.join(ROOT, "store"))
    import make_msix
    plain = {".rtf": r"{\rtf1\ansi A short text.\par}", ".txt": "A short text.", ".md": "# A short text", ".csv": "Name,Marks\nAsha,81\n", ".tsv": "Name\tMarks\nAsha\t81\n"}
    like = {"word": "word_sample.docx", "sheet": "excel_sample.xlsx", "slides": "powerpoint_sample.pptx", "pdf": "pdf_journal.pdf",
            ".doc": "sample.doc", ".dot": "sample.doc", ".xls": "sample.xls", ".xlt": "sample.xls", ".ppt": "sample.ppt", ".pps": "sample.ppt", ".pot": "sample.ppt"}
    apps = {g: (a[0], f"{package.title} {a[1]}", a[2]) for a in make_msix.APPS for g in a[4]}
    editor = {"word": " - Accessible Office Doc", "sheet": " - Accessible Office Sheet", "slides": " - Accessible Office Slide", "pdf": " - Accessible Office PDF"}
    for group, _, endings in make_msix.file_types():
        for e in endings:
            path = os.path.join(documents(), "ಕಡತ sample" + e)
            if e in plain:
                with open(path, "w", encoding="utf-8") as f:
                    f.write(plain[e])
            else:
                shutil.copy(os.path.join(WORK, like.get(e) or like[group]), path)
            offered = package.handlers(e)
            if not check(not [n for n, _ in offered if n.startswith(package.title) and n != apps[group][1]], f"{e}: and none of the other three"):
                continue
            if not check(apps[group][1] in [n for n, _ in offered], f"{e}: File Explorer offers {apps[group][1]} (all: {[n for n, _ in offered]})"):
                continue
            r = package.open_with(path, apps[group][0])
            end, got, running = time.time() + 10, "", []
            while time.time() < end and not (os.path.basename(path) in got and editor[group] in got):
                time.sleep(0.5)
                running = package.ours()
                got = " | ".join(t for p in running for _, t in p.windows())
            check(os.path.basename(path) in got and editor[group] in got, f"{e}: opens from File Explorer: {got} ({r})")
            check([image(p) for p in running] == [apps[group][2]], f"{e}: in a program of its own: {[image(p) for p in running]}")
            if not got:
                print("      ", powershell("(Get-Process | Where-Object MainWindowTitle | ForEach-Object { $_.Name + ': ' + $_.MainWindowTitle }) -join ' / '; (Get-Process AccessibleDoc -ErrorAction SilentlyContinue).Count"))
            for p in package.ours():
                p.kill()
            time.sleep(3)  # Windows closes the package first
    # a file of another kind goes to the program that is made for it
    path = os.path.join(documents(), "ಕಡತ sample.xlsx")
    package.start(f'"{path}"', wait=False)
    end = time.time() + 15
    while time.time() < end and [image(p) for p in package.ours()] != ["AccessibleSheet.exe"]:
        time.sleep(0.5)
    got = [(image(p), app_id(p), [t for _, t in p.windows()]) for p in package.ours()]
    check([g[:2] for g in got] == [("AccessibleSheet.exe", package.family + "!Sheet")], f"a workbook given to Doc opens in Sheet: {got}")
    for p in package.ours():
        p.kill()
    time.sleep(3)
    # a double click
    path = os.path.join(documents(), "ಕಡತ sample.pptx")
    os.startfile(path)
    time.sleep(6)
    print("double click on a .pptx:", [t for p in package.ours() for _, t in p.windows()] or "Windows asks which program")
    for p in package.ours():
        p.kill()


def nvda(package):
    """What NVDA says; its voice is the silent one, and the words are taken from its log."""
    samples()
    found = glob.glob(r"C:\Program Files*\NVDA\nvda*.exe")
    exe = next((p for p in found if "noUIAccess" in p), found[0])
    folder = os.path.join(ROOT, "build", "nvda")
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "nvda.ini"), "w") as f:
        f.write("schemaVersion = 13\n[general]\n\tshowWelcomeDialogAtStartup = False\n\tsaveConfigurationOnExit = False\n[update]\n\taskedAllowUsageStats = True\n"
                "\tautoCheck = False\n[speech]\n\tsynth = silence\n[keyboard]\n\tspeakTypedCharacters = 0\n[documentFormatting]\n\tfontAttributeReporting = 1\n[documentNavigation]\n\tparagraphStyle = SINGLE_LINE_BREAK\n")
    log = os.path.join(folder, "nvda.log")
    subprocess.Popen([exe, "-m", "-c", folder, "--log-level=12", "--log-file=" + log, "--disable-addons"])
    time.sleep(12)
    seen = [0]

    def said(what, *words, once=None):
        with open(log, encoding="utf-8", errors="replace") as f:
            text = f.read()
        new, seen[0] = text[seen[0]:], len(text)
        spoken = []
        for m in re.finditer(r"^Speaking \[(.*)\]$", new, re.M):
            s = re.sub(r"[A-Z]\w*Command\s*\([^)]*\)\)?", "", m.group(1))
            spoken.append(re.sub(r"[\s,]+", " ", s).strip())
        spoken = " || ".join(spoken)
        if not check(all(x in spoken for x in words) and (not once or len(re.findall(rf"\b{once}\b", spoken)) == 1), f"{what}: {spoken}"):
            print("\n".join("      " + x[:300] for x in new.splitlines()[-40:]))

    said("NVDA starts")
    p = package.start()
    time.sleep(3)
    said("the program starts", "Accessible Office Doc")
    write("one two")
    key("enter")
    write("ಕಾಲ ನ್ಯಾಯ")
    key("up", 1)
    said("up arrow: NVDA reads the line", "one two")
    key("ctrl+a", 1)
    key("ctrl+b", 1.5)
    said("Ctrl+B: the program speaks through NVDA", "Selected text is bold")
    key("ctrl+home", 1)
    said("NVDA says that the line is bold, as its setting asks", "'bold' 'one two")
    key("ctrl+end", 1)
    key("left", 1)
    said("left arrow: a whole letter", "ಯ")
    key("ctrl+s", 2)
    path = os.path.join(documents(), "nvda.docx")
    write(path)
    key("enter", 3)
    said("saving", "Saved as nvda.docx.")
    key("alt+q", 1.5)
    write("ಮುದ್ರಿಸು", 2)
    said("Alt+Q: a command found by a Kannada word", "Print")
    key("esc", 1)
    key("ctrl+end")
    write(" speling")
    key("alt+f7", 3)
    said("Alt+F7: the spelling", "speling")
    key("esc", 1)
    key("ctrl+s", 2)
    said("saving again", "Saved.")
    u.PostMessageW(p.window(" - Accessible Office Doc"), 0x10, None, None)
    p.wait(10)
    said("closing")
    for name, keys, words in (("excel_sample.xlsx", "down", "A2"), ("powerpoint_sample.pptx", "down", ""), ("pdf_journal.pdf", "down", ""),
                              ("sample.doc", "down", ""), ("sample.xls", "down", "A2"), ("sample.ppt", "down", "")):
        app = "Sheet" if ".xls" in name else "Slide" if ".ppt" in name else "PDF" if ".pdf" in name else "App"
        p = package.start(f'"{os.path.join(WORK, name)}"', app=app)
        time.sleep(4)
        said(f"{name} opens")
        key(keys, 1.5)
        said(keys, words)
        p.kill()
    # Sheet: a moving key after typing, and data validation by keyboard
    p = package.start(app="Sheet")
    time.sleep(4)
    write("5")
    key("down", 1)
    write("7")
    said("values are typed in Sheet")
    key("ctrl+home", 1.5)
    said("Ctrl+Home just after typing: the first cell", "5 A1")
    key("down", 1)
    key("down", 1)
    write("8")
    key("ctrl+end", 1.5)
    said("Ctrl+End just after typing: the last cell", "8 A3")
    key("alt+d", 1)
    key("v", 2)
    said("the dialog of data validation", "Data Validation", "Allow:")
    key("down")       # a whole number
    key("tab")
    key("tab", 1)
    said("its boxes", "Condition:")
    write("1")
    key("tab")
    write("10")
    key("enter", 2)
    said("the rule is set", "A3")
    write("50")
    key("enter", 2)
    said("a value that is not allowed", "from 1 to 10")
    key("esc", 1)
    key("esc", 1)
    p.kill()
    # At the edge of a page. With this setting NVDA moves by paragraph itself, and Ctrl+Down never comes to the program.
    p = package.start(f'"{os.path.join(WORK, "page_edges.docx")}"', app="App")
    time.sleep(4)
    said("page_edges.docx opens")
    key("ctrl+down", 1.5)
    said("Ctrl+Down: the next paragraph", "One last.")
    key("ctrl+down", 1.5)
    said("Ctrl+Down at the end of a page: the first paragraph of the next one", "Page 2", "Two first.")
    key("ctrl+up", 1.5)
    said("Ctrl+Up: back to the page before", "Page 1", "One last.")
    for _ in range(4):
        key("shift+down", 1)
    said("Shift+Down over the edge of a page", "One last.", "Page 2", "Two last.", "selected")
    key("ctrl+a", 1.5)
    key("t", 1.5)
    said("Ctrl+A, this page: NVDA says that it is selected, Doc does not say it again", "Page 2", once="selected")
    p.kill()
    # 19 million letters
    long = os.path.join(WORK, "long.docx")
    subprocess.run([sys.executable, os.path.join(ROOT, "tests", "make_long.py"), long], check=True)
    p = package.start(f'"{long}"', app="App")
    time.sleep(4)
    said("a document of 6661 pages opens", "Page 1 of 6661")
    key("down", 0.5)
    key("down", 0.5)
    said("Down arrow in it", "ghijkl;mnopqr")
    key("ctrl+shift+g", 1)
    write("4000")
    key("enter", 1.5)
    said("Go to Page in it", "Page 4000")
    key("down", 0.5)
    said("Down arrow on that page", "ghijkl;mnopqr")
    key("ctrl+a", 1)
    key("a", 2)
    said("Ctrl+A, all pages of it", "ll 6661 pages", once="selected")
    p.kill()
    subprocess.run([exe, "-q"])


def shots(package):
    """The pictures for the Store page, of the files in store/samples. The screen has to be 1920 x 1080."""
    folder = os.path.join(ROOT, "build", "shots")
    os.makedirs(folder, exist_ok=True)
    for number, (name, keys) in enumerate((("Library report.docx", ["down"]), ("Marks.xlsx", ["down", "right", "right", "right", "right"]),
                                           ("Water cycle.pptx", ["down"]), ("Library guide.pdf", ["down"])), 1):
        path = os.path.join(documents(), name)
        shutil.copy(os.path.join(ROOT, "store", "samples", name), path)
        p = package.start(f'"{path}"', app={".xlsx": "Sheet", ".pptx": "Slide", ".pdf": "PDF"}.get(os.path.splitext(name)[1], "App"))
        h = p.window(name)
        u.MoveWindow(h, 100, 60, 1600, 900, True)
        time.sleep(1)
        for x in keys:
            key(x)
        time.sleep(1)
        out = os.path.join(folder, f"{number}.png")
        powershell("Add-Type -AssemblyName System.Drawing; $m = New-Object Drawing.Bitmap 1584, 891; "
                   "[Drawing.Graphics]::FromImage($m).CopyFromScreen(108, 61, 0, 0, $m.Size); $m.Save('" + out + "')")
        check(os.path.isfile(out), f"{name}: {title(h)}")
        p.kill()


def main():
    part = sys.argv[1]
    ctypes.windll.ole32.OleInitialize(None)
    # Windows 11 on GitHub's computers has its first-start questions over everything
    if subprocess.run(["taskkill", "/f", "/im", "WWAHost.exe"], capture_output=True).returncode == 0:
        time.sleep(5)
    package = Package()
    if part.startswith("selftest-"):
        selftest(package, part.split("-")[1])
    else:
        {"use": use, "files": files, "nvda": nvda, "shots": shots}[part](package)
    powershell(f"Get-AppxPackage -Name '{package.name}' | Remove-AppxPackage")
    if failures:
        raise SystemExit(f"{len(failures)} checks failed.")
    print("All checks passed.")


if __name__ == "__main__":
    main()
