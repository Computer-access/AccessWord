# Types many lines and looks whether all came; says when another window comes in front.
import ctypes, os, subprocess, sys, time
sys.argv = ["x", "x"]
src = open("citmp/nvda_check.py", encoding="utf-8").read().split("nv = [p for p")[0]
exec(src)
def title(h):
    b = ctypes.create_unicode_buffer(300); u.GetWindowTextW(h, b, 300); return b.value
EDIT = int([l.split()[2] for l in open("src/resource.h") if l.startswith("#define IDC_EDIT ")][0])
bad = 0
for editor in ("windows", "own"):
    p = subprocess.Popen(["build/AccessibleDoc.exe", "--editor", editor]); time.sleep(6)
    h = u.GetForegroundWindow(); print(editor, repr(title(h)))
    want = ""
    for i in range(1, 121):
        line = f"The first line of a new document {i} " + "ನ್ಯಾಯಶಾಸ್ತ್ರ ಪ್ರವೇಶ"
        for ch in line:
            f = u.GetForegroundWindow()
            if f != h: print("   other window in front:", repr(title(f)), "line", i); u.SetForegroundWindow(h); time.sleep(0.5)
            for fl in (4, 6):
                k = INP(1); k.u.ki = KI(0, ord(ch), fl, 0, 0); u.SendInput(1, ctypes.byref(k), ctypes.sizeof(INP))
            time.sleep(0.004)
        key("enter")
        want += line + "\r\n"
        if i % 40 == 0: time.sleep(2)
    time.sleep(2)
    key("ctrl+s"); time.sleep(3)
    path = os.path.abspath(f"typed_{editor}.txt"); text(path); time.sleep(0.5); key("enter"); time.sleep(3)
    print("   front:", repr(title(u.GetForegroundWindow())))
    got = open(path, encoding="utf-8-sig", newline="").read() if os.path.exists(path) else ""
    ok = got.rstrip() == want.rstrip()
    print("   all there" if ok else f"   DIFFERENT: {len(got)} of {len(want)}")
    if not ok:
        for a, b in zip(got.split("\r\n"), want.split("\r\n")):
            if a != b: print("   ", ascii(a), "for", ascii(b)); break
        bad = 1
    p.kill(); time.sleep(1)
sys.exit(bad)
