import ctypes, glob, os, re, subprocess, sys, time
from ctypes import wintypes as w
sys.stdout.reconfigure(encoding="utf-8")
u = ctypes.windll.user32
VK = dict(ctrl=0x11, shift=0x10, alt=0x12, ins=0x2D, insert=0x2D, down=0x28, up=0x26, left=0x25, right=0x27, enter=0x0D, tab=0x09, esc=0x1B, home=0x24, end=0x23,
          pgdn=0x22, pgup=0x21, space=0x20, delete=0x2E, plus=0xBB, minus=0xBD, back=0x08, apps=0x5D, period=0xBE, **{f"f{i}": 0x6F + i for i in range(1, 13)})
EXT = {0x28, 0x26, 0x25, 0x27, 0x24, 0x23, 0x22, 0x21, 0x2D, 0x2E, 0x5D}
def ev(vk, up): u.keybd_event(vk, u.MapVirtualKeyW(vk, 0), (1 if vk in EXT else 0) | (2 if up else 0), 0)
def key(combo):
    ks = [VK.get(k) or ord(k.upper()) for k in combo.split("+")]
    for k in ks: ev(k, False); time.sleep(0.02)
    for k in reversed(ks): ev(k, True); time.sleep(0.02)
class KI(ctypes.Structure): _fields_ = [("vk", w.WORD), ("scan", w.WORD), ("flags", w.DWORD), ("time", w.DWORD), ("extra", ctypes.c_size_t)]
class INP(ctypes.Structure):
    class U(ctypes.Union): _fields_ = [("ki", KI), ("pad", ctypes.c_ubyte * 32)]
    _fields_ = [("type", w.DWORD), ("u", U)]
def text(s):
    for ch in s:
        for f in (4, 6):
            i = INP(1); i.u.ki = KI(0, ord(ch), f, 0, 0)
            u.SendInput(1, ctypes.byref(i), ctypes.sizeof(INP))
        time.sleep(0.03)
nv = [p for p in (glob.glob(r"C:\Program Files*\NVDA\nvda*.exe")) if "noUIAccess" in p or p.lower().endswith("nvda.exe")]
print(nv)
exe = next((p for p in nv if "noUIAccess" in p), nv[0])
QUIET = """
import threading, queue, time
from speech.commands import IndexCommand
from synthDriverHandler import SynthDriver as Base, synthIndexReached, synthDoneSpeaking
class SynthDriver(Base):
	name = 'quiet'
	description = 'quiet, but it takes its time'
	supportedSettings = ()
	supportedCommands = {IndexCommand}
	supportedNotifications = {synthIndexReached, synthDoneSpeaking}
	@classmethod
	def check(cls): return True
	def __init__(self):
		super().__init__()
		self.q = queue.Queue(); self.n = 0
		threading.Thread(target=self.work, daemon=True).start()
	def work(self):
		while True:
			n, seq = self.q.get()
			for i in seq:
				if n != self.n: break
				if isinstance(i, IndexCommand): synthIndexReached.notify(synth=self, index=i.index)
				elif isinstance(i, str): time.sleep(min(0.3, 0.004 * len(i)))
			else: synthDoneSpeaking.notify(synth=self)
	def speak(self, seq): self.q.put((self.n, list(seq)))
	def cancel(self): self.n += 1
	def pause(self, switch): pass
"""
LOOK = {"autolang": "", "msaa": "[debugLog]\n\tMSAA = True\n\tevents = True\n\tspeech = False\n", "slides": "[development]\n\tenableScratchpadDir = True\n[documentNavigation]\n\tparagraphStyle = SINGLE_LINE_BREAK\n", "slideu": "[development]\n\tenableScratchpadDir = True\n", "usual": "", "braille": "[brailleViewer]\n\tshowBrailleViewerAtStartup = True\n[documentFormatting]\n\tfontAttributeReporting = 3\n\treportFontName = True\n\treportFontSize = True\n\treportColor = True\n\treportAlignment = True\n\treportSpellingErrors2 = 3\n\treportPage = True\n", "on": "[documentFormatting]\n\tfontAttributeReporting = 1\n", "single": "[documentNavigation]\n\tparagraphStyle = SINGLE_LINE_BREAK\n", "say": "[development]\n\tenableScratchpadDir = True\n", "multi": "[documentNavigation]\n\tparagraphStyle = MULTI_LINE_BREAK\n", "off": "[documentFormatting]\n\treportHeadings = False\n\treportLinks = False\n"}[os.environ.get("LOOK", "usual")]
cfg = os.path.abspath("nvdacfg"); os.makedirs(cfg, exist_ok=True)
open(cfg + r"\nvda.ini", "w").write("schemaVersion = 13\n[general]\n\tshowWelcomeDialogAtStartup = False\n\tsaveConfigurationOnExit = False\n[update]\n\taskedAllowUsageStats = True\n\tautoCheck = False\n[speech]\n\tsynth = " + os.environ.get("SYNTH", "silence") + "\n[keyboard]\n\tspeakTypedCharacters = 0\n" + LOOK)
os.makedirs(cfg + r"\scratchpad\synthDrivers", exist_ok=True)
open(cfg + r"\scratchpad\synthDrivers\quiet.py", "w").write(QUIET)
open(cfg + r"\gestures.ini", "w").write("[globalCommands.GlobalCommands]\n\ttoggleReportFontAttributes = kb:nvda+shift+q\n\ttoggleReportHeadings = kb:nvda+shift+w\n\ttoggleReportLinks = kb:nvda+shift+j\n")
log = os.path.abspath("nvda.log")
subprocess.run(["taskkill", "/f", "/im", "nvda.exe"], capture_output=True)
def nvda(): subprocess.Popen([exe, "-m", "-c", cfg, "--log-level=" + os.environ.get("LOGLEVEL", "12"), "--log-file=" + log] + ([] if os.environ.get("LOOK") in ("say", "slides", "slideu", "autolang") else ["--disable-addons"]))
if "late" not in sys.argv[1]: nvda(); time.sleep(12)
def read():
    try: return open(log, encoding="utf-8", errors="replace").read()
    except OSError: return ""
pos = 0
def said():
    global pos
    t = read(); new = t[pos:]; pos = len(t)
    out = []
    for m in re.finditer(r"^Speaking \[(.*)\]$", new, re.M):
        s = re.sub(r"(LangChangeCommand|CancellableSpeech|CallbackCommand|EndUtteranceCommand|CharacterModeCommand|PitchCommand|WaveFileCommand|BeepCommand)\s*\([^)]*\)(\))?", "", m.group(1))
        out.append(re.sub(r"[\s,]+", " ", s).strip())
    err = [l for l in new.splitlines() if l.startswith(("ERROR", "Traceback"))]
    return " || ".join(out) + (("   !!" + str(err[:3])) if err else "")
def step(what, wait=1.3):
    if what.startswith("*"):  # *20 shift+down: the first keys stay down, the last one is pressed again and again
        n, _, combo = what[1:].partition(" ")
        ks = [VK.get(k) or ord(k.upper()) for k in combo.split("+")]
        for k in ks[:-1]: ev(k, False); time.sleep(0.02)
        for i in range(int(n)):
            ev(ks[-1], False); time.sleep(0.02); ev(ks[-1], True); time.sleep(0.6)
            print(f"  {combo} {i+1:3} -> {said()}", flush=True)
        for k in reversed(ks[:-1]): ev(k, True)
        return
    if what.startswith("'"): text(what[1:])
    elif what: key(what)
    time.sleep(wait)
    print(f"{what or 'start':22} -> {said()}", flush=True)
print("start", said()[:300])
app = None
MARK = [0]
EXES = {k: os.path.abspath("build\\" + v + ".exe") for k, v in dict(doc="AccessibleDoc", sheet="AccessibleSheet", slide="AccessibleSlide", pdf="AccessiblePDF").items()}
def clock(x): h, m, r = x.split(":"); return int(h) * 3600 + int(m) * 60 + float(r)
def latency(part):
    """from each key to the first and the last thing said before the next key, in ms"""
    o = []; t = None; first = last = None
    for m in re.finditer(r"^IO - (inputCore\.InputManager\.executeGesture|speech\.speech\.speak) \((\d+:\d+:[\d.]+)\)", part, re.M):
        c = clock(m.group(2))
        if m.group(1).startswith("input"):
            if t is not None: o.append((first, last))
            t = c; first = last = None
        elif t is not None:
            if first is None: first = round(1000 * (c - t))
            last = round(1000 * (c - t))
    if t is not None: o.append((first, last))
    return o
import psutil
def procs(): return {n: sum((sum(p.cpu_times()[:2]) for p in psutil.process_iter(["name"]) if (p.info["name"] or "").lower().startswith(x)), 0.0) for n, x in (("app", os.path.basename(EXES[NOW[0]]).lower()), ("nvda", "nvda"))}
NOW = ["doc"]
SLOW = int(os.environ.get("SLOW") or 0)
def slow():  # a slow computer: NVDA, the program and a few busy programs share one processor
    b = [psutil.Process(subprocess.Popen([sys.executable, "-c", "while 1: pass"]).pid) for i in range(SLOW)]
    for p in b: p.cpu_affinity([0])
    import threading
    def keep():
        seen = set()
        while 1:
            for p in psutil.process_iter(["name"]):
                if p.pid not in seen and (p.info["name"] or "").lower().startswith(("nvda", "accessible")):
                    try: p.cpu_affinity([0]); seen.add(p.pid)
                    except Exception as e: print("affinity", p.info["name"], e, flush=True); seen.add(p.pid)
            time.sleep(0.05)
    threading.Thread(target=keep, daemon=True).start()
def lat(rest):
    combo, n, gap = (rest.split() + ["0.25"])[:3]
    a = len(read()); c0 = procs()
    for i in range(int(n)): key(combo); time.sleep(float(gap))
    time.sleep(1.2)
    c1 = procs()
    v = latency(read()[a:]); said()
    f = sorted(x[0] for x in v if x[0] is not None); l = sorted(x[1] for x in v if x[1] is not None)
    print(f"LAT {combo:14} {n:>3} silent {sum(x[0] is None for x in v):2}  first: {f[len(f)//2] if f else '-':>4} max {f[-1] if f else '-':>4}   last: {l[len(l)//2] if l else '-':>4} max {l[-1] if l else '-':>4}   CPU per key: app {1000*(c1['app']-c0['app'])/int(n):6.1f} nvda {1000*(c1['nvda']-c0['nvda'])/int(n):6.1f}", flush=True)
def openraw(rest):
    global app
    which, _, more = rest.partition(" "); NOW[0] = which
    a = len(read()); t0 = time.time()
    app = subprocess.Popen([EXES[which], os.path.abspath(more)])
    while time.time() - t0 < 90 and os.path.basename(more) not in title(): time.sleep(0.02)
    for i in range(6): key("down"); time.sleep(0.4)
    time.sleep(3)
    L = read()[a:].splitlines(); said()
    for l in L[:700]: print("   ", l[:260], flush=True)
def openraw2(rest):
    global app
    which, _, more = rest.partition(" "); NOW[0] = which
    a = len(read()); t0 = time.time()
    try: os.remove("trace.txt")
    except OSError: pass
    app = subprocess.Popen([EXES[which], os.path.abspath(more)])
    while time.time() - t0 < 90 and os.path.basename(more) not in title(): time.sleep(0.02)
    for i in range(6): key("down"); time.sleep(0.4)
    time.sleep(3)
    L = read()[a:].splitlines(); said(); o = []
    for i, l in enumerate(L):
        m = re.match(r"(\S+) - (\S+) \((\d+:\d+:[\d.]+)\)", l)
        n = L[i + 1] if i + 1 < len(L) else ""
        if m and re.search("Speaking|FOCUS|gainFocus|Input:|FOREGROUND|freeze", n) and "Adding" not in n: o.append((m.group(3), "NVDA " + n[:190]))
    for l in open("trace.txt", encoding="utf-8", errors="replace"): o.append((l[:12], "          APP " + l[13:].strip()))
    for x in sorted(o): print("   ", *x, flush=True)
def tim(rest):  # one key: when is the first and the last thing said, and how long does the window not answer
    b = len(read()); c0 = procs(); h = u.GetForegroundWindow(); key(rest); t = time.time(); worst = 0; r = ctypes.c_size_t()
    while time.time() - t < 1.5 or (worst > 1000 and time.time() - t < 20 and len(read()) == b):
        a = time.time(); u.SendMessageTimeoutW(u.GetForegroundWindow(), 0, 0, 0, 2, 30000, ctypes.byref(r)); worst = max(worst, 1000 * (time.time() - a)); time.sleep(0.01)
    time.sleep(0.5); c1 = procs(); v = latency(read()[b:])
    print(f"TIM {rest:18} said {v}  window busy at most {worst:.0f} ms  CPU app {1000*(c1['app']-c0['app']):.0f}  -> {said()[:230]}", flush=True)
def raw(rest):  # what NVDA's log has, with the times
    combo, n, gap = (rest.split() + ["0.4"])[:3]
    a = len(read())
    for i in range(int(n)): key(combo); time.sleep(float(gap))
    time.sleep(1.5); t0 = None
    L = read()[a:].splitlines(); said()
    for i, l in enumerate(L):
        m = re.match(r"(\S+) - (\S+) \((\d+:\d+:[\d.]+)\)", l)
        if m:
            c = clock(m.group(3)); t0 = t0 if t0 is not None else c
            print(f"   {1000*(c-t0):7.0f} {m.group(2)[:45]:45} {L[i+1][:110] if i+1 < len(L) else ''}", flush=True)
def idle(secs):  # what the program does when nobody presses a key
    o = []
    for i in range(int(float(secs))):
        c0 = procs(); time.sleep(1); c1 = procs(); o.append(round(1000 * (c1["app"] - c0["app"])))
    print("IDLE app CPU ms in each second:", o, flush=True)
def title():
    b = ctypes.create_unicode_buffer(300); u.GetWindowTextW(u.GetForegroundWindow(), b, 300); return b.value
def windows():
    out = subprocess.run(["powershell", "-NoProfile", "-Command", "Get-Process AccessibleDoc, AccessibleSheet, AccessibleSlide, AccessiblePDF -ErrorAction SilentlyContinue | ForEach-Object { $_.Name + ' [' + $_.MainWindowTitle + ']' }"], capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    h = u.GetForegroundWindow(); b = ctypes.create_unicode_buffer(300); u.GetWindowTextW(h, b, 300)
    print("!windows", " | ".join(out.split("\n")), "  FRONT:", b.value, flush=True)
def run(line):
    global app
    c, _, rest = line[1:].partition(" ")
    if c == "slow": slow()
    elif c == "start":
        which, _, more = rest.partition(" ")
        if which in EXES: rest = more
        else: which = "doc"
        app = subprocess.Popen([EXES[which]] + (["--editor", os.environ["EDITOR_ARG"]] if os.environ.get("EDITOR_ARG") else []) + [os.path.abspath(a) if a.startswith("build") else a for a in rest.split()]); time.sleep(4); print("!start", rest, "->", said(), flush=True)
    elif c == "windows": windows()
    elif c == "lat": lat(rest)
    elif c == "tim": tim(rest)
    elif c == "mem": print("MEM", [(p.info["name"], p.memory_info().rss // 1048576) for p in psutil.process_iter(["name"]) if (p.info["name"] or "").lower().startswith("accessible")], flush=True)
    elif c == "idle": idle(rest)
    elif c == "raw": raw(rest)
    elif c == "openraw2": openraw2(rest)
    elif c == "openraw": openraw(rest)
    elif c == "fast":  # open and go on at once, as people do
        which, _, more = rest.partition(" "); NOW[0] = which
        a = len(read()); t0 = time.time()
        app = subprocess.Popen([EXES[which]] + (["--editor", os.environ["EDITOR_ARG"]] if os.environ.get("EDITOR_ARG") else []) + [os.path.abspath(more)])
        while time.time() - t0 < 90 and os.path.basename(more) not in title(): time.sleep(0.02)
        print(f"OPEN {more} {os.path.getsize(more)//1024} KB: title after {1000*(time.time()-t0):.0f} ms", flush=True)
        b = len(read()); c0 = procs()
        for i in range(12): key("down"); time.sleep(0.3)
        time.sleep(4)
        c1 = procs(); print("FAST CPU up to the title", {k: round(1000 * v) for k, v in c0.items()}, "then", {k: round(1000 * (c1[k] - c0[k])) for k in c0}, flush=True)
        print("FAST down", latency(read()[b:]), flush=True); said()
    elif c == "rclick":  # part of the width and height of the window in front
        r = w.RECT(); u.GetWindowRect(u.GetForegroundWindow(), ctypes.byref(r)); x, y = map(float, rest.split())
        u.SetCursorPos(int(r.left + (r.right - r.left) * x), int(r.top + (r.bottom - r.top) * y)); time.sleep(0.3)
        u.mouse_event(8, 0, 0, 0, 0); time.sleep(0.05); u.mouse_event(16, 0, 0, 0, 0); time.sleep(1.5); print("!rclick", rest, "->", said(), flush=True)
    elif c == "clip": print("!clip", ascii(subprocess.run(["powershell", "-NoProfile", "-Command", "[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-Clipboard"], capture_output=True, text=True, encoding="utf-8", errors="replace").stdout.strip()), flush=True)
    elif c == "type": text(os.path.abspath(rest)); time.sleep(1); print("!type ->", said())
    elif c == "killall":
        for e in EXES.values(): subprocess.run(["taskkill", "/f", "/im", os.path.basename(e)], capture_output=True)
        time.sleep(1); print("!killall ->", said(), flush=True)
    elif c == "settings":
        for f in glob.glob(os.environ["APPDATA"] + r"\Accessible Office\*.ini"): print("==", f); print(open(f, "rb").read().decode("utf-8-sig", "replace")[:600])
    elif c == "kill": app.kill(); time.sleep(1); print("!kill ->", said())
    elif c == "end": app.terminate()
    elif c == "wait": time.sleep(float(rest)); print("!wait", rest, "->", said(), flush=True)
    elif c == "nodll": os.rename(r"build\nvdaControllerClient64.dll", r"build\off.dll"); print("!nodll")
    elif c == "dll": os.rename(r"build\off.dll", r"build\nvdaControllerClient64.dll"); print("!dll")
    elif c == "cmd": print("!cmd", rest, subprocess.run(rest, shell=True, capture_output=True, text=True, encoding="utf-8", errors="replace").stdout[-1500:], flush=True)
    elif c == "query":  # as Windows does before a restart
        h = u.GetForegroundWindow(); print("!query", u.SendMessageW(h, 0x11, 0, 1)); u.PostMessageW(h, 0x16, 1, 1); time.sleep(2); print("ended:", app.poll())
    elif c == "nvda": nvda(); time.sleep(12); print("!nvda ->", said(), flush=True)
    elif c == "say": print("#", rest)
    elif c == "mark": MARK[0] = len(read())
    elif c == "log": print("\n".join("   | " + x[:260] for x in read()[MARK[0]:].splitlines()[:int(rest)]), flush=True)
for s in open(sys.argv[1], encoding="utf-8").read().splitlines():
    if s.startswith("!"): run(s)
    elif s and not s.startswith("#"): step(s)
if app and app.poll() is None: app.kill()
seen=set()
seen = set()
for m in re.finditer(r"^ERROR - extensionPoints.*?(?=^\w+ - )", read(), re.M|re.S):
    k = m.group(0).split("\n", 1)[1]
    if k not in seen: seen.add(k); print("@@@@", m.group(0)[:3000])
for m in re.finditer(r"^Traceback.*?(?=^\w+ - )", read(), re.M|re.S):
    k=m.group(0)
    if k not in seen and len(seen)<4: seen.add(k); print("====", k[-1500:])
print("---- log end"); print(read()[-1500:])
subprocess.run([exe, "-q"])
