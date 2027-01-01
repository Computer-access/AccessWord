# Makes word_sample.docx written the way Microsoft Word writes files: rsid attributes,
# proofing marks, bookmarks, Word's rendered page breaks, footnote separators,
# a chart part with cached values, a picture and a table.
# Usage: python make_word_like.py <folder>
import sys, zipfile, os, base64

out = os.path.join(sys.argv[1], 'word_sample.docx')
W = 'xmlns:wpc="http://schemas.microsoft.com/office/word/2010/wordprocessingCanvas" ' \
    'xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006" ' \
    'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" ' \
    'xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math" ' \
    'xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing" ' \
    'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" ' \
    'xmlns:w14="http://schemas.microsoft.com/office/word/2010/wordml" ' \
    'xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" ' \
    'xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture" mc:Ignorable="w14"'
HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\r\n'

def p(text, extra='', ppr=''):
    return f'<w:p w:rsidR="00A1" w:rsidRDefault="00A1" w14:paraId="1A2B3C4D">{ppr}{extra}<w:r><w:t xml:space="preserve">{text}</w:t></w:r></w:p>'

def fnref(i):
    return f'<w:r><w:rPr><w:rStyle w:val="FootnoteReference"/></w:rPr><w:footnoteReference w:id="{i}"/></w:r>'

chart_inline = '''<w:r><w:rPr><w:noProof/></w:rPr><w:drawing><wp:inline distT="0" distB="0" distL="0" distR="0"><wp:extent cx="5486400" cy="3200400"/><wp:effectExtent l="0" t="0" r="0" b="0"/><wp:docPr id="1" name="Chart 1" descr="Sales chart"/><wp:cNvGraphicFramePr/><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/chart"><c:chart xmlns:c="http://schemas.openxmlformats.org/drawingml/2006/chart" r:id="rId8"/></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>'''

pic_inline = '''<w:r><w:drawing><wp:inline distT="0" distB="0" distL="0" distR="0"><wp:extent cx="952500" cy="952500"/><wp:docPr id="2" name="Picture 2" descr="A red square"/><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic><pic:nvPicPr><pic:cNvPr id="2" name="red.png"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed="rId9"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="952500" cy="952500"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>'''

body = []
body.append(p('Word sample', ppr='<w:pPr><w:pStyle w:val="Heading1"/></w:pPr>'))
body.append('<w:p w:rsidR="00A1"><w:r><w:t xml:space="preserve">First paragraph with a </w:t></w:r><w:proofErr w:type="spellStart"/>'
            '<w:r><w:rPr><w:b/></w:rPr><w:t>footnote</w:t></w:r><w:proofErr w:type="spellEnd"/>' + fnref(1) +
            '<w:bookmarkStart w:id="0" w:name="here"/><w:r><w:t xml:space="preserve"> and more text</w:t></w:r><w:bookmarkEnd w:id="0"/>' + fnref(2) +
            '<w:r><w:t>.</w:t></w:r></w:p>')
body.append(p('A chart follows.'))
body.append('<w:p>' + chart_inline + '</w:p>')
body.append('<w:p><w:r><w:t xml:space="preserve">A picture: </w:t></w:r>' + pic_inline + '</w:p>')
body.append(p('Numbers', ppr='<w:pPr><w:pStyle w:val="Heading2"/></w:pPr>'))
body.append('<w:tbl><w:tblPr><w:tblStyle w:val="TableGrid"/><w:tblW w:w="0" w:type="auto"/></w:tblPr><w:tblGrid><w:gridCol w:w="4508"/><w:gridCol w:w="4508"/></w:tblGrid>'
            + ''.join('<w:tr w:rsidR="00A1">' + ''.join(f'<w:tc><w:tcPr><w:tcW w:w="4508" w:type="dxa"/></w:tcPr>{p(v)}</w:tc>' for v in row) + '</w:tr>'
                      for row in (('Month', 'Sales'), ('January', '5'))) + '</w:tbl>')
# merged cells, shading, a highlighted word and an internal link: Doc shows none of these,
# and they must stay when the whole document gets a new format
body.append(p('Another table'))
body.append('<w:tbl><w:tblPr><w:tblStyle w:val="TableGrid"/><w:tblW w:w="0" w:type="auto"/></w:tblPr><w:tblGrid><w:gridCol w:w="4508"/><w:gridCol w:w="4508"/></w:tblGrid>'
            '<w:tr><w:trPr><w:tblHeader/></w:trPr><w:tc><w:tcPr><w:tcW w:w="9016" w:type="dxa"/><w:gridSpan w:val="2"/><w:shd w:val="clear" w:color="auto" w:fill="FFCC00"/></w:tcPr>' + p('Merged heading') + '</w:tc></w:tr>'
            '<w:tr><w:tc><w:tcPr><w:tcW w:w="4508" w:type="dxa"/></w:tcPr>' + p('Left') + '</w:tc><w:tc><w:tcPr><w:tcW w:w="4508" w:type="dxa"/></w:tcPr>' + p('Right') + '</w:tc></w:tr></w:tbl>')
def tc(props, text):
    return f'<w:tc><w:tcPr>{props}</w:tcPr>' + p(text, ppr='<w:pPr><w:keepNext/></w:pPr>') + '</w:tc>'
W1 = '<w:tcW w:w="3005" w:type="dxa"/>'
body.append(p('Table with cells merged down'))
body.append('<w:tbl><w:tblPr><w:tblStyle w:val="TableGrid"/><w:tblW w:w="0" w:type="auto"/></w:tblPr><w:tblGrid><w:gridCol w:w="3005"/><w:gridCol w:w="3005"/><w:gridCol w:w="3006"/></w:tblGrid>'
            '<w:tr>' + tc('<w:tcW w:w="6010" w:type="dxa"/><w:gridSpan w:val="2"/>', 'Wide') + tc(W1, 'One') + '</w:tr>'
            '<w:tr><w:trPr><w:cantSplit/></w:trPr>' + tc(W1 + '<w:vMerge w:val="restart"/>', 'Tall') + tc(W1, 'Two') + tc(W1 + '<w:shd w:val="clear" w:color="auto" w:fill="00CCFF"/>', 'Three') + '</w:tr>'
            '<w:tr>' + tc(W1 + '<w:vMerge/>', '') + tc(W1, 'Four') + tc(W1, 'Five') + '</w:tr></w:tbl>')
body.append('<w:p><w:pPr><w:keepNext/><w:rPr><w:b/></w:rPr></w:pPr><w:r><w:rPr><w:smallCaps/><w:highlight w:val="yellow"/><w:lang w:val="kn-IN"/></w:rPr><w:t>Marked</w:t></w:r>'
            '<w:hyperlink w:anchor="here" w:history="1"><w:r><w:t xml:space="preserve"> back to the first paragraph</w:t></w:r></w:hyperlink></w:p>')
for i in range(60):
    text = f'Long paragraph {i + 1}. ' + 'Words that fill the page so that Word moves on to a new page. ' * 6
    extra = '<w:r><w:lastRenderedPageBreak/></w:r>' if i in (20, 45) else ''
    body.append(f'<w:p w:rsidR="00A1">{extra}<w:r><w:t xml:space="preserve">{text}</w:t></w:r></w:p>')
body.append('<w:p><w:r><w:br w:type="page"/></w:r><w:r><w:lastRenderedPageBreak/><w:t xml:space="preserve">Last page with an endnote</w:t></w:r>'
            '<w:r><w:rPr><w:rStyle w:val="EndnoteReference"/></w:rPr><w:endnoteReference w:id="1"/></w:r><w:r><w:t>.</w:t></w:r></w:p>')
sect = '<w:sectPr w:rsidR="00A1"><w:footnotePr><w:numFmt w:val="decimal"/></w:footnotePr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440" w:header="708" w:footer="708" w:gutter="0"/><w:cols w:space="708"/><w:docGrid w:linePitch="360"/></w:sectPr>'
document = HEAD + f'<w:document {W}><w:body>' + ''.join(body) + sect + '</w:body></w:document>'

def notes(tag, items):
    sep = (f'<w:{tag} w:type="separator" w:id="-1"><w:p><w:r><w:separator/></w:r></w:p></w:{tag}>'
           f'<w:{tag} w:type="continuationSeparator" w:id="0"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:{tag}>')
    ref = 'footnoteRef' if tag == 'footnote' else 'endnoteRef'
    style = 'FootnoteText' if tag == 'footnote' else 'EndnoteText'
    body = ''.join(f'<w:{tag} w:id="{i}"><w:p><w:pPr><w:pStyle w:val="{style}"/></w:pPr><w:r><w:rPr><w:rStyle w:val="{tag.capitalize()}Reference"/></w:rPr><w:{ref}/></w:r>'
                   f'<w:r><w:t xml:space="preserve"> {t}</w:t></w:r></w:p></w:{tag}>' for i, t in items)
    return HEAD + f'<w:{tag}s {W}>' + sep + body + f'</w:{tag}s>'

chart = HEAD + '''<c:chartSpace xmlns:c="http://schemas.openxmlformats.org/drawingml/2006/chart" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><c:date1904 val="0"/><c:lang val="en-US"/><c:chart><c:title><c:tx><c:rich><a:bodyPr/><a:p><a:r><a:t>Sales by month</a:t></a:r></a:p></c:rich></c:tx><c:overlay val="0"/></c:title><c:autoTitleDeleted val="0"/><c:plotArea><c:layout/><c:barChart><c:barDir val="col"/><c:grouping val="clustered"/><c:varyColors val="0"/>''' + ''.join(
    f'<c:ser><c:idx val="{k}"/><c:order val="{k}"/><c:tx><c:strRef><c:f>Sheet1!${"BC"[k]}$1</c:f><c:strCache><c:ptCount val="1"/><c:pt idx="0"><c:v>{name}</c:v></c:pt></c:strCache></c:strRef></c:tx>'
    '<c:cat><c:strRef><c:f>Sheet1!$A$2:$A$4</c:f><c:strCache><c:ptCount val="3"/><c:pt idx="0"><c:v>January</c:v></c:pt><c:pt idx="1"><c:v>February</c:v></c:pt><c:pt idx="2"><c:v>March</c:v></c:pt></c:strCache></c:strRef></c:cat>'
    f'<c:val><c:numRef><c:f>Sheet1!${"BC"[k]}$2:${"BC"[k]}$4</c:f><c:numCache><c:formatCode>General</c:formatCode><c:ptCount val="3"/>' +
    ''.join(f'<c:pt idx="{i}"><c:v>{v}</c:v></c:pt>' for i, v in enumerate(vals)) + '</c:numCache></c:numRef></c:val></c:ser>'
    for k, (name, vals) in enumerate((('Sales', (4.3, 2.5, 3.5)), ('Costs', (2.4, 4.4, 1.8))))) + \
    '''<c:axId val="1"/><c:axId val="2"/></c:barChart><c:catAx><c:axId val="1"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:delete val="0"/><c:axPos val="b"/><c:crossAx val="2"/></c:catAx><c:valAx><c:axId val="2"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:delete val="0"/><c:axPos val="l"/><c:crossAx val="1"/></c:valAx></c:plotArea><c:plotVisOnly val="1"/></c:chart></c:chartSpace>'''

png = base64.b64decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8DwHwAFBQIAX8jx0gAAAABJRU5ErkJggg==')
REL = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships/'
rels = HEAD + '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">' + \
    f'<Relationship Id="rId1" Type="{REL}styles" Target="styles.xml"/>' + \
    f'<Relationship Id="rId6" Type="{REL}footnotes" Target="footnotes.xml"/>' + \
    f'<Relationship Id="rId7" Type="{REL}endnotes" Target="endnotes.xml"/>' + \
    f'<Relationship Id="rId8" Type="{REL}chart" Target="charts/chart1.xml"/>' + \
    f'<Relationship Id="rId9" Type="{REL}image" Target="media/image1.png"/></Relationships>'
styles = HEAD + f'<w:styles {W}><w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii="Calibri" w:hAnsi="Calibri"/><w:sz w:val="22"/></w:rPr></w:rPrDefault></w:docDefaults>' + \
    '<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>' + \
    ''.join(f'<w:style w:type="paragraph" w:styleId="Heading{n}"><w:name w:val="heading {n}"/><w:basedOn w:val="Normal"/><w:pPr><w:keepNext/><w:outlineLvl w:val="{n - 1}"/></w:pPr><w:rPr><w:b/><w:sz w:val="{36 - 4 * n}"/></w:rPr></w:style>' for n in (1, 2)) + \
    '<w:style w:type="paragraph" w:styleId="FootnoteText"><w:name w:val="footnote text"/></w:style><w:style w:type="character" w:styleId="FootnoteReference"><w:name w:val="footnote reference"/><w:rPr><w:vertAlign w:val="superscript"/></w:rPr></w:style>' + \
    '<w:style w:type="paragraph" w:styleId="EndnoteText"><w:name w:val="endnote text"/></w:style><w:style w:type="character" w:styleId="EndnoteReference"><w:name w:val="endnote reference"/><w:rPr><w:vertAlign w:val="superscript"/></w:rPr></w:style>' + \
    '<w:style w:type="table" w:styleId="TableGrid"><w:name w:val="Table Grid"/></w:style></w:styles>'
CT = 'application/vnd.openxmlformats-officedocument.'
types = HEAD + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">' + \
    '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Default Extension="png" ContentType="image/png"/>' + \
    f'<Override PartName="/word/document.xml" ContentType="{CT}wordprocessingml.document.main+xml"/>' + \
    f'<Override PartName="/word/styles.xml" ContentType="{CT}wordprocessingml.styles+xml"/>' + \
    f'<Override PartName="/word/footnotes.xml" ContentType="{CT}wordprocessingml.footnotes+xml"/>' + \
    f'<Override PartName="/word/endnotes.xml" ContentType="{CT}wordprocessingml.endnotes+xml"/>' + \
    f'<Override PartName="/word/charts/chart1.xml" ContentType="{CT}drawingml.chart+xml"/></Types>'
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('[Content_Types].xml', types)
    z.writestr('_rels/.rels', HEAD + f'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="{REL}officeDocument" Target="word/document.xml"/></Relationships>')
    z.writestr('word/document.xml', document)
    z.writestr('word/_rels/document.xml.rels', rels)
    z.writestr('word/styles.xml', styles)
    z.writestr('word/footnotes.xml', notes('footnote', [(1, 'The first footnote from Word.'), (2, 'The second footnote from Word.')]))
    z.writestr('word/endnotes.xml', notes('endnote', [(1, 'An endnote from Word.')]))
    z.writestr('word/charts/chart1.xml', chart)
    z.writestr('word/media/image1.png', png)
print('made', out)

# page_edges.docx: few lines on each page and every kind of paragraph at its edges (nothing, a table, a heading, a list), then a
# paragraph that goes over a page, and many short ones
def q(text, new=False, more=''):
    return f'<w:p>{f"<w:pPr>{more}</w:pPr>" if more else ""}' + ('<w:r><w:br w:type="page"/></w:r>' if new else '') + (f'<w:r><w:t xml:space="preserve">{text}</w:t></w:r>' if text else '') + '</w:p>'
def grid(name):
    return '<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w="3000"/><w:gridCol w:w="3000"/></w:tblGrid>' + ''.join('<w:tr>' + ''.join(f'<w:tc>{q(f"cell {name}{r}{c}")}</w:tc>' for c in 'ab') + '</w:tr>' for r in (1, 2)) + '</w:tbl>'
edges = [q('One first.'), q('One last.'), q('Two first.', True), q(''), q('Two last.'), q(''), q('', True), q('Three text.'), grid('x'), q('Four first.', True), grid('y'),
         q('', True), grid('z'), q('Five last.'), q('Six heading', True, '<w:outlineLvl w:val="0"/>'), '<w:p><w:r><w:t xml:space="preserve">Six </w:t></w:r><w:r><w:rPr><w:b/></w:rPr><w:t>bold</w:t></w:r><w:r><w:t xml:space="preserve"> text.</w:t></w:r></w:p>',
         q('Seven begins. ' + ' '.join(f'word{k}' for k in range(1, 900)) + ' seven ends.', True)] + [q(f'Line {k}.') for k in range(1, 100)]
out = os.path.join(sys.argv[1], 'page_edges.docx')
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('[Content_Types].xml', HEAD + f'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="{CT}wordprocessingml.document.main+xml"/></Types>')
    z.writestr('_rels/.rels', HEAD + f'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="{REL}officeDocument" Target="word/document.xml"/></Relationships>')
    z.writestr('word/document.xml', HEAD + f'<w:document {W}><w:body>{"".join(edges)}<w:sectPr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440"/></w:sectPr></w:body></w:document>')
print('made', out)
