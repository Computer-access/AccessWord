# format_sample.docx: headings, links, bold, italic, underline, lists, a table and several pages, written as Word does.
import sys, zipfile, os
W='xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
H='<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
def r(t,p=''): return f'<w:r>{"<w:rPr>"+p+"</w:rPr>" if p else ""}<w:t xml:space="preserve">{t}</w:t></w:r>'
def p(x,s='',e=''): return f'<w:p>{"<w:pPr>"+(f"<w:pStyle w:val=%s/>" % chr(34).join(["",s,""]) if s else "")+e+"</w:pPr>" if s or e else ""}{x if x.startswith("<") else r(x)}</w:p>'
link=lambda t:f'<w:hyperlink r:id="rId9">{r(t,"<w:rStyle w:val=%sHyperlink%s/>" % (chr(34),chr(34)))}</w:hyperlink>'
b=[p('Report of the year','Heading1'),
 p(r('Plain start, then ')+r('bold words','<w:b/>')+r(' and ')+r('italic words','<w:i/>')+r(' and ')+r('underlined words','<w:u w:val="single"/>')+r(' at the end.')),
 p(r('See ')+link('our web site')+r(' for more.')),
 p('Second part','Heading2'),
 p(r('All of this is bold','<w:b/>')),
 p('Plain line after it.'),
 p('First point','ListParagraph','<w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>'),
 p('Second point','ListParagraph','<w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>'),
 p('ಮೂರನೆಯ ಭಾಗ','Heading3'),
 p(r('ಇದು ')+r('ದಪ್ಪ ಅಕ್ಷರ','<w:b/>')+r(' ಇರುವ ಸಾಲು.'))]
for i in range(60):
    br='<w:r><w:lastRenderedPageBreak/></w:r>' if i in(15,38) else ''
    b.append(p(br+r(f'Long paragraph {i+1}. '+'Words that fill the page so that it moves on. '*8)))
b+=[p('Last part','Heading2'),p('The very last line.')]
doc=H+f'<w:document {W}><w:body>'+''.join(b)+'<w:sectPr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440" w:header="708" w:footer="708" w:gutter="0"/></w:sectPr></w:body></w:document>'
st=H+f'<w:styles {W}><w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>'+''.join(f'<w:style w:type="paragraph" w:styleId="Heading{n}"><w:name w:val="heading {n}"/><w:basedOn w:val="Normal"/><w:pPr><w:outlineLvl w:val="{n-1}"/></w:pPr><w:rPr><w:sz w:val="{36-4*n}"/></w:rPr></w:style>' for n in(1,2,3))+'<w:style w:type="paragraph" w:styleId="ListParagraph"><w:name w:val="List Paragraph"/></w:style><w:style w:type="character" w:styleId="Hyperlink"><w:name w:val="Hyperlink"/><w:rPr><w:color w:val="0563C1"/><w:u w:val="single"/></w:rPr></w:style></w:styles>'
num=H+f'<w:numbering {W}><w:abstractNum w:abstractNumId="0"><w:lvl w:ilvl="0"><w:start w:val="1"/><w:numFmt w:val="bullet"/><w:lvlText w:val="•"/></w:lvl></w:abstractNum><w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num></w:numbering>'
R='http://schemas.openxmlformats.org/officeDocument/2006/relationships/'
rel=H+f'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="{R}styles" Target="styles.xml"/><Relationship Id="rId2" Type="{R}numbering" Target="numbering.xml"/><Relationship Id="rId9" Type="{R}hyperlink" Target="https://example.org/" TargetMode="External"/></Relationships>'
C='application/vnd.openxmlformats-officedocument.wordprocessingml.'
ty=H+f'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="{C}document.main+xml"/><Override PartName="/word/styles.xml" ContentType="{C}styles+xml"/><Override PartName="/word/numbering.xml" ContentType="{C}numbering+xml"/></Types>'
with zipfile.ZipFile(os.path.join(sys.argv[1],'format_sample.docx'),'w',zipfile.ZIP_DEFLATED) as z:
    z.writestr('[Content_Types].xml',ty); z.writestr('_rels/.rels',H+f'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="{R}officeDocument" Target="word/document.xml"/></Relationships>')
    z.writestr('word/document.xml',doc); z.writestr('word/styles.xml',st); z.writestr('word/numbering.xml',num); z.writestr('word/_rels/document.xml.rels',rel)
