// The design of a new presentation: a theme, a slide master with its layouts, a notes master.
#include "slides.h"

namespace pp {

static const char* kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";
static const char* kNs = "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"";
static const char* kRel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
static const char* kGroup = "<p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>";

static std::string Rels(const std::vector<std::pair<const char*, std::string>>& v) {
    std::string s = std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
    int i = 0;
    for (auto& r : v) s += "<Relationship Id=\"rId" + std::to_string(++i) + "\" Type=\"" + (r.first[0] == 'h' ? "" : kRel) + r.first + "\" Target=\"" + r.second + "\"/>";
    return s + "</Relationships>";
}

std::string NewTheme(const char* name) {
    std::string fonts;
    for (auto f : {"Deva", "Knda", "Beng", "Gujr", "Guru", "Orya", "Taml", "Telu", "Mlym"}) fonts += std::string("<a:font script=\"") + f + "\" typeface=\"Nirmala UI\"/>";
    std::string s = std::string(kHead) + "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"" + name + "\"><a:themeElements><a:clrScheme name=\"" + name + "\">";
    const Scheme& c = kSchemes[0];
    auto add = [&](const std::string& n, const std::string& v) { s += "<a:" + n + "><a:srgbClr val=\"" + v + "\"/></a:" + n + ">"; };
    add("dk1", c.dk1); add("lt1", c.lt1); add("dk2", c.dk2); add("lt2", c.lt2);
    for (int i = 0; i < 6; ++i) add("accent" + std::to_string(i + 1), c.accent[i]);
    add("hlink", "0563C1"); add("folHlink", "954F72");
    s += "</a:clrScheme><a:fontScheme name=\"" + std::string(name) + "\"><a:majorFont><a:latin typeface=\"Calibri\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/>" + fonts +
         "</a:majorFont><a:minorFont><a:latin typeface=\"Calibri\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/>" + fonts + "</a:minorFont></a:fontScheme><a:fmtScheme name=\"" + name + "\"><a:fillStyleLst>";
    std::string solid = "<a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill>", line;
    for (auto w : {"6350", "12700", "19050"}) line += std::string("<a:ln w=\"") + w + "\" cap=\"flat\" cmpd=\"sng\" algn=\"ctr\">" + solid + "<a:prstDash val=\"solid\"/><a:miter lim=\"800000\"/></a:ln>";
    std::string effect = "<a:effectStyle><a:effectLst/></a:effectStyle>";
    return s + solid + solid + solid + "</a:fillStyleLst><a:lnStyleLst>" + line + "</a:lnStyleLst><a:effectStyleLst>" + effect + effect + effect + "</a:effectStyleLst><a:bgFillStyleLst>" + solid + solid + solid +
           "</a:bgFillStyleLst></a:fmtScheme></a:themeElements><a:objectDefaults/><a:extraClrSchemeLst/></a:theme>";
}

struct Ph { const char *type, *name; int x, y, w, h; std::string idx, body, style; };  // places in 1/1000 of the slide
static const double kW = 12192, kH = 6858;

static std::string Holder(const Ph& p, int id, bool place, const std::string& text, const std::string& extra = "") {
    std::string s = "<p:sp><p:nvSpPr><p:cNvPr id=\"" + std::to_string(id) + "\" name=\"" + p.name + " " + std::to_string(id - 1) + "\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph" +
                    (p.type[0] ? std::string(" type=\"") + p.type + "\"" : "") + extra + (p.idx.empty() ? "" : " idx=\"" + p.idx + "\"") + "/></p:nvPr></p:nvSpPr><p:spPr>";
    if (place) s += "<a:xfrm><a:off x=\"" + std::to_string((long)(p.x * kW)) + "\" y=\"" + std::to_string((long)(p.y * kH)) + "\"/><a:ext cx=\"" + std::to_string((long)(p.w * kW)) + "\" cy=\"" + std::to_string((long)(p.h * kH)) + "\"/></a:xfrm>";
    return s + "</p:spPr><p:txBody><a:bodyPr" + (p.body.empty() ? "/>" : p.body) + "<a:lstStyle>" + p.style + "</a:lstStyle>" + text + "</p:txBody></p:sp>";
}
static std::string Levels(const char* first) {
    std::string s = std::string("<a:p><a:pPr lvl=\"0\"/><a:r><a:rPr lang=\"en-IN\"/><a:t>") + first + "</a:t></a:r></a:p>";
    const char* n[] = {"Second level", "Third level", "Fourth level", "Fifth level"};
    for (int i = 0; i < 4; ++i) s += "<a:p><a:pPr lvl=\"" + std::to_string(i + 1) + "\"/><a:r><a:rPr lang=\"en-IN\"/><a:t>" + n[i] + "</a:t></a:r></a:p>";
    return s;
}
static std::string Line(const char* t) { return std::string("<a:p><a:r><a:rPr lang=\"en-IN\"/><a:t>") + t + "</a:t></a:r></a:p>"; }
static std::string Feet(int id, bool master) {
    std::string small = "><a:normAutofit/></a:bodyPr>";
    auto st = [](const char* al) { return std::string("<a:lvl1pPr algn=\"") + al + "\"><a:defRPr sz=\"1400\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill></a:defRPr></a:lvl1pPr>"; };
    std::string mid = " vert=\"horz\" lIns=\"91440\" tIns=\"45720\" rIns=\"91440\" bIns=\"45720\" rtlCol=\"0\" anchor=\"ctr\"/>";
    Ph d{"dt", "Date Placeholder", 69, 927, 225, 53, master ? "2" : "10", master ? mid : "", master ? st("l") : ""};
    Ph f{"ftr", "Footer Placeholder", 331, 927, 338, 53, master ? "3" : "11", master ? mid : "", master ? st("ctr") : ""};
    Ph n{"sldNum", "Slide Number Placeholder", 706, 927, 225, 53, master ? "4" : "12", master ? mid : "", master ? st("r") : ""};
    std::string half = master ? " sz=\"half\"" : "", q = master ? " sz=\"quarter\"" : "";
    return Holder(d, id, master, "<a:p><a:endParaRPr lang=\"en-IN\"/></a:p>", half) + Holder(f, id + 1, master, "<a:p><a:endParaRPr lang=\"en-IN\"/></a:p>", q) +
           Holder(n, id + 2, master, "<a:p><a:fld id=\"{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}\" type=\"slidenum\"><a:rPr lang=\"en-IN\"/><a:t>\xE2\x80\xB9#\xE2\x80\xBA</a:t></a:fld><a:endParaRPr lang=\"en-IN\"/></a:p>", q);
}
static std::string Layout(const char* type, const char* name, const std::vector<Ph>& v) {
    std::string s = std::string(kHead) + "<p:sldLayout " + kNs + " type=\"" + type + "\" preserve=\"1\"><p:cSld name=\"" + name + "\"><p:spTree>" + kGroup;
    int id = 2;
    for (auto& p : v) {
        std::string t = p.type;
        bool title = t == "title" || t == "ctrTitle";
        s += Holder(p, id++, p.w > 0, title ? Line("Click to edit the title") : t == "subTitle" ? Line("Click to edit the subtitle") : t == "pic" ? Line("Picture") : t == "body" ? Line("Click to edit the text") : Levels("Click to edit the text"),
                    p.w > 0 && !title && t != "subTitle" ? " sz=\"half\"" : "");
    }
    return s + Feet(id, false) + "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>";
}

static std::string Style(int lvl, int mar, int ind, int size, bool bullet, const char* font, const char* color, int before) {
    std::string n = std::to_string(lvl);
    return "<a:lvl" + n + "pPr marL=\"" + std::to_string(mar) + "\" indent=\"" + std::to_string(ind) + "\" algn=\"l\" defTabSz=\"914400\" rtl=\"0\" eaLnBrk=\"1\" latinLnBrk=\"0\" hangingPunct=\"1\"><a:lnSpc><a:spcPct val=\"" + (bullet ? "95000" : "90000") + "\"/></a:lnSpc>" +
           "<a:spcBef>" + (before ? "<a:spcPts val=\"" + std::to_string(before) + "\"/>" : "<a:spcPct val=\"0\"/>") + "</a:spcBef>" + (bullet ? "<a:buFont typeface=\"Arial\"/><a:buChar char=\"\xE2\x80\xA2\"/>" : "<a:buNone/>") +
           "<a:defRPr sz=\"" + std::to_string(size) + "\" kern=\"1200\"><a:solidFill><a:schemeClr val=\"" + color + "\"/></a:solidFill><a:latin typeface=\"" + font + "-lt\"/><a:ea typeface=\"" + font + "-ea\"/><a:cs typeface=\"" + font + "-cs\"/></a:defRPr></a:lvl" + n + "pPr>";
}
static std::string Plain9(int size) {
    std::string s = "<a:defPPr><a:defRPr lang=\"en-US\"/></a:defPPr>";
    for (int i = 0; i < 9; ++i) {
        std::string n = std::to_string(i + 1);
        s += "<a:lvl" + n + "pPr marL=\"" + std::to_string(457200 * i) + "\" algn=\"l\" defTabSz=\"914400\" rtl=\"0\" eaLnBrk=\"1\" latinLnBrk=\"0\" hangingPunct=\"1\"><a:defRPr sz=\"" + std::to_string(size) +
             "\" kern=\"1200\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mn-lt\"/><a:ea typeface=\"+mn-ea\"/><a:cs typeface=\"+mn-cs\"/></a:defRPr></a:lvl" + n + "pPr>";
    }
    return s;
}
static const char* kMap = "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>";
static const char* kBg = "<p:bg><p:bgRef idx=\"1001\"><a:schemeClr val=\"bg1\"/></p:bgRef></p:bg>";

std::string NewNotesMaster() {
    std::string s = std::string(kHead) + "<p:notesMaster " + kNs + "><p:cSld>" + kBg + "<p:spTree>" + kGroup +
        "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Slide Image Placeholder 1\"/><p:cNvSpPr><a:spLocks noGrp=\"1\" noRot=\"1\" noChangeAspect=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"sldImg\" idx=\"2\"/></p:nvPr></p:nvSpPr><p:spPr>"
        "<a:xfrm><a:off x=\"685800\" y=\"1143000\"/><a:ext cx=\"5486400\" cy=\"3086100\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom><a:noFill/><a:ln w=\"12700\"><a:solidFill><a:prstClr val=\"black\"/></a:solidFill></a:ln></p:spPr></p:sp>"
        "<p:sp><p:nvSpPr><p:cNvPr id=\"3\" name=\"Notes Placeholder 2\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"body\" sz=\"quarter\" idx=\"3\"/></p:nvPr></p:nvSpPr><p:spPr>"
        "<a:xfrm><a:off x=\"685800\" y=\"4400550\"/><a:ext cx=\"5486400\" cy=\"3600450\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr><p:txBody><a:bodyPr vert=\"horz\" lIns=\"91440\" tIns=\"45720\" rIns=\"91440\" bIns=\"45720\" rtlCol=\"0\"/><a:lstStyle/>" +
        Levels("Click to edit the notes") + "</p:txBody></p:sp></p:spTree></p:cSld>" + kMap + "<p:notesStyle>";
    std::string n = Plain9(1200);
    return s + n.substr(n.find("<a:lvl1pPr")) + "</p:notesStyle></p:notesMaster>";
}

std::map<std::string, std::string> NewDeckParts() {
    std::map<std::string, std::string> p;
    std::string fit = "><a:normAutofit/></a:bodyPr>";
    auto big = [](int size, const char* al, bool bold = false) { return std::string("<a:lvl1pPr algn=\"") + al + "\"><a:defRPr sz=\"" + std::to_string(size) + "\"" + (bold ? " b=\"1\"" : "") + "/></a:lvl1pPr>"; };
    auto plain = [](int size, const char* al) { return std::string("<a:lvl1pPr marL=\"0\" indent=\"0\" algn=\"") + al + "\"><a:buNone/><a:defRPr sz=\"" + std::to_string(size) + "\"/></a:lvl1pPr>"; };
    Ph title{"title", "Title", 0, 0, 0, 0, "", "", ""};
    std::vector<std::string> l;
    l.push_back(Layout("title", "Title Slide", {{"ctrTitle", "Title", 100, 180, 800, 330, "", " anchor=\"b\"><a:normAutofit/></a:bodyPr>", big(5400, "ctr")}, {"subTitle", "Subtitle", 100, 530, 800, 240, "1", fit, plain(2800, "ctr")}}));
    l.push_back(Layout("obj", "Title and Content", {title, {"", "Content Placeholder", 0, 0, 0, 0, "1", "", ""}}));
    l.push_back(Layout("secHead", "Section Header", {{"title", "Title", 80, 250, 840, 330, "", " anchor=\"b\"><a:normAutofit/></a:bodyPr>", big(4800, "l")}, {"body", "Text Placeholder", 80, 600, 840, 220, "1", fit, plain(2400, "l")}}));
    l.push_back(Layout("twoObj", "Two Content", {title, {"", "Content Placeholder", 69, 266, 424, 634, "1", fit, ""}, {"", "Content Placeholder", 507, 266, 424, 634, "2", fit, ""}}));
    l.push_back(Layout("twoTxTwoObj", "Comparison", {title, {"body", "Text Placeholder", 69, 245, 424, 100, "1", " anchor=\"b\"><a:normAutofit/></a:bodyPr>", "<a:lvl1pPr marL=\"0\" indent=\"0\"><a:buNone/><a:defRPr sz=\"2400\" b=\"1\"/></a:lvl1pPr>"},
        {"", "Content Placeholder", 69, 350, 424, 550, "2", fit, ""}, {"body", "Text Placeholder", 507, 245, 424, 100, "3", " anchor=\"b\"><a:normAutofit/></a:bodyPr>", "<a:lvl1pPr marL=\"0\" indent=\"0\"><a:buNone/><a:defRPr sz=\"2400\" b=\"1\"/></a:lvl1pPr>"},
        {"", "Content Placeholder", 507, 350, 424, 550, "4", fit, ""}}));
    l.push_back(Layout("titleOnly", "Title Only", {title}));
    l.push_back(Layout("blank", "Blank", {}));
    l.push_back(Layout("picTx", "Picture with Caption", {{"title", "Title", 69, 60, 862, 110, "", " anchor=\"ctr\"><a:normAutofit/></a:bodyPr>", big(3600, "l")}, {"pic", "Picture Placeholder", 69, 185, 862, 600, "1", fit, plain(2400, "l")},
        {"body", "Text Placeholder", 69, 800, 862, 110, "2", fit, plain(2000, "l")}}));
    std::string ids, types;
    std::vector<std::pair<const char*, std::string>> mr;
    for (size_t i = 0; i < l.size(); ++i) {
        std::string n = std::to_string(i + 1);
        p["ppt/slideLayouts/slideLayout" + n + ".xml"] = l[i];
        p["ppt/slideLayouts/_rels/slideLayout" + n + ".xml.rels"] = Rels({{"slideMaster", "../slideMasters/slideMaster1.xml"}});
        ids += "<p:sldLayoutId id=\"" + std::to_string(2147483649u + i) + "\" r:id=\"rId" + n + "\"/>";
        types += "<Override PartName=\"/ppt/slideLayouts/slideLayout" + n + ".xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml\"/>";
        mr.push_back({"slideLayout", "../slideLayouts/slideLayout" + n + ".xml"});
    }
    mr.push_back({"theme", "../theme/theme1.xml"});
    p["ppt/slideMasters/_rels/slideMaster1.xml.rels"] = Rels(mr);
    std::string body;
    int sizes[] = {2800, 2400, 2000, 1800, 1800, 1800, 1800, 1800, 1800};
    for (int i = 0; i < 9; ++i) body += Style(i + 1, 285750 + 457200 * i, -285750, sizes[i], true, "+mn", "tx1", i ? 600 : 1000);
    std::string mid = " vert=\"horz\" lIns=\"91440\" tIns=\"45720\" rIns=\"91440\" bIns=\"45720\" rtlCol=\"0\"";
    p["ppt/slideMasters/slideMaster1.xml"] = std::string(kHead) + "<p:sldMaster " + kNs + "><p:cSld>" + kBg + "<p:spTree>" + kGroup +
        Holder({"title", "Title Placeholder", 69, 53, 862, 193, "", mid + " anchor=\"ctr\"><a:normAutofit/></a:bodyPr>", ""}, 2, true, Line("Click to edit the title")) +
        Holder({"body", "Text Placeholder", 69, 266, 862, 634, "1", mid + "><a:normAutofit/></a:bodyPr>", ""}, 3, true, Levels("Click to edit the text")) + Feet(4, true) + "</p:spTree></p:cSld>" + kMap +
        "<p:sldLayoutIdLst>" + ids + "</p:sldLayoutIdLst><p:txStyles><p:titleStyle>" + Style(1, 0, 0, 4400, false, "+mj", "tx2", 0) + "</p:titleStyle><p:bodyStyle>" + body + "</p:bodyStyle><p:otherStyle>" + Plain9(1800) + "</p:otherStyle></p:txStyles></p:sldMaster>";
    p["ppt/theme/theme1.xml"] = NewTheme("Accessible Office");
    p["ppt/presentation.xml"] = std::string(kHead) + "<p:presentation " + kNs + " saveSubsetFonts=\"1\"><p:sldMasterIdLst><p:sldMasterId id=\"2147483648\" r:id=\"rId1\"/></p:sldMasterIdLst><p:sldIdLst/><p:sldSz cx=\"12192000\" cy=\"6858000\"/>"
        "<p:notesSz cx=\"6858000\" cy=\"9144000\"/><p:defaultTextStyle>" + Plain9(1800) + "</p:defaultTextStyle></p:presentation>";
    p["ppt/_rels/presentation.xml.rels"] = Rels({{"slideMaster", "slideMasters/slideMaster1.xml"}, {"theme", "theme/theme1.xml"}, {"presProps", "presProps.xml"}, {"viewProps", "viewProps.xml"}, {"tableStyles", "tableStyles.xml"}});
    p["ppt/presProps.xml"] = std::string(kHead) + "<p:presentationPr " + kNs + "/>";
    p["ppt/viewProps.xml"] = std::string(kHead) + "<p:viewPr " + kNs + "/>";
    p["ppt/tableStyles.xml"] = std::string(kHead) + "<a:tblStyleLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" def=\"{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}\"/>";
    p["docProps/app.xml"] = std::string(kHead) + "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\"><Application>Accessible Office</Application></Properties>";
    p["_rels/.rels"] = Rels({{"officeDocument", "ppt/presentation.xml"}, {"extended-properties", "docProps/app.xml"}});
    p["[Content_Types].xml"] = std::string(kHead) + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/ppt/presentation.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml\"/>"
        "<Override PartName=\"/ppt/slideMasters/slideMaster1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml\"/>" + types +
        "<Override PartName=\"/ppt/theme/theme1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/><Override PartName=\"/ppt/presProps.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presProps+xml\"/>"
        "<Override PartName=\"/ppt/viewProps.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.viewProps+xml\"/><Override PartName=\"/ppt/tableStyles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.tableStyles+xml\"/>"
        "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/></Types>";
    return p;
}

}  // namespace pp
