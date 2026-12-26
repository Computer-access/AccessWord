import base64, glob, sys, pymupdf
for f in sorted(glob.glob(sys.argv[1] + "/print_*.pdf")):
    d = pymupdf.open(f)
    for i, p in enumerate(d):
        if i > 5: break
        b = base64.b64encode(p.get_pixmap(dpi=60, colorspace=pymupdf.csGRAY).tobytes("png")).decode()
        n = f.replace("\\", "/").split("/")[-1][:-4] + f"_{i+1}"
        for k in range(0, len(b), 4000): print(f"PIC {n} {b[k:k+4000]}")
