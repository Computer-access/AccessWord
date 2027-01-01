# Makes excel_sample.xlsx (and excel_rules.xlsx), written the way Excel writes it: shared texts with formats inside, shared
# formulas, a table, a chart, a comment, checks, conditional formats, a calculation chain.
# Use: python make_excel_like.py <folder>
import sys, zipfile
from pathlib import Path

NS = 'xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\r\n'
ITEMS = ["ಅಕ್ಕಿ", "ಬೇಳೆ", "ಸಕ್ಕರೆ", "Oil & ghee", "ಹಾಲು"]


def rels(*items):
    return (HEAD + '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">' +
            "".join(f'<Relationship Id="rId{i}" Type="{t if t.startswith("http") else REL + "/" + t}" Target="{target}"{ext}/>'
                    for i, (t, target, ext) in enumerate(items, 1)) + "</Relationships>")


strings = ["Item", "Qty", "Rate", "Amount", "Date"] + ITEMS + ["Total", "Paid", "Yes", "No", "ಖಾತೆ ಪುಸ್ತಕ", "Name", "Marks", "Ravi", "Sita", "Anil"]
sst = "".join(f"<si><t>{s.replace('&', '&amp;')}</t></si>" for s in strings)
sst += '<si><r><t xml:space="preserve">Only </t></r><r><rPr><b/><sz val="11"/><rFont val="Calibri"/></rPr><t>this</t></r><r><t xml:space="preserve"> is bold</t></r></si>'
S = {s: i for i, s in enumerate(strings)}
RICH = len(strings)


def s(ref, text, style=0):
    return f'<c r="{ref}"{f" s={chr(34)}{style}{chr(34)}" if style else ""} t="s"><v>{S[text]}</v></c>'


rows = '<row r="1" spans="1:6" ht="18.75" customHeight="1" x14ac:dyDescent="0.25">' + s("A1", "Item", 1) + s("B1", "Qty", 1) + s("C1", "Rate", 1) + s("D1", "Amount", 1) + s("E1", "Date", 1) + s("F1", "Paid", 1) + "</row>"
qty, rate = [10, 4, 5.5, 2, 30], [62.5, 140, 44, 185, 27]
for i in range(5):
    r = i + 2
    f = '<f t="shared" ref="D2:D6" si="0">B2*C2</f>' if i == 0 else '<f t="shared" si="0"/>'
    rows += (f'<row r="{r}" spans="1:6" x14ac:dyDescent="0.25">' + s(f"A{r}", ITEMS[i]) + f'<c r="B{r}"><v>{qty[i]}</v></c><c r="C{r}" s="2"><v>{rate[i]}</v></c>'
             f'<c r="D{r}" s="2">{f}<v>{qty[i] * rate[i]}</v></c><c r="E{r}" s="3"><v>{46380 + i}</v></c>' + s(f"F{r}", "Yes" if i % 2 else "No") + "</row>")
total = sum(q * p for q, p in zip(qty, rate))
rows += '<row r="7" spans="1:6" x14ac:dyDescent="0.25">' + s("A7", "Total", 1) + f'<c r="D7" s="4"><f>SUM(D2:D6)</f><v>{total}</v></c></row>'
rows += f'<row r="9" spans="1:6" x14ac:dyDescent="0.25"><c r="A9" t="s"><v>{RICH}</v></c><c r="B9" s="5"><v>0.18</v></c><c r="D9" t="str"><f>_xlfn.CONCAT("Rs ",D7)</f><v>Rs {total:g}</v></c></row>'
rows += '<row r="11" spans="1:6" x14ac:dyDescent="0.25">' + s("A11", "ಖಾತೆ ಪುಸ್ತಕ", 6) + '<c r="B11" s="6"/><c r="C11" s="6"/></row>'

sheet1 = (HEAD + f'<worksheet {NS} xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006" mc:Ignorable="x14ac" xmlns:x14ac="http://schemas.microsoft.com/office/spreadsheetml/2009/9/ac">'
          '<dimension ref="A1:F11"/><sheetViews><sheetView tabSelected="1" workbookViewId="0"><pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/>'
          '<selection pane="bottomLeft" activeCell="B3" sqref="B3"/></sheetView></sheetViews><sheetFormatPr defaultRowHeight="15" x14ac:dyDescent="0.25"/>'
          '<cols><col min="1" max="1" width="18.7109375" customWidth="1"/><col min="3" max="4" width="12.5703125" customWidth="1"/></cols>'
          f'<sheetData>{rows}</sheetData><mergeCells count="1"><mergeCell ref="A11:C11"/></mergeCells>'
          '<conditionalFormatting sqref="D2:D6"><cfRule type="cellIs" dxfId="0" priority="1" operator="greaterThan"><formula>$B$9*1000</formula></cfRule></conditionalFormatting>'
          '<dataValidations count="1"><dataValidation type="list" allowBlank="1" showInputMessage="1" showErrorMessage="1" sqref="F2:F6"><formula1>"Yes,No"</formula1></dataValidation></dataValidations>'
          '<hyperlinks><hyperlink ref="A7" r:id="rId3"/></hyperlinks>'
          '<pageMargins left="0.7" right="0.7" top="0.75" bottom="0.75" header="0.3" footer="0.3"/><drawing r:id="rId1"/><legacyDrawing r:id="rId2"/></worksheet>')

marks = [("Ravi", 71), ("Sita", 88), ("Anil", 64)]
sheet2 = (HEAD + f'<worksheet {NS}><dimension ref="A1:B4"/><sheetViews><sheetView workbookViewId="0"/></sheetViews><sheetFormatPr defaultRowHeight="15"/><sheetData>'
          '<row r="1">' + s("A1", "Name") + s("B1", "Marks") + "</row>" +
          "".join(f'<row r="{i}">' + s(f"A{i}", n) + f'<c r="B{i}"><v>{m}</v></c></row>' for i, (n, m) in enumerate(marks, 2)) +
          '<row r="6"><c r="B6"><f>AVERAGE(B2:B4)+Accounts!B2</f><v>84.333333333333329</v></c></row></sheetData>'
          '<pageMargins left="0.7" right="0.7" top="0.75" bottom="0.75" header="0.3" footer="0.3"/><tableParts count="1"><tablePart r:id="rId1"/></tableParts></worksheet>')

table = (HEAD + '<table xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" id="1" name="Table1" displayName="Table1" ref="A1:B4" totalsRowShown="0"><autoFilter ref="A1:B4"/>'
         '<tableColumns count="2"><tableColumn id="1" name="Name"/><tableColumn id="2" name="Marks"/></tableColumns>'
         '<tableStyleInfo name="TableStyleMedium2" showFirstColumn="0" showLastColumn="0" showRowStripes="1" showColumnStripes="0"/></table>')

styles = (HEAD + '<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><numFmts count="2"><numFmt numFmtId="164" formatCode="&quot;₹&quot;\\ #,##0.00"/><numFmt numFmtId="165" formatCode="dd/mm/yyyy"/></numFmts>'
          '<fonts count="2"><font><sz val="11"/><color theme="1"/><name val="Calibri"/><family val="2"/><scheme val="minor"/></font><font><b/><sz val="11"/><color theme="1"/><name val="Calibri"/><family val="2"/><scheme val="minor"/></font></fonts>'
          '<fills count="2"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill></fills>'
          '<borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border></borders>'
          '<cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>'
          '<cellXfs count="7"><xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/><xf numFmtId="0" fontId="1" fillId="0" borderId="0" xfId="0" applyFont="1"/>'
          '<xf numFmtId="164" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/><xf numFmtId="165" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'
          '<xf numFmtId="164" fontId="1" fillId="0" borderId="0" xfId="0" applyNumberFormat="1" applyFont="1"/><xf numFmtId="9" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'
          '<xf numFmtId="0" fontId="1" fillId="0" borderId="0" xfId="0" applyFont="1" applyAlignment="1"><alignment horizontal="center"/></xf></cellXfs>'
          '<cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles><dxfs count="1"><dxf><font><b/></font></dxf></dxfs>'
          '<tableStyles count="0" defaultTableStyle="TableStyleMedium2" defaultPivotStyle="PivotStyleLight16"/></styleSheet>')

chart = (HEAD + '<c:chartSpace xmlns:c="http://schemas.openxmlformats.org/drawingml/2006/chart" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"><c:chart><c:plotArea><c:layout/>'
         '<c:barChart><c:barDir val="col"/><c:grouping val="clustered"/><c:varyColors val="0"/><c:ser><c:idx val="0"/><c:order val="0"/><c:tx><c:strRef><c:f>Accounts!$D$1</c:f></c:strRef></c:tx>'
         '<c:cat><c:strRef><c:f>Accounts!$A$2:$A$6</c:f></c:strRef></c:cat><c:val><c:numRef><c:f>Accounts!$D$2:$D$6</c:f></c:numRef></c:val></c:ser><c:axId val="1"/><c:axId val="2"/></c:barChart>'
         '<c:catAx><c:axId val="1"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:delete val="0"/><c:axPos val="b"/><c:crossAx val="2"/></c:catAx>'
         '<c:valAx><c:axId val="2"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:delete val="0"/><c:axPos val="l"/><c:crossAx val="1"/></c:valAx></c:plotArea></c:chart></c:chartSpace>')
drawing = (HEAD + '<xdr:wsDr xmlns:xdr="http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"><xdr:twoCellAnchor>'
           '<xdr:from><xdr:col>7</xdr:col><xdr:colOff>0</xdr:colOff><xdr:row>3</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:from><xdr:to><xdr:col>14</xdr:col><xdr:colOff>0</xdr:colOff><xdr:row>18</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:to>'
           '<xdr:graphicFrame macro=""><xdr:nvGraphicFramePr><xdr:cNvPr id="2" name="Chart 1"/><xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr><xdr:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/></xdr:xfrm>'
           '<a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/chart"><c:chart xmlns:c="http://schemas.openxmlformats.org/drawingml/2006/chart" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" r:id="rId1"/></a:graphicData></a:graphic></xdr:graphicFrame><xdr:clientData/></xdr:twoCellAnchor></xdr:wsDr>')
comments = (HEAD + '<comments xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><authors><author>Author</author></authors><commentList><comment ref="C4" authorId="0"><text><r><rPr><b/><sz val="9"/></rPr><t>Rate:</t></r><r><t xml:space="preserve"> ask the shop</t></r></text></comment></commentList></comments>')
vml = ('<xml xmlns:v="urn:schemas-microsoft-com:vml" xmlns:o="urn:schemas-microsoft-com:office:office" xmlns:x="urn:schemas-microsoft-com:office:excel"><o:shapelayout v:ext="edit"><o:idmap v:ext="edit" data="1"/></o:shapelayout>'
       '<v:shapetype id="_x0000_t202" coordsize="21600,21600" o:spt="202" path="m,l,21600r21600,l21600,xe"><v:stroke joinstyle="miter"/><v:path gradientshapeok="t" o:connecttype="rect"/></v:shapetype>'
       '<v:shape id="_x0000_s1025" type="#_x0000_t202" style="position:absolute;margin-left:200pt;margin-top:20pt;width:108pt;height:59pt;z-index:1;visibility:hidden" fillcolor="#ffffe1" o:insetmode="auto"><v:fill color2="#ffffe1"/>'
       '<v:textbox style="mso-direction-alt:auto"><div style="text-align:left"></div></v:textbox><x:ClientData ObjectType="Note"><x:MoveWithCells/><x:SizeWithCells/><x:Anchor>3, 15, 2, 2, 5, 31, 6, 1</x:Anchor><x:AutoFill>False</x:AutoFill><x:Row>3</x:Row><x:Column>2</x:Column></x:ClientData></v:shape></xml>')

workbook = (HEAD + f'<workbook {NS}><fileVersion appName="xl" lastEdited="7" lowestEdited="7" rupBuild="22228"/><workbookPr defaultThemeVersion="166925"/><bookViews><workbookView xWindow="0" yWindow="0" windowWidth="22260" windowHeight="12645"/></bookViews>'
            '<sheets><sheet name="Accounts" sheetId="1" r:id="rId1"/><sheet name="ಅಂಕಗಳು" sheetId="2" r:id="rId2"/></sheets><definedNames><definedName name="GrandTotal">Accounts!$D$7</definedName></definedNames><calcPr calcId="191029"/></workbook>')
types = (HEAD + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/>'
         '<Default Extension="vml" ContentType="application/vnd.openxmlformats-officedocument.vmlDrawing"/>' +
         "".join(f'<Override PartName="/{p}" ContentType="application/vnd.openxmlformats-officedocument.{t}+xml"/>' for p, t in [
             ("xl/workbook.xml", "spreadsheetml.sheet.main"), ("xl/worksheets/sheet1.xml", "spreadsheetml.worksheet"), ("xl/worksheets/sheet2.xml", "spreadsheetml.worksheet"),
             ("xl/styles.xml", "spreadsheetml.styles"), ("xl/sharedStrings.xml", "spreadsheetml.sharedStrings"), ("xl/calcChain.xml", "spreadsheetml.calcChain"),
             ("xl/tables/table1.xml", "spreadsheetml.table"), ("xl/comments1.xml", "spreadsheetml.comments"), ("xl/drawings/drawing1.xml", "drawing"), ("xl/charts/chart1.xml", "drawingml.chart")]) + "</Types>")
chain = HEAD + '<calcChain xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><c r="B6" i="2"/><c r="D9" i="1"/><c r="D7"/><c r="D6"/><c r="D5"/><c r="D4"/><c r="D3"/><c r="D2"/></calcChain>'

parts = {
    "[Content_Types].xml": types,
    "_rels/.rels": rels(("officeDocument", "xl/workbook.xml", "")),
    "xl/workbook.xml": workbook,
    "xl/_rels/workbook.xml.rels": rels(("worksheet", "worksheets/sheet1.xml", ""), ("worksheet", "worksheets/sheet2.xml", ""), ("styles", "styles.xml", ""), ("sharedStrings", "sharedStrings.xml", ""), ("calcChain", "calcChain.xml", "")),
    "xl/worksheets/sheet1.xml": sheet1,
    "xl/worksheets/sheet2.xml": sheet2,
    "xl/worksheets/_rels/sheet1.xml.rels": rels(("drawing", "../drawings/drawing1.xml", ""), ("vmlDrawing", "../drawings/vmlDrawing1.vml", ""), ("hyperlink", "https://example.org/list?a=1&amp;b=2", ' TargetMode="External"'), ("comments", "../comments1.xml", "")),
    "xl/worksheets/_rels/sheet2.xml.rels": rels(("table", "../tables/table1.xml", "")),
    "xl/drawings/drawing1.xml": drawing,
    "xl/drawings/_rels/drawing1.xml.rels": rels(("chart", "../charts/chart1.xml", "")),
    "xl/charts/chart1.xml": chart,
    "xl/drawings/vmlDrawing1.vml": vml,
    "xl/comments1.xml": comments,
    "xl/tables/table1.xml": table,
    "xl/styles.xml": styles,
    "xl/sharedStrings.xml": HEAD + f'<sst xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" count="30" uniqueCount="{RICH + 1}">{sst}</sst>',
    "xl/calcChain.xml": chain,
}
out = Path(sys.argv[1]) / "excel_sample.xlsx"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for name, data in parts.items():
        z.writestr(name, data.encode("utf-8"))
print(out)

# excel_rules.xlsx: data validation, also as Excel keeps a list that stands on another sheet (in the extension list)
X14 = "http://schemas.microsoft.com/office/spreadsheetml/2009/9/main"
rules = (HEAD + f'<worksheet {NS}><dimension ref="A1:D3"/><sheetData><row r="1"><c r="A1" t="inlineStr"><is><t>City</t></is></c><c r="B1" t="inlineStr"><is><t>Age</t></is></c></row><row r="2"><c r="B2"><v>17</v></c></row></sheetData>'
         '<dataValidations count="2"><dataValidation type="whole" errorStyle="warning" allowBlank="1" showInputMessage="1" showErrorMessage="1" errorTitle="Age" error="Between 5 and 99" promptTitle="Age" prompt="In full years" sqref="B2:B20"><formula1>5</formula1><formula2>99</formula2></dataValidation>'
         '<dataValidation type="custom" allowBlank="1" showErrorMessage="1" sqref="D2:D20"><formula1>D2&gt;B2</formula1></dataValidation></dataValidations>'
         '<pageMargins left="0.7" right="0.7" top="0.75" bottom="0.75" header="0.3" footer="0.3"/>'
         f'<extLst><ext uri="{{CCE6A557-97BC-4b89-ADB6-D9C93CAAB3DF}}" xmlns:x14="{X14}"><x14:dataValidations count="1" xmlns:xm="http://schemas.microsoft.com/office/excel/2006/main"><x14:dataValidation type="list" allowBlank="1" showInputMessage="1" showErrorMessage="1">'
         '<x14:formula1><xm:f>Cities!$A$1:$A$3</xm:f></x14:formula1><xm:sqref>A2:A20</xm:sqref></x14:dataValidation></x14:dataValidations></ext></extLst></worksheet>')
cities = HEAD + f'<worksheet {NS}><sheetData>' + "".join(f'<row r="{i + 1}"><c r="A{i + 1}" t="inlineStr"><is><t>{c}</t></is></c></row>' for i, c in enumerate(["ಶೃಂಗೇರಿ", "Mysuru", "Karwar"])) + "</sheetData></worksheet>"
parts = {
    "[Content_Types].xml": HEAD + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/>'
        + "".join(f'<Override PartName="/{p}" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.{t}+xml"/>' for p, t in [("xl/workbook.xml", "sheet.main"), ("xl/worksheets/sheet1.xml", "worksheet"), ("xl/worksheets/sheet2.xml", "worksheet")]) + "</Types>",
    "_rels/.rels": rels(("officeDocument", "xl/workbook.xml", "")),
    "xl/workbook.xml": HEAD + f'<workbook {NS}><sheets><sheet name="People" sheetId="1" r:id="rId1"/><sheet name="Cities" sheetId="2" r:id="rId2"/></sheets></workbook>',
    "xl/_rels/workbook.xml.rels": rels(("worksheet", "worksheets/sheet1.xml", ""), ("worksheet", "worksheets/sheet2.xml", "")),
    "xl/worksheets/sheet1.xml": rules,
    "xl/worksheets/sheet2.xml": cities,
}
out = Path(sys.argv[1]) / "excel_rules.xlsx"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for name, data in parts.items():
        z.writestr(name, data.encode("utf-8"))
print(out)
