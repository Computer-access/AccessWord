# Makes powerpoint_sample.pptx, written the way PowerPoint writes it: sections, a comment, notes, effects that show
# the paragraphs one by one, a group, a chart with its workbook, SmartArt, merged table cells, an equation, links.
# Use: python make_powerpoint_like.py <folder>
import io, struct, sys, zipfile, zlib
from pathlib import Path

HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\r\n'
A = "http://schemas.openxmlformats.org/drawingml/2006/main"
REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
NS = f'xmlns:a="{A}" xmlns:r="{REL}" xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main"'
CT = "application/vnd.openxmlformats-officedocument."
files, types = {}, []


def rels(*items):
    return (HEAD + '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">' +
            "".join(f'<Relationship Id="rId{i}" Type="{x[0] if x[0].startswith("http") else REL + "/" + x[0]}" Target="{x[1]}"{" TargetMode=" + chr(34) + "External" + chr(34) if len(x) > 2 else ""}/>'
                    for i, x in enumerate(items, 1)) + "</Relationships>")


def part(name, xml, kind=None, r=None):
    files[name] = xml
    if kind:
        types.append((name, kind if "/" in kind else CT + kind + "+xml"))
    if r:
        d, f = name.rsplit("/", 1)
        files[f"{d}/_rels/{f}.rels"] = rels(*r)


def png(w, h, rgb):
    row = b"\0" + bytes(rgb) * w
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(row * h)) + chunk(b"IEND", b"")


GROUP = ('<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/>'
         '<a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></p:grpSpPr>')


def xfrm(b, tag="a:xfrm", extra=""):
    return f'<{tag}{extra}><a:off x="{b[0]}" y="{b[1]}"/><a:ext cx="{b[2]}" cy="{b[3]}"/></{tag}>'


def para(text, ppr="", rpr=""):
    return f'<a:p>{ppr}<a:r><a:rPr lang="en-US" {rpr}dirty="0"/><a:t>{text}</a:t></a:r></a:p>' if text else '<a:p><a:endParaRPr lang="en-US" dirty="0"/></a:p>'


def sp(i, name, ph, body, box=None, more=""):
    p = f"<p:ph{ph}/>" if ph is not None else ""
    lock = '<a:spLocks noGrp="1"/>' if ph is not None else ""
    return (f'<p:sp><p:nvSpPr><p:cNvPr id="{i}" name="{name}"><a:extLst><a:ext uri="{{FF2B5EF4-FFF2-40B4-BE49-F238E27FC236}}"><a16:creationId xmlns:a16="http://schemas.microsoft.com/office/drawing/2014/main" id="{{{i:08X}-0000-4000-8000-000000000000}}"/></a:ext></a:extLst></p:cNvPr>'
            f'<p:cNvSpPr>{lock}</p:cNvSpPr><p:nvPr>{p}</p:nvPr></p:nvSpPr><p:spPr>{xfrm(box) if box else ""}{more}</p:spPr><p:txBody><a:bodyPr><a:normAutofit/></a:bodyPr><a:lstStyle/>{body}</p:txBody></p:sp>')


def slide(n, shapes, r, after="", attrs="", kind="presentationml.slide"):
    part(f"ppt/slides/slide{n}.xml", HEAD + f'<p:sld {NS}{attrs}><p:cSld><p:spTree>{GROUP}{shapes}</p:spTree><p:extLst><p:ext uri="{{BB962C8B-B14F-4D97-AF65-F5344CB8AC3E}}"><p14:creationId xmlns:p14="http://schemas.microsoft.com/office/powerpoint/2010/main" val="{1000 + n}"/></p:ext></p:extLst></p:cSld>'
         f'<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>{after}</p:sld>', kind, r)


# ---- theme, master, layouts
fill = '<a:solidFill><a:schemeClr val="phClr"/></a:solidFill>'
line = f'<a:ln w="6350">{fill}</a:ln>'
eff = "<a:effectStyle><a:effectLst/></a:effectStyle>"
clr = "".join(f'<a:{n}><a:srgbClr val="{v}"/></a:{n}>' for n, v in [("dk2", "44546A"), ("lt2", "E7E6E6"), ("accent1", "4472C4"), ("accent2", "ED7D31"), ("accent3", "A5A5A5"), ("accent4", "FFC000"), ("accent5", "5B9BD5"), ("accent6", "70AD47"), ("hlink", "0563C1"), ("folHlink", "954F72")])
theme = (HEAD + f'<a:theme xmlns:a="{A}" name="Office Theme"><a:themeElements><a:clrScheme name="Office"><a:dk1><a:sysClr val="windowText" lastClr="000000"/></a:dk1><a:lt1><a:sysClr val="window" lastClr="FFFFFF"/></a:lt1>{clr}</a:clrScheme>'
         '<a:fontScheme name="Office"><a:majorFont><a:latin typeface="Calibri Light"/><a:ea typeface=""/><a:cs typeface=""/></a:majorFont><a:minorFont><a:latin typeface="Calibri"/><a:ea typeface=""/><a:cs typeface=""/></a:minorFont></a:fontScheme>'
         f'<a:fmtScheme name="Office"><a:fillStyleLst>{fill * 3}</a:fillStyleLst><a:lnStyleLst>{line * 3}</a:lnStyleLst><a:effectStyleLst>{eff * 3}</a:effectStyleLst><a:bgFillStyleLst>{fill * 3}</a:bgFillStyleLst></a:fmtScheme></a:themeElements></a:theme>')
part("ppt/theme/theme1.xml", theme, "theme")
part("ppt/theme/theme2.xml", theme, "theme")
FOOT = [("dt", 2, "half", 838200), ("ftr", 3, "quarter", 4038600), ("sldNum", 4, "quarter", 8610600)]


def feet(i, master):
    return "".join(sp(i + k, f"{t} Placeholder {i + k - 1}", f' type="{t}" sz="{sz}" idx="{ix if master else ix + 8}"',
                      '<a:p><a:fld id="{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}" type="slidenum"><a:rPr lang="en-US"/><a:t>‹#›</a:t></a:fld><a:endParaRPr lang="en-US"/></a:p>' if t == "sldNum" else para(""),
                      (x, 6356350, 2743200, 365125) if master else None) for k, (t, ix, sz, x) in enumerate(FOOT))


LEVELS = "".join(para(t, f'<a:pPr lvl="{i}"/>') for i, t in enumerate(["Click to edit Master text styles", "Second level", "Third level"]))
L = [("title", "Title Slide", sp(2, "Title 1", ' type="ctrTitle"', para("Click to edit"), (1524000, 1122363, 9144000, 2387600)) + sp(3, "Subtitle 2", ' type="subTitle" idx="1"', para("Click to edit"), (1524000, 3602038, 9144000, 1655762))),
     ("obj", "Title and Content", sp(2, "Title 1", ' type="title"', para("Click to edit")) + sp(3, "Content Placeholder 2", ' idx="1"', LEVELS)),
     ("twoObj", "Two Content", sp(2, "Title 1", ' type="title"', para("Click to edit")) + sp(3, "Content Placeholder 2", ' sz="half" idx="1"', LEVELS, (838200, 1825625, 5181600, 4351338)) + sp(4, "Content Placeholder 3", ' sz="half" idx="2"', LEVELS, (6172200, 1825625, 5181600, 4351338))),
     ("titleOnly", "Title Only", sp(2, "Title 1", ' type="title"', para("Click to edit"))),
     ("blank", "Blank", "")]
for n, (t, name, body) in enumerate(L, 1):
    part(f"ppt/slideLayouts/slideLayout{n}.xml", HEAD + f'<p:sldLayout {NS} type="{t}" preserve="1"><p:cSld name="{name}"><p:spTree>{GROUP}{body}{feet(8, False)}</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>',
         "presentationml.slideLayout", [("slideMaster", "../slideMasters/slideMaster1.xml")])


def lvl(n, mar, ind, size, bullet, font="+mn-lt"):
    b = '<a:buFont typeface="Arial"/><a:buChar char="•"/>' if bullet else "<a:buNone/>"
    return (f'<a:lvl{n}pPr marL="{mar}" indent="{ind}" algn="l"><a:lnSpc><a:spcPct val="90000"/></a:lnSpc><a:spcBef><a:spcPts val="{1000 if n == 1 else 500}"/></a:spcBef>{b}'
            f'<a:defRPr sz="{size}" kern="1200"><a:solidFill><a:schemeClr val="tx1"/></a:solidFill><a:latin typeface="{font}"/></a:defRPr></a:lvl{n}pPr>')


BODY = "".join(lvl(i + 1, 228600 + 457200 * i, -228600, s, True) for i, s in enumerate([2800, 2400, 2000, 1800, 1800]))
MAP = '<p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" accent3="accent3" accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/>'
part("ppt/slideMasters/slideMaster1.xml", HEAD + f'<p:sldMaster {NS}><p:cSld><p:bg><p:bgRef idx="1001"><a:schemeClr val="bg1"/></p:bgRef></p:bg><p:spTree>{GROUP}' +
     sp(2, "Title Placeholder 1", ' type="title"', para("Click to edit"), (838200, 365125, 10515600, 1325563)) + sp(3, "Text Placeholder 2", ' type="body" idx="1"', LEVELS, (838200, 1825625, 10515600, 4351338)) + feet(4, True) +
     f'</p:spTree></p:cSld>{MAP}<p:sldLayoutIdLst>' + "".join(f'<p:sldLayoutId id="{2147483649 + i}" r:id="rId{i + 1}"/>' for i in range(5)) +
     f'</p:sldLayoutIdLst><p:txStyles><p:titleStyle>{lvl(1, 0, 0, 4400, False, "+mj-lt")}</p:titleStyle><p:bodyStyle>{BODY}</p:bodyStyle><p:otherStyle>{lvl(1, 0, 0, 1800, False)}</p:otherStyle></p:txStyles></p:sldMaster>',
     "presentationml.slideMaster", [("slideLayout", f"../slideLayouts/slideLayout{i + 1}.xml") for i in range(5)] + [("theme", "../theme/theme1.xml")])
part("ppt/notesMasters/notesMaster1.xml", HEAD + f'<p:notesMaster {NS}><p:cSld><p:bg><p:bgRef idx="1001"><a:schemeClr val="bg1"/></p:bgRef></p:bg><p:spTree>{GROUP}' +
     sp(3, "Notes Placeholder 2", ' type="body" sz="quarter" idx="3"', LEVELS, (685800, 4400550, 5486400, 3600450)) + f'</p:spTree></p:cSld>{MAP}</p:notesMaster>', "presentationml.notesMaster", [("theme", "../theme/theme2.xml")])

# ---- slides
files["ppt/media/image1.png"] = png(60, 40, (200, 60, 40))
files["ppt/media/image2.png"] = png(40, 40, (40, 90, 200))
part("ppt/notesSlides/notesSlide1.xml", HEAD + f'<p:notes {NS}><p:cSld><p:spTree>{GROUP}' + sp(3, "Notes Placeholder 2", ' type="body" idx="1"', para("Welcome everyone.") + para("Speak slowly.")) +
     "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>", "presentationml.notesSlide", [("notesMaster", "../notesMasters/notesMaster1.xml"), ("slide", "../slides/slide1.xml")])
FEET = sp(20, "Footer Placeholder 19", ' type="ftr" sz="quarter" idx="11"', para("Mysuru campus")) + sp(21, "Slide Number Placeholder 20", ' type="sldNum" sz="quarter" idx="12"', '<a:p><a:fld id="{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}" type="slidenum"><a:rPr lang="en-US"/><a:t>1</a:t></a:fld><a:endParaRPr lang="en-US"/></a:p>')
slide(1, sp(2, "Title 1", ' type="ctrTitle"', para("ನ್ಯಾಯಶಾಸ್ತ್ರ &amp; Logic")) + sp(3, "Subtitle 2", ' type="subTitle" idx="1"', para("An introduction")) + FEET, [("slideLayout", "../slideLayouts/slideLayout1.xml"), ("notesSlide", "../notesSlides/notesSlide1.xml")],
      '<mc:AlternateContent xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006"><mc:Choice xmlns:p14="http://schemas.microsoft.com/office/powerpoint/2010/main" Requires="p14"><p:transition spd="slow" p14:dur="2000"><p:push dir="u"/></p:transition></mc:Choice><mc:Fallback><p:transition spd="slow"><p:push dir="u"/></p:transition></mc:Fallback></mc:AlternateContent>')


def effect(ctn, spid, target):
    t = f'<p:tgtEl><p:spTgt spid="{spid}">{target}</p:spTgt></p:tgtEl>'
    return (f'<p:par><p:cTn id="{ctn}" fill="hold"><p:stCondLst><p:cond delay="indefinite"/></p:stCondLst><p:childTnLst><p:par><p:cTn id="{ctn + 1}" fill="hold"><p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>'
            f'<p:par><p:cTn id="{ctn + 2}" presetID="1" presetClass="entr" presetSubtype="0" fill="hold" {"grpId=" + chr(34) + "0" + chr(34) + " " if target else ""}nodeType="clickEffect"><p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>'
            f'<p:set><p:cBhvr><p:cTn id="{ctn + 3}" dur="1" fill="hold"><p:stCondLst><p:cond delay="0"/></p:stCondLst></p:cTn>{t}<p:attrNameLst><p:attrName>style.visibility</p:attrName></p:attrNameLst></p:cBhvr><p:to><p:strVal val="visible"/></p:to></p:set>'
            '</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>')


pr = lambda k: f'<p:txEl><p:pRg st="{k}" end="{k}"/></p:txEl>'
TIMING = ('<p:timing><p:tnLst><p:par><p:cTn id="1" dur="indefinite" restart="never" nodeType="tmRoot"><p:childTnLst><p:seq concurrent="1" nextAc="seek"><p:cTn id="2" dur="indefinite" nodeType="mainSeq"><p:childTnLst>' +
          "".join(effect(3 + 4 * k, 3, pr(k)) for k in range(3)) + effect(15, 4, "") +
          '</p:childTnLst></p:cTn><p:prevCondLst><p:cond evt="onPrev" delay="0"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:prevCondLst><p:nextCondLst><p:cond evt="onNext" delay="0"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:nextCondLst></p:seq></p:childTnLst></p:cTn></p:par></p:tnLst>'
          '<p:bldLst><p:bldP spid="3" grpId="0" build="p"/></p:bldLst></p:timing>')
RICH = ('<a:p><a:r><a:rPr lang="en-US" b="1" dirty="0"/><a:t>Perception</a:t></a:r><a:r><a:rPr lang="en-US" dirty="0"/><a:t> and </a:t></a:r><a:r><a:rPr lang="en-US" dirty="0"><a:hlinkClick r:id="rId2"/></a:rPr><a:t>inference</a:t></a:r></a:p>'
        '<a:p><a:pPr lvl="1"/><a:r><a:rPr lang="kn-IN" dirty="0"/><a:t>ಪ್ರತ್ಯಕ್ಷ</a:t></a:r><a:br><a:rPr lang="kn-IN" dirty="0"/></a:br><a:r><a:rPr lang="kn-IN" dirty="0"/><a:t>ಅನುಮಾನ</a:t></a:r></a:p>' + para("Comparison and testimony"))
PIC = lambda i, name, rid, box, descr="", ext="": (f'<p:pic><p:nvPicPr><p:cNvPr id="{i}" name="{name}"{" descr=" + chr(34) + descr + chr(34) if descr else ""}>{ext}</p:cNvPr><p:cNvPicPr><a:picLocks noChangeAspect="1"/></p:cNvPicPr><p:nvPr/></p:nvPicPr>'
                                                       f'<p:blipFill><a:blip r:embed="{rid}"/><a:stretch><a:fillRect/></a:stretch></p:blipFill><p:spPr>{xfrm(box)}<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>')
slide(2, sp(2, "Title 1", ' type="title"', para("Four ways of knowing")) + sp(3, "Content Placeholder 2", ' idx="1"', RICH) + PIC(4, "Picture 3", "rId3", (9000000, 4500000, 1800000, 1200000), "A red box"),
      [("slideLayout", "../slideLayouts/slideLayout2.xml"), ("hyperlink", "https://example.org/nyaya", "External"), ("image", "../media/image1.png"), ("comments", "../comments/comment1.xml")], TIMING)
part("ppt/comments/comment1.xml", HEAD + f'<p:cmLst {NS}><p:cm authorId="0" dt="2026-12-20T10:00:00.000" idx="1"><p:pos x="10" y="10"/><p:text>Add an example here</p:text></p:cm></p:cmLst>', "presentationml.comments")
part("ppt/commentAuthors.xml", HEAD + f'<p:cmAuthorLst {NS}><p:cmAuthor id="0" name="Reviewer" initials="R" lastIdx="1" clrIdx="0"/></p:cmAuthorLst>', "presentationml.commentAuthors")
tc = lambda t, a="": f'<a:tc{a}><a:txBody><a:bodyPr/><a:lstStyle/>{para(t)}</a:txBody><a:tcPr/></a:tc>'
ROWS = [tc("Name") + tc("Marks") + tc("Place"), tc("Ravi") + tc("80") + tc("Mysuru"), tc("All three", ' gridSpan="2"') + tc("", ' hMerge="1"') + tc("Udupi")]
TABLE = (f'<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="4" name="Table 3" descr="Marks of the class"/><p:cNvGraphicFramePr><a:graphicFrameLocks noGrp="1"/></p:cNvGraphicFramePr><p:nvPr/></p:nvGraphicFramePr>{xfrm((838200, 1900000, 9000000, 1112520), "p:xfrm")}'
         f'<a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/table"><a:tbl><a:tblPr firstRow="1" bandRow="1"><a:tableStyleId>{{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}}</a:tableStyleId></a:tblPr><a:tblGrid>' +
         "".join(f'<a:gridCol w="3000000"><a:extLst><a:ext uri="{{9D8B030D-6E8A-4147-A177-3AD203B41FA5}}"><a16:colId xmlns:a16="http://schemas.microsoft.com/office/drawing/2014/main" val="{20000 + i}"/></a:ext></a:extLst></a:gridCol>' for i in range(3)) + "</a:tblGrid>" +
         "".join(f'<a:tr h="370840">{r}<a:extLst><a:ext uri="{{0D108BD9-81ED-4DB2-BD59-A6C34878D82A}}"><a16:rowId xmlns:a16="http://schemas.microsoft.com/office/drawing/2014/main" val="{10000 + i}"/></a:ext></a:extLst></a:tr>' for i, r in enumerate(ROWS)) +
         "</a:tbl></a:graphicData></a:graphic></p:graphicFrame>")
JUMP = '<a:p><a:r><a:rPr lang="en-US" dirty="0"><a:hlinkClick r:id="rId2" action="ppaction://hlinksldjump"/></a:rPr><a:t>Back to the ways of knowing</a:t></a:r></a:p>'
slide(3, sp(2, "Title 1", ' type="title"', para("Marks")) + TABLE + sp(5, "TextBox 4", None, JUMP, (838200, 5000000, 6000000, 400000), '<a:prstGeom prst="rect"><a:avLst/></a:prstGeom><a:noFill/>'), [("slideLayout", "../slideLayouts/slideLayout4.xml"), ("slide", "slide2.xml")])
C = "http://schemas.openxmlformats.org/drawingml/2006/chart"
cat = "".join(f'<c:pt idx="{i}"><c:v>{v}</c:v></c:pt>' for i, v in enumerate(["2024", "2025", "2026"]))
val = "".join(f'<c:pt idx="{i}"><c:v>{v}</c:v></c:pt>' for i, v in enumerate([30, 45, 60]))
part("ppt/charts/chart1.xml", HEAD + f'<c:chartSpace xmlns:c="{C}" xmlns:a="{A}" xmlns:r="{REL}"><c:date1904 val="0"/><c:chart><c:title><c:tx><c:rich><a:bodyPr/><a:p><a:r><a:rPr lang="en-US"/><a:t>Students</a:t></a:r></a:p></c:rich></c:tx><c:overlay val="0"/></c:title><c:autoTitleDeleted val="0"/><c:plotArea><c:layout/>'
     f'<c:barChart><c:barDir val="col"/><c:grouping val="clustered"/><c:varyColors val="0"/><c:ser><c:idx val="0"/><c:order val="0"/><c:tx><c:strRef><c:f>Sheet1!$B$1</c:f><c:strCache><c:ptCount val="1"/><c:pt idx="0"><c:v>Nyaya</c:v></c:pt></c:strCache></c:strRef></c:tx><c:invertIfNegative val="0"/>'
     f'<c:cat><c:strRef><c:f>Sheet1!$A$2:$A$4</c:f><c:strCache><c:ptCount val="3"/>{cat}</c:strCache></c:strRef></c:cat><c:val><c:numRef><c:f>Sheet1!$B$2:$B$4</c:f><c:numCache><c:formatCode>General</c:formatCode><c:ptCount val="3"/>{val}</c:numCache></c:numRef></c:val></c:ser>'
     '<c:gapWidth val="219"/><c:axId val="111"/><c:axId val="222"/></c:barChart><c:catAx><c:axId val="111"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:delete val="0"/><c:axPos val="b"/><c:crossAx val="222"/></c:catAx>'
     '<c:valAx><c:axId val="222"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:delete val="0"/><c:axPos val="l"/><c:crossAx val="111"/></c:valAx></c:plotArea><c:plotVisOnly val="1"/></c:chart><c:externalData r:id="rId1"><c:autoUpdate val="0"/></c:externalData></c:chartSpace>',
     "drawingml.chart", [("package", "../embeddings/Microsoft_Excel_Worksheet.xlsx")])
book = io.BytesIO()
with zipfile.ZipFile(book, "w", zipfile.ZIP_DEFLATED) as z:
    M = 'xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"'
    z.writestr("[Content_Types].xml", HEAD + f'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Override PartName="/xl/workbook.xml" ContentType="{CT}spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="{CT}spreadsheetml.worksheet+xml"/></Types>')
    z.writestr("_rels/.rels", rels(("officeDocument", "xl/workbook.xml")))
    z.writestr("xl/workbook.xml", HEAD + f'<workbook {M} xmlns:r="{REL}"><sheets><sheet name="Sheet1" sheetId="1" r:id="rId1"/></sheets></workbook>')
    z.writestr("xl/_rels/workbook.xml.rels", rels(("worksheet", "worksheets/sheet1.xml")))
    t = lambda r, v: f'<c r="{r}" t="inlineStr"><is><t>{v}</t></is></c>'
    z.writestr("xl/worksheets/sheet1.xml", HEAD + f'<worksheet {M}><sheetData><row r="1">{t("B1", "Nyaya")}</row>' + "".join(f'<row r="{i + 2}">{t(f"A{i + 2}", 2024 + i)}<c r="B{i + 2}"><v>{v}</v></c></row>' for i, v in enumerate([30, 45, 60])) + "</sheetData></worksheet>")
files["ppt/embeddings/Microsoft_Excel_Worksheet.xlsx"] = book.getvalue()
CHART = (f'<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="4" name="Chart 3"/><p:cNvGraphicFramePr/><p:nvPr><p:ph idx="1"/></p:nvPr></p:nvGraphicFramePr>{xfrm((838200, 1825625, 5181600, 4351338), "p:xfrm")}<a:graphic><a:graphicData uri="{C}"><c:chart xmlns:c="{C}" r:id="rId2"/></a:graphicData></a:graphic></p:graphicFrame>')
box = lambda i, t, x: f'<p:sp><p:nvSpPr><p:cNvPr id="{i}" name="Rectangle {i - 1}"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr><p:spPr>{xfrm((x, 0, 1000, 500))}<a:prstGeom prst="roundRect"><a:avLst/></a:prstGeom></p:spPr><p:style><a:lnRef idx="1"><a:schemeClr val="accent1"/></a:lnRef><a:fillRef idx="1"><a:schemeClr val="accent2"/></a:fillRef><a:effectRef idx="0"><a:schemeClr val="accent1"/></a:effectRef><a:fontRef idx="minor"><a:schemeClr val="lt1"/></a:fontRef></p:style><p:txBody><a:bodyPr/><a:lstStyle/>{para(t)}</p:txBody></p:sp>'
GRP = ('<p:grpSp><p:nvGrpSpPr><p:cNvPr id="6" name="Group 5"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x="6400000" y="2000000"/><a:ext cx="4000000" cy="1000000"/><a:chOff x="0" y="0"/><a:chExt cx="2000" cy="500"/></a:xfrm></p:grpSpPr>' + box(7, "Smoke", 0) + box(8, "Fire", 1000) +
       '<p:cxnSp><p:nvCxnSpPr><p:cNvPr id="9" name="Connector 8"/><p:cNvCxnSpPr><a:stCxn id="7" idx="3"/><a:endCxn id="8" idx="1"/></p:cNvCxnSpPr><p:nvPr/></p:nvCxnSpPr><p:spPr><a:xfrm><a:off x="1000" y="250"/><a:ext cx="0" cy="0"/></a:xfrm><a:prstGeom prst="line"><a:avLst/></a:prstGeom></p:spPr></p:cxnSp></p:grpSp>')
MATH = ('<mc:AlternateContent xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006"><mc:Choice xmlns:a14="http://schemas.microsoft.com/office/drawing/2010/main" Requires="a14">' +
        sp(10, "TextBox 9", None, '<a:p><a:r><a:rPr lang="en-US" dirty="0"/><a:t>So </a:t></a:r><a14:m><m:oMath xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math"><m:r><m:t>p=q</m:t></m:r></m:oMath></a14:m><a:r><a:rPr lang="en-US" dirty="0"/><a:t> holds</a:t></a:r></a:p>', (6400000, 3500000, 4000000, 500000)) +
        "</mc:Choice><mc:Fallback>" + sp(10, "TextBox 9", None, para("So p=q holds"), (6400000, 3500000, 4000000, 500000)) + "</mc:Fallback></mc:AlternateContent>")
DECOR = '<a:extLst><a:ext uri="{C183D7F6-B498-43B3-948B-1728B52AA6E4}"><adec:decorative xmlns:adec="http://schemas.microsoft.com/office/drawing/2017/decorative" val="1"/></a:ext></a:extLst>'
slide(4, sp(2, "Title 1", ' type="title"', para("Growth")) + CHART + GRP + MATH + PIC(11, "Picture 10", "rId3", (11000000, 200000, 500000, 500000), "", DECOR), [("slideLayout", "../slideLayouts/slideLayout3.xml"), ("chart", "../charts/chart1.xml"), ("image", "../media/image2.png")])
D = "http://schemas.openxmlformats.org/drawingml/2006/diagram"
pt = "".join(f'<dgm:pt modelId="{i}"><dgm:prSet/><dgm:spPr/><dgm:t><a:bodyPr/><a:lstStyle/>{para(t)}</dgm:t></dgm:pt>' for i, t in enumerate(["Claim", "Reason", "Example"], 1))
part("ppt/diagrams/data1.xml", HEAD + f'<dgm:dataModel xmlns:dgm="{D}" xmlns:a="{A}"><dgm:ptLst>{pt}</dgm:ptLst><dgm:cxnLst/><dgm:bg/><dgm:whole/></dgm:dataModel>', "drawingml.diagramData")
part("ppt/diagrams/layout1.xml", HEAD + f'<dgm:layoutDef xmlns:dgm="{D}" xmlns:a="{A}" uniqueId="urn:microsoft.com/office/officeart/2005/8/layout/process1"><dgm:title val=""/><dgm:desc val=""/><dgm:catLst/><dgm:layoutNode name="Name0"/></dgm:layoutDef>', "drawingml.diagramLayout")
part("ppt/diagrams/quickStyle1.xml", HEAD + f'<dgm:styleDef xmlns:dgm="{D}" xmlns:a="{A}" uniqueId="urn:microsoft.com/office/officeart/2005/8/quickstyle/simple1"><dgm:title val=""/><dgm:desc val=""/><dgm:catLst/><dgm:styleLbl name="node1"><dgm:style><a:lnRef idx="2"><a:srgbClr val="000000"/></a:lnRef><a:fillRef idx="1"><a:srgbClr val="000000"/></a:fillRef><a:effectRef idx="0"><a:srgbClr val="000000"/></a:effectRef><a:fontRef idx="minor"/></dgm:style></dgm:styleLbl></dgm:styleDef>', "drawingml.diagramStyle")
part("ppt/diagrams/colors1.xml", HEAD + f'<dgm:colorsDef xmlns:dgm="{D}" xmlns:a="{A}" uniqueId="urn:microsoft.com/office/officeart/2005/8/colors/accent1_2"><dgm:title val=""/><dgm:desc val=""/><dgm:catLst/></dgm:colorsDef>', "drawingml.diagramColors")
ART = (f'<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="4" name="Diagram 3"/><p:cNvGraphicFramePr/><p:nvPr/></p:nvGraphicFramePr>{xfrm((838200, 1825625, 10000000, 3000000), "p:xfrm")}<a:graphic><a:graphicData uri="{D}"><dgm:relIds xmlns:dgm="{D}" r:dm="rId2" r:lo="rId3" r:qs="rId4" r:cs="rId5"/></a:graphicData></a:graphic></p:graphicFrame>')
slide(5, sp(2, "Title 1", ' type="title"', para("Parts of an argument")) + ART, [("slideLayout", "../slideLayouts/slideLayout4.xml"), ("diagramData", "../diagrams/data1.xml"), ("diagramLayout", "../diagrams/layout1.xml"), ("diagramQuickStyle", "../diagrams/quickStyle1.xml"), ("diagramColors", "../diagrams/colors1.xml")], attrs=' show="0"')

# ---- the presentation
P14 = 'xmlns:p14="http://schemas.microsoft.com/office/powerpoint/2010/main"'
sec = lambda name, g, ids: f'<p14:section name="{name}" id="{{{g}}}"><p14:sldIdLst>' + "".join(f'<p14:sldId id="{i}"/>' for i in ids) + "</p14:sldIdLst></p14:section>"
part("ppt/presentation.xml", HEAD + f'<p:presentation {NS} saveSubsetFonts="1"><p:sldMasterIdLst><p:sldMasterId id="2147483648" r:id="rId1"/></p:sldMasterIdLst><p:notesMasterIdLst><p:notesMasterId r:id="rId7"/></p:notesMasterIdLst><p:sldIdLst>' +
     "".join(f'<p:sldId id="{255 + n}" r:id="rId{n + 1}"/>' for n in range(1, 6)) + '</p:sldIdLst><p:sldSz cx="12192000" cy="6858000"/><p:notesSz cx="6858000" cy="9144000"/>'
     f'<p:custShowLst><p:custShow name="Short" id="0"><p:sldLst><p:sld r:id="rId2"/><p:sld r:id="rId3"/></p:sldLst></p:custShow></p:custShowLst><p:defaultTextStyle>{lvl(1, 0, 0, 1800, False)}</p:defaultTextStyle>'
     f'<p:extLst><p:ext uri="{{521415D9-36F7-43E2-AB2F-B90AF26B5E84}}"><p14:sectionLst {P14}>' + sec("Start", "11111111-1111-4111-8111-111111111111", [256, 257]) + sec("Results", "22222222-2222-4222-8222-222222222222", [258, 259, 260]) + "</p14:sectionLst></p:ext></p:extLst></p:presentation>",
     "presentationml.presentation.main", [("slideMaster", "slideMasters/slideMaster1.xml")] + [("slide", f"slides/slide{n}.xml") for n in range(1, 6)] + [("notesMaster", "notesMasters/notesMaster1.xml"), ("commentAuthors", "commentAuthors.xml"), ("presProps", "presProps.xml"), ("viewProps", "viewProps.xml"), ("theme", "theme/theme1.xml"), ("tableStyles", "tableStyles.xml")])
part("ppt/presProps.xml", HEAD + f"<p:presentationPr {NS}/>", "presentationml.presProps")
part("ppt/viewProps.xml", HEAD + f'<p:viewPr {NS}><p:outlineViewPr><p:cViewPr><p:scale><a:sx n="33" d="100"/><a:sy n="33" d="100"/></p:scale><p:origin x="0" y="0"/></p:cViewPr><p:sldLst><p:sld r:id="rId1" collapse="1"/><p:sld r:id="rId2" collapse="1"/></p:sldLst></p:outlineViewPr></p:viewPr>', "presentationml.viewProps", [("slide", "slides/slide2.xml"), ("slide", "slides/slide3.xml")])
part("ppt/tableStyles.xml", HEAD + f'<a:tblStyleLst xmlns:a="{A}" def="{{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}}"/>', "presentationml.tableStyles")
part("docProps/app.xml", HEAD + '<Properties xmlns="http://schemas.openxmlformats.org/officeDocument/2006/extended-properties"><Application>Microsoft Office PowerPoint</Application><Slides>5</Slides></Properties>', "extended-properties")
files["customXml/keep.bin"] = b"a part that nothing points to"
files["_rels/.rels"] = rels(("officeDocument", "ppt/presentation.xml"), ("extended-properties", "docProps/app.xml"))
content = (HEAD + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="png" ContentType="image/png"/><Default Extension="bin" ContentType="application/octet-stream"/><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
           f'<Default Extension="xml" ContentType="application/xml"/><Default Extension="xlsx" ContentType="{CT}spreadsheetml.sheet"/>' + "".join(f'<Override PartName="/{n}" ContentType="{t}"/>' for n, t in types) + "</Types>")
out = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
with zipfile.ZipFile(out / "powerpoint_sample.pptx", "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("[Content_Types].xml", content)
    for n, d in files.items():
        z.writestr(n, d)
(out / "picture.png").write_bytes(png(120, 80, (30, 140, 90)))
print("powerpoint_sample.pptx")
