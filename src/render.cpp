#include "ownedit.h"
#include "render.h"

#include <richedit.h>
#include <algorithm>

#include "chart.h"
#include "table.h"

#ifndef GT_RAWTEXT
#define GT_RAWTEXT 4
#endif

int HeadingHalfPts(int level, int normal) {
    static const int add[10] = {0, 12, 8, 4, 2, 0, 0, 0, 0, 0};
    return normal + (level >= 1 && level <= 9 ? add[level] : 0);
}

// ---------------------------------------------------------------- RTF writing
static std::string RtfText(const std::wstring& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'{' || c == L'}') { o += '\\'; o += (char)c; }
        else if (c == L'\t') o += "\\tab ";
        else if (c == L'\v' || c == L'\n') o += "\\line ";
        else if (c == L'\r' || (c < 32)) continue;
        else if (c < 128) o += (char)c;
        else { o += "\\u"; o += std::to_string((int)(short)c); o += '?'; }
    }
    return o;
}

static std::string RtfName(const std::wstring& s) {
    std::string o = RtfText(s);
    o.erase(std::remove(o.begin(), o.end(), ';'), o.end());
    return o;
}

namespace {
struct Writer {
    const Document& d;
    const Numbers& nums;
    const RenderOptions& o;
    RenderMap& map;
    std::vector<uint32_t> colors;
    std::string out;

    int ColorIndex(uint32_t rgb) {
        for (size_t i = 0; i < colors.size(); ++i) if (colors[i] == rgb) return (int)i + 1;
        colors.push_back(rgb);
        return (int)colors.size();
    }

    std::string ParaProps(const Para& p, bool intbl) {
        std::string s = "\\pard";
        if (intbl) s += "\\intbl";
        if (p.align == AL_CENTER) s += "\\qc";
        else if (p.align == AL_RIGHT) s += "\\qr";
        else if (p.align == AL_JUSTIFY) s += "\\qj";
        if (p.heading) s += "\\sb" + std::to_string(240 + p.heading) + "\\sa120\\keepn";
        else {
            int b = p.spBefore;
            if (b >= 241 && b <= 249) b = 240;
            if (b > 0) s += "\\sb" + std::to_string(b);
            if (p.spAfter > 0) s += "\\sa" + std::to_string(p.spAfter);
        }
        if (p.line > 0) s += "\\sl" + std::to_string(p.line) + "\\slmult1";
        if (p.list == LT_BULLET)
            s += "{\\pntext\\f1\\'B7\\tab}{\\*\\pn\\pnlvlblt\\pnf1\\pnindent360{\\pntxtb\\'B7}}\\fi-360\\li" +
                 std::to_string(720 * (p.listLevel + 1));
        else if (p.list == LT_NUMBER)
            s += "{\\*\\pn\\pnlvlbody\\pnf0\\pnindent360\\pnstart1\\pndec{\\pntxta.}}\\fi-360\\li" +
                 std::to_string(720 * (p.listLevel + 1));
        else if (p.indLeft || p.indFirst)
            s += "\\li" + std::to_string(p.indLeft) + "\\fi" + std::to_string(p.indFirst);
        return s + " ";
    }

    std::string CharProps(const Run& r, const Para& p) {
        std::string s;
        int hp = r.halfPts ? r.halfPts : (p.heading ? HeadingHalfPts(p.heading, o.halfPts) : o.halfPts);
        s += r.font >= 0 ? "\\f" + std::to_string(r.font + 2) : std::string("\\f0");
        s += "\\fs" + std::to_string(hp);
        if ((r.flags & RF_BOLD) || p.heading) s += "\\b";
        if (r.flags & RF_ITALIC) s += "\\i";
        if (r.flags & RF_UNDERLINE) s += "\\ul";
        if (r.flags & RF_STRIKE) s += "\\strike";
        if (r.flags & RF_SUPER) s += "\\super";
        else if (r.flags & RF_SUB) s += "\\sub";
        if (r.color != kAutoColor) s += "\\cf" + std::to_string(ColorIndex(r.color));
        return s;
    }

    std::string NoteText(int ref) {
        std::string s;
        const Note& n = d.notes[ref];
        for (size_t i = 0; i < n.paras.size(); ++i) {
            if (i) s += "\\par ";
            for (auto& r : n.paras[i].runs) if (r.kind == RK_TEXT) s += RtfText(r.text);
        }
        return s;
    }

    void Runs(const Para& p) {
        for (const Run& r : ShownRuns(p.runs, p.heading ? HeadingHalfPts(p.heading, o.halfPts) : o.halfPts)) {
            if (r.kind == RK_NOTE) {
                if (o.exportMode && o.noteMarks) {
                    out += "{\\super " + RtfText(MarkerText(d, r, nums)) + "}";
                    continue;
                }
                if (o.exportMode) {
                    bool en = r.ref >= 0 && r.ref < (int)d.notes.size() && d.notes[r.ref].endnote;
                    out += "{\\super\\chftn}{\\footnote" + std::string(en ? "\\ftnalt" : "") +
                           "\\pard\\plain\\fs20{\\super\\chftn} " + (r.ref >= 0 ? NoteText(r.ref) : "") + "}";
                    continue;
                }
                std::wstring m = MarkerText(d, r, nums);
                map.markers.push_back({m, RK_NOTE, r.ref});
                int hp = p.heading ? HeadingHalfPts(p.heading, o.halfPts) : o.halfPts;
                out += "{\\f0\\fs" + std::to_string(hp) + "\\super\\protect " + RtfText(m) + "}";
            } else if (r.kind == RK_OBJECT) {
                std::wstring m = MarkerText(d, r, nums);
                if (o.exportMode) {
                    if (r.ref >= 0 && r.ref < (int)d.objs.size() && r.ref < (int)nums.obj.size())
                        m = L"[" + ObjDescription(d, r.ref, nums.obj[r.ref]) + L"]";
                    out += "{\\f0\\fs" + std::to_string(o.halfPts) + " " + RtfText(m) + "}";
                    continue;
                }
                map.markers.push_back({m, RK_OBJECT, r.ref});
                out += "{\\f0\\fs" + std::to_string(o.halfPts) + "\\protect " + RtfText(m) + "}";
            } else if (!r.link.empty() && !o.exportMode) {
                map.links.push_back({r.text, r.link, r.flags, r.color});
                Run shown = r;
                shown.flags |= RF_UNDERLINE;
                shown.color = kLinkColor;
                out += "{" + CharProps(shown, p) + " " + RtfText(r.text) + "}";
            } else {
                out += "{" + CharProps(r, p) + " " + RtfText(r.text) + "}";
            }
        }
    }

    void Paragraph(const Para& p, bool intbl, const char* end) {
        out += ParaProps(p, intbl);
        Runs(p);
        out += end;
    }

    void TableRtf(const Table& t) {
        size_t cols = std::max<size_t>(1, t.Columns());
        int width = std::max(1440, d.page.width - d.page.left - d.page.right);
        int cw = width / (int)cols;
        // the editor shows every column of a merged cell; other programs get the merged cell
        bool merged = o.exportMode;
        std::vector<std::vector<CellRegion>> regions;
        if (merged) regions = AllRegions(t);
        for (size_t r = 0; r < t.rows.size(); ++r) {
            auto& row = t.rows[r];
            auto hidden = [&](size_t c) { return merged && c < regions[r].size() && regions[r][c].c1 != (int)c; };
            out += "\\trowd\\trgaph108\\trleft0";
            for (size_t c = 0; c < cols; ++c) {
                if (hidden(c)) continue;
                if (merged && c < regions[r].size() && regions[r][c].r2 > regions[r][c].r1)
                    out += regions[r][c].r1 == (int)r ? "\\clvmgf" : "\\clvmrg";
                size_t end = merged && c < regions[r].size() ? regions[r][c].c2 + 1 : c + 1;
                out += "\\clbrdrt\\brdrs\\brdrw10\\clbrdrl\\brdrs\\brdrw10\\clbrdrb\\brdrs\\brdrw10\\clbrdrr\\brdrs\\brdrw10\\cellx" +
                       std::to_string(cw * (int)end);
            }
            for (size_t c = 0; c < cols; ++c) {
                if (hidden(c)) continue;
                if (c >= row.size() || row[c].empty()) { out += "\\pard\\intbl\\cell "; continue; }
                for (size_t k = 0; k < row[c].size(); ++k)
                    Paragraph(row[c][k], true, k + 1 < row[c].size() ? "\\par\r\n" : "\\cell ");
            }
            out += "\\row\r\n";
        }
    }
};
}  // namespace

std::string RenderRtf(const Document& d, int b0, int b1, const Numbers& nums, const RenderOptions& o, RenderMap& map) {
    map = RenderMap();
    Writer w{d, nums, o, map, {}, {}};
    std::string body;
    w.out.reserve(64 * 1024);
    int page = d.PageCount() ? d.PageOfBlock(b0) : 0;
    for (int i = b0; i < b1; ++i) {
        if (o.exportMode && i > b0 && page + 1 < d.PageCount() && d.pageStart[page + 1] == i) {
            const Block& prev = d.blocks[i - 1];
            bool hard = d.blocks[i].First().brBefore ||
                        (!prev.isTable && (prev.p.brAfter || (!prev.p.sectPr.empty() && prev.p.sectNewPage)));
            if (hard || !o.onlyHardBreaks) w.out += "\\page\r\n";
            ++page;
        }
        const Block& b = d.blocks[i];
        if (b.isTable) w.TableRtf(b.t);
        else w.Paragraph(b.p, false, "\\par\r\n");
    }
    map.endsWithTable = b1 > b0 && d.blocks[b1 - 1].isTable;
    std::string head = "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1{\\fonttbl{\\f0\\fnil " + RtfName(o.font) +
                       ";}{\\f1\\fnil\\fcharset2 Symbol;}";
    for (size_t i = 0; i < d.fonts.size(); ++i)
        head += "{\\f" + std::to_string(i + 2) + "\\fnil " + RtfName(d.fonts[i]) + ";}";
    head += "}{\\colortbl;";
    for (uint32_t c : w.colors)
        head += "\\red" + std::to_string((c >> 16) & 0xFF) + "\\green" + std::to_string((c >> 8) & 0xFF) + "\\blue" +
                std::to_string(c & 0xFF) + ";";
    head += "}\\viewkind4\\uc1\\f0\\fs" + std::to_string(o.halfPts) + "\r\n";
    return head + w.out + "}";
}

// ---------------------------------------------------------------- streams
namespace {
struct InSrc { const std::string* s; size_t pos; };
DWORD CALLBACK InCb(DWORD_PTR cookie, LPBYTE buf, LONG cb, LONG* pcb) {
    auto* src = reinterpret_cast<InSrc*>(cookie);
    size_t n = std::min((size_t)cb, src->s->size() - src->pos);
    memcpy(buf, src->s->data() + src->pos, n);
    src->pos += n;
    *pcb = (LONG)n;
    return 0;
}
DWORD CALLBACK OutCb(DWORD_PTR cookie, LPBYTE buf, LONG cb, LONG* pcb) {
    reinterpret_cast<std::string*>(cookie)->append(reinterpret_cast<char*>(buf), cb);
    *pcb = cb;
    return 0;
}
}  // namespace

void StreamInRtf(HWND rich, const std::string& rtf, bool selection) {
    if (IsOwnEditor(rich)) { OwnStreamIn(rich, rtf, selection); return; }
    InSrc src{&rtf, 0};
    EDITSTREAM es{};
    es.dwCookie = (DWORD_PTR)&src;
    es.pfnCallback = InCb;
    SendMessageW(rich, EM_STREAMIN, SF_RTF | (selection ? SFF_SELECTION : 0), (LPARAM)&es);
}

std::string StreamOutRtf(HWND rich) {
    if (IsOwnEditor(rich)) return OwnStreamOut(rich);
    std::string out;
    EDITSTREAM es{};
    es.dwCookie = (DWORD_PTR)&out;
    es.pfnCallback = OutCb;
    SendMessageW(rich, EM_STREAMOUT, SF_RTF, (LPARAM)&es);
    return out;
}

// A page can be long (a table stays on one page), and a screen reader asks dozens of times for each key. So the text is taken from
// the editor again only when a message came that can have changed it.
static struct { HWND box = nullptr; unsigned long now = 1, kept = 0; int inside = 0; std::wstring t; } g_text;
unsigned long TextVersion() { return g_text.inside ? 0 : g_text.now; }
TextMayChange::TextMayChange(HWND box) { if (g_text.box != box) { g_text.box = box; g_text.kept = 0; } ++g_text.now; ++g_text.inside; }
TextMayChange::~TextMayChange() { ++g_text.now; --g_text.inside; }

static std::wstring ReadRaw(HWND rich);
std::wstring RawText(HWND rich) {
    if (rich != g_text.box || g_text.inside) return ReadRaw(rich);
    if (g_text.kept != g_text.now) { g_text.t = ReadRaw(rich); g_text.kept = g_text.now; }
    return g_text.t;
}
static std::wstring ReadRaw(HWND rich) {
    GETTEXTLENGTHEX gl{GTL_NUMCHARS | GTL_PRECISE, 1200};
    LONG len = (LONG)SendMessageW(rich, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
    for (LONG cap = len + 64;; cap *= 2) {
        std::wstring buf(cap, L'\0');
        GETTEXTEX gt{};
        gt.cb = (DWORD)(cap * sizeof(wchar_t));
        gt.flags = GT_RAWTEXT;
        gt.codepage = 1200;
        LONG got = (LONG)SendMessageW(rich, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)&buf[0]);
        if (got < cap - 1) { buf.resize(got); return buf; }
    }
}

// ---------------------------------------------------------------- reading back
static void Append(Para& p, Run r) {
    if (r.kind == RK_TEXT && r.text.empty()) return;
    if (r.kind == RK_TEXT && !p.runs.empty() && p.runs.back().kind == RK_TEXT && p.runs.back().ref == r.ref && SameFormat(p.runs.back(), r)) {
        p.runs.back().text += r.text;
        return;
    }
    p.runs.push_back(std::move(r));
}

// Is the text from here on made of links that are still to be found, one after another?
static bool LinksFill(const RenderMap& map, const std::vector<bool>& used, const std::wstring& t, size_t at) {
    std::vector<bool> u = used;
    while (at < t.size()) {
        size_t k = 0;
        while (k < map.links.size() && (u[k] || map.links[k].text.empty() || t.compare(at, map.links[k].text.size(), map.links[k].text) != 0)) ++k;
        if (k == map.links.size()) return false;
        u[k] = true;
        at += map.links[k].text.size();
    }
    return true;
}

std::vector<Block> ReadBack(HWND h, Document& d, const RenderMap& map, const RenderOptions& o) {
    std::wstring t = RawText(h);
    const LONG n = (LONG)t.size();
    std::vector<bool> linkUsed(map.links.size(), false);
    std::vector<bool> markUsed(map.markers.size(), false);
    const DWORD need = CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_SUPERSCRIPT | CFM_SIZE | CFM_FACE |
                       CFM_COLOR | CFM_PROTECTED;
    auto get = [&](LONG a, LONG b, CHARFORMAT2W& cf) {
        CHARRANGE cr{a, b};
        SendMessageW(h, EM_EXSETSEL, 0, (LPARAM)&cr);
        cf = CHARFORMAT2W();
        cf.cbSize = sizeof(cf);
        SendMessageW(h, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        return (cf.dwMask & need) == need;
    };
    auto readPara = [&](LONG s, LONG e) {
        Para p;
        CHARRANGE cr{s, s};
        SendMessageW(h, EM_EXSETSEL, 0, (LPARAM)&cr);
        PARAFORMAT2 pf{};
        pf.cbSize = sizeof(pf);
        SendMessageW(h, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
        if (pf.wAlignment == PFA_CENTER) p.align = AL_CENTER;
        else if (pf.wAlignment == PFA_RIGHT) p.align = AL_RIGHT;
        else if (pf.wAlignment == PFA_JUSTIFY) p.align = AL_JUSTIFY;
        if (pf.dySpaceBefore >= 241 && pf.dySpaceBefore <= 249) p.heading = (uint8_t)(pf.dySpaceBefore - 240);
        else {
            p.spBefore = pf.dySpaceBefore;
            p.spAfter = pf.dySpaceAfter;
        }
        if (pf.bLineSpacingRule == 5 && pf.dyLineSpacing > 0) p.line = pf.dyLineSpacing * 12;
        if (pf.wNumbering) {
            p.list = pf.wNumbering == PFN_BULLET ? LT_BULLET : LT_NUMBER;
            int lvl = (pf.dxStartIndent + pf.dxOffset + 360) / 720 - 1;
            p.listLevel = (uint8_t)std::min(8, std::max(0, lvl));
        } else {
            p.indLeft = pf.dxStartIndent + pf.dxOffset;
            p.indFirst = -pf.dxOffset;
        }
        int defaultSize = p.heading ? HeadingHalfPts(p.heading, o.halfPts) : o.halfPts;
        LONG a = s;
        while (a < e) {
            CHARFORMAT2W cf, tmp;
            get(a, a + 1, cf);
            LONG good = a + 1;
            while (good < e) {
                LONG tryEnd = std::min(e, a + 2 * (good - a));
                if (get(a, tryEnd, tmp)) { good = tryEnd; continue; }
                LONG lo = good, hi = tryEnd;
                while (hi - lo > 1) {
                    LONG mid = lo + (hi - lo) / 2;
                    if (get(a, mid, tmp)) lo = mid; else hi = mid;
                }
                good = lo;
                break;
            }
            std::wstring text = t.substr(a, good - a);
            text.erase(std::remove(text.begin(), text.end(), (wchar_t)0xFFFC), text.end());
            a = good;
            Run r;
            if (cf.dwEffects & CFE_BOLD) r.flags |= RF_BOLD;
            if (cf.dwEffects & CFE_ITALIC) r.flags |= RF_ITALIC;
            if (cf.dwEffects & CFE_UNDERLINE) r.flags |= RF_UNDERLINE;
            if (cf.dwEffects & CFE_STRIKEOUT) r.flags |= RF_STRIKE;
            if (cf.dwEffects & CFE_SUPERSCRIPT) r.flags |= RF_SUPER;
            else if (cf.dwEffects & CFE_SUBSCRIPT) r.flags |= RF_SUB;
            if (p.heading) r.flags &= (uint8_t)~RF_BOLD;
            int hp = cf.yHeight / 10;
            r.halfPts = (uint16_t)(hp == defaultSize ? 0 : hp);
            r.font = _wcsicmp(cf.szFaceName, o.font.c_str()) == 0 ? -1 : (int16_t)d.FontIndex(cf.szFaceName);
            if (!(cf.dwEffects & CFE_AUTOCOLOR)) {
                COLORREF c = cf.crTextColor;
                r.color = ((uint32_t)GetRValue(c) << 16) | ((uint32_t)GetGValue(c) << 8) | GetBValue(c);
            }
            if (cf.dwEffects & CFE_PROTECTED) {
                // markers for notes and objects: "[...]" tokens
                size_t i = 0;
                while (i < text.size()) {
                    size_t open = text.find(L'[', i);
                    if (open != i || open == std::wstring::npos) {
                        Run plain = r;
                        plain.text = text.substr(i, open == std::wstring::npos ? std::wstring::npos : open - i);
                        Append(p, plain);
                        if (open == std::wstring::npos) break;
                        i = open;
                    }
                    size_t close = text.find(L']', i);
                    if (close == std::wstring::npos) close = text.size() - 1;
                    std::wstring tok = text.substr(i, close - i + 1);
                    int found = -1;
                    for (size_t m = 0; m < map.markers.size(); ++m)
                        if (!markUsed[m] && map.markers[m].text == tok) { found = (int)m; break; }
                    if (found < 0)
                        for (size_t m = 0; m < map.markers.size(); ++m)
                            if (map.markers[m].text == tok) { found = (int)m; break; }
                    if (found >= 0) {
                        markUsed[found] = true;
                        Run mr;
                        mr.kind = map.markers[found].kind;
                        mr.ref = map.markers[found].ref;
                        p.runs.push_back(mr);
                    } else {
                        Run plain = r;
                        plain.text = tok;
                        Append(p, plain);
                    }
                    i = close + 1;
                }
                continue;
            }
            if (r.color == kLinkColor && (r.flags & RF_UNDERLINE)) {
                // two links next to each other come back as one piece
                size_t done = 0;
                for (bool more = true; more && done < text.size();) {
                    more = false;
                    for (size_t k = 0; k < map.links.size(); ++k) {
                        const std::wstring& lt = map.links[k].text;
                        if (linkUsed[k] || lt.empty() || (done ? text.compare(done, lt.size(), lt) != 0 : lt != text && (lt.size() >= text.size() || text.compare(0, lt.size(), lt) != 0 || !LinksFill(map, linkUsed, text, 0)))) continue;
                        linkUsed[k] = true;
                        Run n = r;
                        n.link = map.links[k].url;
                        n.flags = map.links[k].flags;
                        n.color = map.links[k].color;
                        n.text = lt;
                        Append(p, n);
                        done += lt.size();
                        more = true;
                        break;
                    }
                }
                if (done >= text.size()) continue;
                text.erase(0, done);
            }
            r.text = text;
            Append(p, r);
        }
        return p;
    };

    std::vector<Block> out;
    LONG pos = 0;
    while (pos <= n) {
        if (pos < n && t[pos] == 0xFFF9) {
            Block b;
            b.isTable = true;
            while (pos < n && t[pos] == 0xFFF9) {
                pos += 2;
                std::vector<std::vector<Para>> row;
                while (pos < n && t[pos] != 0xFFFB) {
                    size_t ce = t.find((wchar_t)0x0007, pos);
                    LONG cend = ce == std::wstring::npos ? n : (LONG)ce;
                    std::vector<Para> cell;
                    LONG s = pos;
                    for (;;) {
                        size_t pe = t.find(L'\r', s);
                        LONG pend = (pe == std::wstring::npos || (LONG)pe > cend) ? cend : (LONG)pe;
                        cell.push_back(readPara(s, pend));
                        if (pend >= cend) break;
                        s = pend + 1;
                    }
                    row.push_back(std::move(cell));
                    pos = cend + 1;
                }
                pos += 2;
                if (row.empty()) row.emplace_back(1);
                b.t.rows.push_back(std::move(row));
            }
            out.push_back(std::move(b));
            continue;
        }
        size_t pe = t.find(L'\r', pos);
        LONG pend = pe == std::wstring::npos ? n : (LONG)pe;
        Block b;
        b.p = readPara(pos, pend);
        out.push_back(std::move(b));
        if (pend >= n) break;
        pos = pend + 1;
    }
    if (map.endsWithTable && out.size() >= 2 && !out.back().isTable && !out.back().p.HasContent() &&
        out[out.size() - 2].isTable)
        out.pop_back();
    if (out.empty()) out.emplace_back();
    return out;
}

// ---------------------------------------------------------------- comparing
static bool SameRun(const Run& a, const Run& b, int def) {
    if (a.kind != b.kind) return false;
    if (a.kind != RK_TEXT) return a.ref == b.ref;
    if (a.text != b.text) return false;
    int ha = a.halfPts == def ? 0 : a.halfPts, hb = b.halfPts == def ? 0 : b.halfPts;
    return ha == hb && a.flags == b.flags && a.font == b.font && a.color == b.color && a.link == b.link;
}

static bool SamePara(const Para& a, const Para& b, int normal) {
    if (a.heading != b.heading || a.align != b.align || a.list != b.list || a.line != b.line) return false;
    if (a.list != LT_NONE) { if (a.listLevel != b.listLevel) return false; }
    else if (a.indLeft != b.indLeft || a.indFirst != b.indFirst) return false;
    if (!a.heading) {
        auto nb = [](int v) { return (v >= 241 && v <= 249) ? 240 : v; };
        if (nb(a.spBefore) != nb(b.spBefore) || a.spAfter != b.spAfter) return false;
    }
    int def = a.heading ? HeadingHalfPts(a.heading, normal) : normal;
    auto same = [&](const std::vector<Run>& x, const std::vector<Run>& y) {
        if (x.size() != y.size()) return false;
        for (size_t i = 0; i < x.size(); ++i) if (!SameRun(x[i], y[i], def)) return false;
        return true;
    };
    return same(a.runs, b.runs) || same(ShownRuns(a.runs, def), ShownRuns(b.runs, def));
}

bool SameCell(const std::vector<Para>& a, const std::vector<Para>& b, int normal) {
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); ++k) if (!SamePara(a[k], b[k], normal)) return false;
    return true;
}

bool SameBlock(const Block& a, const Block& b, int normal) {
    if (a.isTable != b.isTable) return false;
    if (!a.isTable) return SamePara(a.p, b.p, normal);
    if (a.t.rows.size() != b.t.rows.size()) return false;
    size_t cols = a.t.Columns();
    if (cols != b.t.Columns()) return false;
    for (size_t r = 0; r < a.t.rows.size(); ++r) {
        for (size_t c = 0; c < cols; ++c) {
            static const std::vector<Para> one(1);
            const auto& ca = c < a.t.rows[r].size() ? a.t.rows[r][c] : one;
            const auto& cb = c < b.t.rows[r].size() ? b.t.rows[r][c] : one;
            if (ca.size() != cb.size()) return false;
            for (size_t k = 0; k < ca.size(); ++k) if (!SamePara(ca[k], cb[k], normal)) return false;
        }
    }
    return true;
}

std::wstring PlainBlockText(const Document& d, const Block& b, const Numbers& n) {
    auto para = [&](const Para& p) {
        std::wstring s;
        for (auto& r : p.runs) s += r.kind == RK_TEXT ? r.text : MarkerText(d, r, n);
        return s;
    };
    if (!b.isTable) return para(b.p);
    std::wstring s;
    for (size_t r = 0; r < b.t.rows.size(); ++r) {
        if (r) s += L"\r\n";
        for (size_t c = 0; c < b.t.rows[r].size(); ++c) {
            if (c) s += L"\t";
            for (size_t k = 0; k < b.t.rows[r][c].size(); ++k) {
                if (k) s += L" ";
                s += para(b.t.rows[r][c][k]);
            }
        }
    }
    return s;
}
