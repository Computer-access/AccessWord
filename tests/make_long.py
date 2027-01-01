"""Writes a very long Word document (19 million letters, 6661 pages) and the same text as .txt: make_long.py file.docx"""
import sys
import zipfile

out = sys.argv[1]
P = ['The first line']+[('abcdef;ghijkl;mnopqr;stuvwx;'*21)[:583]]*33300  # one long word, as the hardest case
def para(i,t):
    br='<w:lastRenderedPageBreak/>' if i and i%5==0 else ''
    return f'<w:p w14:paraId="{i+1:08X}" w14:textId="77777777" w:rsidR="00A1{i%9:04d}" w:rsidRDefault="00A10000"><w:r>{br}<w:t>{t}</w:t></w:r></w:p>'
head='<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:w14="http://schemas.microsoft.com/office/word/2010/wordml"><w:body>'
tail='<w:sectPr><w:pgSz w:w="12240" w:h="15840"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440" w:header="720" w:footer="720" w:gutter="0"/></w:sectPr></w:body></w:document>'
st='<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii="Calibri" w:hAnsi="Calibri"/><w:sz w:val="22"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after="160" w:line="259" w:lineRule="auto"/></w:pPr></w:pPrDefault></w:docDefaults><w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style></w:styles>'
ct='<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/><Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/></Types>'
R='<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">%s</Relationships>'
O='http://schemas.openxmlformats.org/officeDocument/2006/relationships/'
with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED) as z:
    z.writestr('[Content_Types].xml',ct)
    z.writestr('_rels/.rels',R%f'<Relationship Id="rId1" Type="{O}officeDocument" Target="word/document.xml"/>')
    z.writestr('word/_rels/document.xml.rels',R%f'<Relationship Id="rId1" Type="{O}styles" Target="styles.xml"/>')
    z.writestr('word/styles.xml',st)
    z.writestr('word/document.xml',head+''.join(para(i,t) for i,t in enumerate(P))+tail)
print(len(P),'paragraphs')
open(out[:-5]+'.txt','w',newline='').write('\r\n\r\n'.join(P))
