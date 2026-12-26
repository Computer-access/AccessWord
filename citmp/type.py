import ctypes, os, subprocess, sys, time, glob
from ctypes import wintypes as w
sys.stdout.reconfigure(encoding="utf-8")
u = ctypes.windll.user32
class KI(ctypes.Structure): _fields_ = [("vk", w.WORD), ("scan", w.WORD), ("flags", w.DWORD), ("time", w.DWORD), ("extra", ctypes.c_size_t)]
class INP(ctypes.Structure):
    class U(ctypes.Union): _fields_ = [("ki", KI), ("pad", ctypes.c_ubyte * 32)]
    _fields_ = [("type", w.DWORD), ("u", U)]
def send(vk, scan, f):
    i = INP(1); i.u.ki = KI(vk, scan, f, 0, 0); u.SendInput(1, ctypes.byref(i), ctypes.sizeof(INP))
def typ(s, packet, gap):
    for ch in s:
        if packet: send(0, ord(ch), 4); send(0, ord(ch), 6)
        else: v = ord(ch.upper()); send(v, u.MapVirtualKeyW(v, 0), 0); send(v, u.MapVirtualKeyW(v, 0), 2)
        time.sleep(gap)
class GTI(ctypes.Structure): _fields_ = [("cb", w.DWORD), ("flags", w.DWORD), ("active", w.HWND), ("focus", w.HWND), ("cap", w.HWND), ("menu", w.HWND), ("mv", w.HWND), ("caret", w.HWND), ("rc", w.RECT)]
def text():
    g = GTI(); g.cb = ctypes.sizeof(g); u.GetGUIThreadInfo(0, ctypes.byref(g))
    b = ctypes.create_unicode_buffer(20000); u.SendMessageW(g.focus, 0x0D, 20000, b)
    c = ctypes.create_unicode_buffer(100); u.GetClassNameW(g.focus, c, 100)
    return c.value, b.value
if sys.argv[1] == "nvda":
    nv = glob.glob(r"C:\Program Files*\NVDA\nvda*.exe"); exe = next((p for p in nv if "noUIAccess" in p), nv[0])
    cfg = os.path.abspath("nvdacfg"); os.makedirs(cfg, exist_ok=True)
    open(cfg + r"\nvda.ini", "w").write("schemaVersion = 13\n[general]\n\tshowWelcomeDialogAtStartup = False\n[update]\n\taskedAllowUsageStats = True\n\tautoCheck = False\n[speech]\n\tsynth = silence\n[keyboard]\n\tspeakTypedCharacters = 0\n")
    subprocess.Popen([exe, "-m", "-c", cfg, "--log-level=12", "--log-file=" + os.path.abspath("nvda.log"), "--disable-addons"]); time.sleep(12)
EXE = os.path.abspath(sys.argv[2])
old = len(sys.argv) > 3
want = "kept words are typed here one after another without a pause " * 4
def diff(a, b):
    n = 0
    while n < min(len(a), len(b)) and a[n] == b[n]: n += 1
    return f"differs at {n}: want '{a[n-5:n+25]}' got '{b[n-5:n+25]}' lengths {len(a)} {len(b)}"
bad = 0
for ed in (("windows",) if old else ("windows", "own")):
    for packet in (1, 0):
        for gap in (0.03, 0.004):
            a = subprocess.Popen([EXE] + ([] if old else ["--editor", ed])); time.sleep(3)
            typ(want, packet, gap); time.sleep(1.5)
            c, t = text(); t = t.replace("\u200b", ""); ok = t.lower().startswith(want); bad += not ok
            print(ed, "packet" if packet else "keys", gap, c, "ok" if ok else diff(want, t.lower()), flush=True); a.kill(); time.sleep(0.5)
    for k in range(12):
        a = subprocess.Popen([EXE] + ([] if old else ["--editor", ed]) + [os.path.abspath(r"build\test\word_sample.docx")]); time.sleep(1.2 + 0.25 * k)
        typ("kept words ", k % 3 != 2, 0.03); time.sleep(1)
        c, t = text(); t = t.replace("\u200b", ""); ok = t.lower().startswith("kept words "); bad += not ok
        print(ed, "opened", round(1.2 + 0.25 * k, 2), "packet" if k % 3 != 2 else "keys", c, "ok" if ok else repr(t[:30]), flush=True); a.kill(); time.sleep(0.4)
        subprocess.run('del /q "%APPDATA%\\AccessWord\\Recovery\\*"', shell=True, capture_output=True)
print("bad", bad)
