import sys, zipfile, os
d = sys.argv[1]; os.makedirs(d, exist_ok=True)
W = 'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
def p(t, brk=False, h=0): return '<w:p>' + (f'<w:pPr><w:outlineLvl w:val="{h-1}"/></w:pPr>' if h else '') + ('<w:r><w:br w:type="page"/></w:r>' if brk else '') + (f'<w:r><w:t xml:space="preserve">{t}</w:t></w:r>' if t else '') + '</w:p>'
def tb(n): return '<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w="3000"/><w:gridCol w:w="3000"/></w:tblGrid>' + ''.join('<w:tr>' + ''.join(f'<w:tc><w:p><w:r><w:t>cell {n}{r}{c}</w:t></w:r></w:p></w:tc>' for c in 'ab') + '</w:tr>' for r in (1, 2)) + '</w:tbl>'
def save(name, body):
    with zipfile.ZipFile(os.path.join(d, name), "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>')
        z.writestr("_rels/.rels", '<?xml version="1.0"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="r1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>')
        z.writestr("word/document.xml", f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:document {W}><w:body>{"".join(body)}<w:sectPr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440"/></w:sectPr></w:body></w:document>')
save("short.docx", [p(f"Line {i}.") for i in range(1, 131)])
save("long.docx", [p(f"Paragraph {i} begins. " + " ".join(f"word{k}" for k in range(1, 121)) + f" paragraph {i} ends.") for i in range(1, 25)])
# few lines on each page: one after the other, every kind of edge
save("mixed.docx", [p("One first."), p("One last."),
                    p("Two first.", True), p(""), p("Two last."), p(""),
                    p("", True), p("Three text."), tb("x"),
                    p("Four first.", True), tb("y"),
                    p("", True), tb("z"), p("Five last."),
                    p("Six heading", True, 1), p("Six text.")])
