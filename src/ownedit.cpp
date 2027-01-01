#include "ownedit.h"

#include <richedit.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "textacc.h"
#include "xml.h"

namespace {

const wchar_t kRow = 0xFFF9, kCell = 0x0007, kRowEnd = 0xFFFB;  // as the Rich Edit marks a table
const wchar_t kHidden = 0x200B;                                  // shown for the marks of a row

struct Look {  // character format
    DWORD effects = CFE_AUTOCOLOR;
    LONG height = 240;  // twips
    COLORREF color = 0;
    std::wstring face;
    bool operator==(const Look& o) const {
        return effects == o.effects && height == o.height && color == o.color && face == o.face;
    }
};
struct Shape {  // paragraph format
    WORD align = PFA_LEFT, numbering = 0;
    LONG start = 0, offset = 0, before = 0, after = 0, line = 0;
    BYTE rule = 0;
    bool operator==(const Shape& o) const {
        return align == o.align && numbering == o.numbering && start == o.start && offset == o.offset && before == o.before &&
               after == o.after && line == o.line && rule == o.rule;
    }
};

struct Text {
    std::wstring s;               // paragraphs end with \r, cells with U+0007, a row is U+FFF9 \r ... U+FFFB \r
    std::vector<uint16_t> look;   // of each character
    std::vector<uint16_t> shape;  // of each character that ends a paragraph (\r, U+0007); one more for the last
    Text() : shape(1, 0) {}
    void Insert(size_t at, const Text& t) {
        s.insert(at, t.s);
        look.insert(look.begin() + at, t.look.begin(), t.look.end());
        shape.insert(shape.begin() + at, t.shape.begin(), t.shape.end() - 1);
    }
    void Erase(size_t a, size_t b) {
        s.erase(a, b - a);
        look.erase(look.begin() + a, look.begin() + b);
        shape.erase(shape.begin() + a, shape.begin() + b);
    }
    void Add(wchar_t c, uint16_t l, uint16_t p) {
        s += c;
        look.push_back(l);
        shape.back() = p;
        shape.push_back(0);
    }
};

struct Snap { Text t; LONG a, b; };

struct Editor {
    HWND h = nullptr;
    WNDPROC base = nullptr;
    Text t;
    std::vector<Look> looks{Look()};
    std::vector<Shape> shapes{Shape()};
    std::vector<LONG> at;      // place of each character in the edit box (one more for the end)
    std::wstring shown;
    std::vector<Snap> undo, redo;
    bool typing = false;       // the last step was typing; more typing joins it
    LONG typedTo = -1;
    int next = -1;             // format of the text typed next (Ctrl+B without a selection)
    LONG nextAt = -1;
    bool modified = false, inside = false, dropTab = false;
    bool group = false, grouped = false;  // several changes that are one step of undo
    DWORD events = 0;
    LONG selA = 0, selB = 0;   // as last told to the parent
    HFONT font = nullptr;
    int zoom = 100;
    std::wstring baseFace = L"Nirmala UI";
    LONG baseHeight = 240;

    uint16_t LookOf(const Look& l) {
        for (size_t i = 0; i < looks.size(); ++i) if (looks[i] == l) return (uint16_t)i;
        if (looks.size() > 65000) return 0;
        looks.push_back(l);
        return (uint16_t)(looks.size() - 1);
    }
    uint16_t ShapeOf(const Shape& p) {
        for (size_t i = 0; i < shapes.size(); ++i) if (shapes[i] == p) return (uint16_t)i;
        if (shapes.size() > 65000) return 0;
        shapes.push_back(p);
        return (uint16_t)(shapes.size() - 1);
    }
    LONG Size() const { return (LONG)t.s.size(); }
    LRESULT Base(UINT m, WPARAM w = 0, LPARAM l = 0) { return CallWindowProcW(base, h, m, w, l); }

    // ------------------------------------------------------------ the text and the edit box
    void Shown(std::wstring& d, std::vector<LONG>& p) const {
        d.clear();
        p.clear();
        d.reserve(t.s.size() + 64);
        p.reserve(t.s.size() + 1);
        for (size_t i = 0; i < t.s.size(); ++i) {
            p.push_back((LONG)d.size());
            wchar_t c = t.s[i];
            if (c == kRow || c == kRowEnd) d += kHidden;
            else if (c == L'\r' && i && t.s[i - 1] == kRow) d += kHidden;
            else if (c == L'\r' || c == L'\v') d += L"\r\n";
            else if (c == kCell) d += L'\t';
            else if (c == L'\f' || !c) d += L' ';
            else d += c;
        }
        p.push_back((LONG)d.size());
    }
    LONG ToBox(LONG c) const { return at.empty() ? 0 : at[std::max<LONG>(0, std::min<LONG>(c, (LONG)at.size() - 1))]; }
    LONG FromBox(LONG x) const {
        if (at.empty()) return 0;
        size_t i = std::upper_bound(at.begin(), at.end(), x) - at.begin();
        return i ? (LONG)i - 1 : 0;
    }
    void Sel(LONG& a, LONG& b) {
        DWORD x = 0, y = 0;
        Base(EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
        a = FromBox((LONG)x);
        b = FromBox((LONG)y);
    }
    // A selection over more than one row of a table takes whole rows, as in the Rich Edit.
    void WholeRows(LONG& a, LONG& b) const {
        LONG n = Size();
        a = std::max<LONG>(0, std::min(a, n));
        b = std::max(a, std::min(b, n));
        if (t.s.find(kRowEnd, a) >= (size_t)b) return;
        for (LONG i = a; i-- > 0 && t.s[i] != kRowEnd;) if (t.s[i] == kRow) { a = i; break; }
        for (LONG i = b; i-- > 0 && t.s[i] != kRowEnd;) if (t.s[i] == kRow) {
            size_t e = t.s.find(kRowEnd, b);
            if (e != std::wstring::npos) b = std::min<LONG>((LONG)e + 2, n);
            break;
        }
    }
    void SetSel(LONG a, LONG b) {
        if (b < 0 || b > Size()) b = Size();
        if (a < 0) a = b;
        a = std::min(a, Size());
        Base(EM_SETSEL, ToBox(a), ToBox(b));
    }
    void Refresh(LONG a, LONG b) {
        std::wstring d;
        Shown(d, at);
        inside = true;
        if (d != shown) {
            // only the part that changed goes to the box, so it does not jump and the screen reader is not disturbed
            size_t pre = 0, suf = 0, n = std::min(d.size(), shown.size());
            while (pre < n && d[pre] == shown[pre]) ++pre;
            while (suf < n - pre && d[d.size() - 1 - suf] == shown[shown.size() - 1 - suf]) ++suf;
            auto splits = [](const std::wstring& x, size_t k) { return k && k < x.size() && x[k] == L'\n' && x[k - 1] == L'\r'; };
            while (pre && (splits(d, pre) || splits(shown, pre))) --pre;
            while (suf && (splits(d, d.size() - suf) || splits(shown, shown.size() - suf))) --suf;
            if (pre + suf < shown.size() / 2) {
                Base(WM_SETTEXT, 0, (LPARAM)d.c_str());
            } else {
                Base(EM_SETSEL, pre, (LPARAM)(shown.size() - suf));
                std::wstring mid = d.substr(pre, d.size() - suf - pre);
                Base(EM_REPLACESEL, FALSE, (LPARAM)mid.c_str());
            }
            shown = d;
        }
        SetSel(a, b);
        Base(EM_SCROLLCARET);
        Base(EM_EMPTYUNDOBUFFER);
        Base(EM_SETMODIFY, FALSE);
        inside = false;
    }

    // ------------------------------------------------------------ undo
    void Keep(LONG a, LONG b, bool type) {
        if (group) { if (grouped) return; grouped = true; }
        if (!(type && typing && a == b && a == typedTo && !undo.empty())) {
            undo.push_back({t, a, b});
            if (undo.size() > 200) undo.erase(undo.begin());
        }
        redo.clear();
        typing = type;
    }
    bool Step(std::vector<Snap>& from, std::vector<Snap>& to) {
        if (from.empty()) return false;
        LONG a, b;
        Sel(a, b);
        to.push_back({t, a, b});
        Snap s = std::move(from.back());
        from.pop_back();
        t = std::move(s.t);
        typing = false;
        next = -1;
        Refresh(s.a, s.b);
        Changed();
        return true;
    }

    // ------------------------------------------------------------ telling the window
    void Changed() {
        modified = true;
        if (events & ENM_CHANGE) SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), EN_CHANGE), (LPARAM)h);
    }
    void TellSel() {
        LONG a, b;
        Sel(a, b);
        if (a == selA && b == selB) return;
        selA = a;
        selB = b;
        if (!(events & ENM_SELCHANGE)) return;
        SELCHANGE sc{};
        sc.nmhdr.hwndFrom = h;
        sc.nmhdr.idFrom = GetDlgCtrlID(h);
        sc.nmhdr.code = EN_SELCHANGE;
        sc.chrg = {a, b};
        SendMessageW(GetParent(h), WM_NOTIFY, sc.nmhdr.idFrom, (LPARAM)&sc);
    }
    bool Allowed(LONG a, LONG b) {
        bool prot = false;
        if (a == b) prot = a > 0 && a < Size() && (looks[t.look[a - 1]].effects & CFE_PROTECTED) && (looks[t.look[a]].effects & CFE_PROTECTED);
        for (LONG i = a; i < b && !prot; ++i) prot = (looks[t.look[i]].effects & CFE_PROTECTED) != 0;
        if (!prot || !(events & ENM_PROTECTED)) return true;
        ENPROTECTED ep{};
        ep.nmhdr.hwndFrom = h;
        ep.nmhdr.idFrom = GetDlgCtrlID(h);
        ep.nmhdr.code = EN_PROTECTED;
        ep.msg = WM_CHAR;
        ep.chrg = {a, b};
        return SendMessageW(GetParent(h), WM_NOTIFY, ep.nmhdr.idFrom, (LPARAM)&ep) == 0;
    }

    // ------------------------------------------------------------ tables
    bool Mark(LONG i) const {  // a character that belongs to the table, not to its text
        if (i < 0 || i >= Size()) return false;
        wchar_t c = t.s[i];
        return c == kRow || c == kRowEnd || c == kCell || (c == L'\r' && i && (t.s[i - 1] == kRow || t.s[i - 1] == kRowEnd));
    }
    // A caret can stand in the text of a paragraph or cell, and at the end of a cell. Moving back goes to
    // the place before, else after.
    LONG Place(LONG c, bool back) const {
        for (int guard = 0; guard < 8; ++guard) {
            bool row = c < Size() && t.s[c] == kRow, inRow = c > 0 && t.s[c - 1] == kRow;
            bool end = c < Size() && t.s[c] == kRowEnd, inEnd = c > 0 && t.s[c - 1] == kRowEnd;
            if (row || inRow) {
                LONG first = row ? c : c - 1;
                if (back && first > 0) c = first - 1; else return first + 2;
            } else if (end || inEnd) {
                LONG e = end ? c : c - 1;
                if (back) return e - 1;
                c = e + 2;
                if (c >= Size() || t.s[c] != kRow) return std::min(c, Size());
            } else return c;
        }
        return c;
    }
    bool InTable(LONG c) const {
        for (LONG i = std::min(c, Size()) - 1; i >= 0; --i) {
            if (t.s[i] == kRowEnd) return false;
            if (t.s[i] == kRow) return true;
        }
        return false;
    }

    // ------------------------------------------------------------ changing the text
    uint16_t LookAt(LONG a) const {  // of text typed at a: like the text before it in its paragraph
        if (next >= 0 && nextAt == a) return (uint16_t)next;
        uint16_t l = 0;
        if (a > 0 && t.s[a - 1] != L'\r' && t.s[a - 1] != kCell) l = t.look[a - 1];
        else if (a < Size()) l = t.look[a];
        else if (a > 0) l = t.look[a - 1];
        return l;
    }
    uint16_t Unprotected(uint16_t l) {
        Look k = looks[l];
        if (!(k.effects & CFE_PROTECTED)) return l;
        k.effects &= ~(DWORD)(CFE_PROTECTED | CFE_SUPERSCRIPT);
        return LookOf(k);
    }
    LONG ParaEnd(LONG c) const { while (c < Size() && t.s[c] != L'\r' && t.s[c] != kCell) ++c; return c; }

    // [a, b) becomes n. False when that would break a table or a mark; nothing is changed then.
    bool Change(LONG a, LONG b, Text n, bool type, LONG* caret = nullptr) {
        if (a == b) {
            // between the marks of a row: into its nearest cell
            if (a < Size() && t.s[a] == kRow) a = b = a + 2;
            else if (a > 0 && t.s[a - 1] == kRow) a = b = a + 1;
            else if (a < Size() && t.s[a] == kRowEnd) a = b = a - 1;
            else if (a > 0 && t.s[a - 1] == kRowEnd) a = b = a - 2;
        }
        if (!Allowed(a, b)) return false;
        bool newRows = n.s.find(kRow) != std::wstring::npos;
        if (newRows && InTable(a)) return false;  // no table in a table
        LONG sa = selA, sb = selB;
        // marks in the range: whole rows can go; else only the text between them goes
        bool marks = false, whole = true;
        int depth = 0;
        for (LONG i = a; i < b; ++i) {
            marks |= Mark(i);
            if (t.s[i] == kRow) ++depth;
            if (t.s[i] == kRowEnd && --depth < 0) whole = false;
        }
        if (depth || (b > a && t.s[b - 1] == kRowEnd) || (a > 0 && t.s[a - 1] == kRow) || (marks && InTable(a))) whole = false;
        Text old;
        if (marks && !whole) {
            bool any = false;
            for (LONG i = a; i < b; ++i) any |= !Mark(i);
            if (!any && n.s.empty()) return false;
            old = t;
            std::vector<uint16_t> keepShape = t.shape;
            for (LONG i = b - 1; i >= a; --i) if (!Mark(i)) t.Erase(i, i + 1);
            LONG c = a;
            if (c < Size() && (t.s[c] == kRow || t.s[c] == kRowEnd || (c && (t.s[c - 1] == kRow || t.s[c - 1] == kRowEnd)))) c = Place(c, false);
            if (!n.s.empty() && !newRows) { Fit(n, c); t.Insert(c, n); }
            a = c;
        } else {
            // a table begins a paragraph of its own: the end of the text before it stays
            if (b < Size() && t.s[b] == kRow && n.s.empty() && a > 0 && t.s[a - 1] != L'\r') {
                if (b == a + 1) return false;
                --b;
            }
            old = t;
            uint16_t mine = t.shape[ParaEnd(a)];
            bool startOfPara = a == 0 || t.s[a - 1] == L'\r' || t.s[a - 1] == kCell;
            t.Erase(a, b);
            Fit(n, a);
            if (!startOfPara) {
                size_t e = 0;
                while (e < n.s.size() && n.s[e] != L'\r' && n.s[e] != kCell) ++e;
                if (e < n.s.size()) n.shape[e] = mine;      // the first part of a divided paragraph stays as it was
                else t.shape[ParaEnd(a)] = mine;             // two paragraphs become one like the first
            }
            t.Insert(a, n);
        }
        Text now = std::move(t);
        t = std::move(old);
        Keep(sa, sb, type);
        t = std::move(now);
        LONG c = a + (LONG)n.s.size();
        if (newRows || type) next = -1;
        if (type) typedTo = c;
        Refresh(c, c);
        if (caret) *caret = c;
        Changed();
        return true;
    }
    // Paragraph formats for new text that has none of its own (0xFFFF).
    void Fit(Text& n, LONG a) {
        uint16_t p = t.shape[ParaEnd(std::min(a, Size()))];
        for (auto& x : n.shape) if (x == 0xFFFF) x = p;
    }
    Text Plain(const std::wstring& x, LONG a, LONG b) {
        Text n;
        uint16_t l = a < b ? t.look[a] : LookAt(a);
        l = Unprotected(l);
        for (size_t i = 0; i < x.size(); ++i) {
            wchar_t c = x[i];
            if (c == L'\n' && i && x[i - 1] == L'\r') continue;
            if (c == L'\n') c = L'\r';
            if (c == kRow || c == kRowEnd || c == kCell || c == kHidden || (c < 32 && c != L'\r' && c != L'\t' && c != L'\v')) continue;
            n.Add(c, l, 0xFFFF);
        }
        n.shape.back() = 0xFFFF;
        return n;
    }
    bool Replace(const std::wstring& x, bool type = false) {
        LONG a, b;
        Sel(a, b);
        if (a == b && x.empty()) return true;
        return Change(a, b, Plain(x, a, b), type);
    }

    // The edit box changed its text by itself (typing, an input method, its own menu).
    void Take() {
        if (inside) return;
        int len = (int)Base(WM_GETTEXTLENGTH);
        std::wstring d(len + 1, L'\0');
        d.resize((size_t)Base(WM_GETTEXT, len + 1, (LPARAM)&d[0]));
        if (d == shown) { Base(EM_SETMODIFY, FALSE); return; }
        size_t pre = 0, suf = 0, n = std::min(d.size(), shown.size());
        DWORD x = 0, y = 0;
        Base(EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
        // what follows the caret did not change: this tells "aa" typed in "aaa" from the others
        size_t after = d.size() - std::min<size_t>(d.size(), y);
        while (suf < n && suf < after && d[d.size() - 1 - suf] == shown[shown.size() - 1 - suf]) ++suf;
        while (pre < n - suf && d[pre] == shown[pre]) ++pre;
        while (suf < n - pre && d[d.size() - 1 - suf] == shown[shown.size() - 1 - suf]) ++suf;
        LONG a = FromBox((LONG)pre);
        LONG endBox = (LONG)(shown.size() - suf);
        LONG b = FromBox(endBox);
        if (ToBox(b) < endBox) ++b;
        if (b < a) b = a;
        // the whole characters around the change, when it began inside "\r\n"
        size_t dA = ToBox(a), dB = d.size() - (shown.size() - ToBox(b));
        std::wstring in = d.substr(dA, dB > dA ? dB - dA : 0);
        bool type = in.size() == 1 && a == b && in[0] != L'\r';
        LONG sa = selA, sb = selB;
        shown = d;  // what the box has now
        if (!Change(a, b, Plain(in, a, b), type)) {
            Refresh(sa, sb);  // the old text again
            MessageBeep(MB_OK);
        }
    }

    // ------------------------------------------------------------ formats
    static const DWORD kEffects = CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_PROTECTED;
    void GetLook(CHARFORMAT2W* cf, bool all) {
        LONG a, b;
        Sel(a, b);
        UINT size = cf->cbSize;
        Look f = looks[a < b && !all ? t.look[a] : LookAt(a)];
        DWORD mask = CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_SUPERSCRIPT | CFM_PROTECTED | CFM_COLOR | CFM_SIZE | CFM_FACE;
        if (size >= sizeof(CHARFORMAT2W)) mask |= CFM_LINK | CFM_WEIGHT;
        for (LONG i = a; i < b; ++i) {
            if (Mark(i) && t.s[i] != kCell) continue;
            const Look& o = looks[t.look[i]];
            DWORD d = o.effects ^ f.effects;
            for (DWORD e : {(DWORD)CFE_BOLD, (DWORD)CFE_ITALIC, (DWORD)CFE_UNDERLINE, (DWORD)CFE_STRIKEOUT, (DWORD)CFE_PROTECTED})
                if (d & e) mask &= ~e;
            if (d & (CFE_SUPERSCRIPT | CFE_SUBSCRIPT)) mask &= ~(DWORD)CFM_SUPERSCRIPT;
            if ((d & CFE_AUTOCOLOR) || (!(f.effects & CFE_AUTOCOLOR) && o.color != f.color)) mask &= ~(DWORD)CFM_COLOR;
            if (o.height != f.height) mask &= ~(DWORD)CFM_SIZE;
            if (o.face != f.face) mask &= ~(DWORD)CFM_FACE;
        }
        memset(cf, 0, size);
        cf->cbSize = size;
        cf->dwMask = mask;
        cf->dwEffects = f.effects;
        cf->yHeight = f.height;
        cf->crTextColor = f.color;
        wcsncpy(cf->szFaceName, f.face.c_str(), LF_FACESIZE - 1);
    }
    Look With(Look l, const CHARFORMAT2W* cf) {
        DWORD m = cf->dwMask;
        for (DWORD e : {(DWORD)CFE_BOLD, (DWORD)CFE_ITALIC, (DWORD)CFE_UNDERLINE, (DWORD)CFE_STRIKEOUT, (DWORD)CFE_PROTECTED})
            if (m & e) l.effects = (l.effects & ~e) | (cf->dwEffects & e);
        if (m & (CFM_SUPERSCRIPT | CFM_SUBSCRIPT)) {
            DWORD both = CFE_SUPERSCRIPT | CFE_SUBSCRIPT;
            l.effects = (l.effects & ~both) | (cf->dwEffects & both);
        }
        if (m & CFM_COLOR) {
            l.effects = (l.effects & ~(DWORD)CFE_AUTOCOLOR) | (cf->dwEffects & CFE_AUTOCOLOR);
            l.color = (cf->dwEffects & CFE_AUTOCOLOR) ? 0 : cf->crTextColor;
        }
        if (m & CFM_SIZE) l.height = cf->yHeight;
        if (m & CFM_FACE) l.face = cf->szFaceName;
        return l;
    }
    void SetLook(const CHARFORMAT2W* cf) {
        LONG a, b;
        Sel(a, b);
        if (a == b) { next = LookOf(With(looks[LookAt(a)], cf)); nextAt = a; return; }
        Keep(a, b, false);
        std::map<uint16_t, uint16_t> to;
        for (LONG i = a; i < b; ++i) {
            auto it = to.find(t.look[i]);
            if (it == to.end()) it = to.emplace(t.look[i], LookOf(With(looks[t.look[i]], cf))).first;
            t.look[i] = it->second;
        }
        Changed();
    }
    void GetShape(PARAFORMAT2* pf) {
        LONG a, b;
        Sel(a, b);
        const Shape& p = shapes[t.shape[ParaEnd(a)]];
        UINT size = pf->cbSize;
        memset(pf, 0, size);
        pf->cbSize = size;
        pf->dwMask = PFM_ALIGNMENT | PFM_NUMBERING | PFM_OFFSET | PFM_STARTINDENT;
        pf->wAlignment = p.align;
        pf->wNumbering = p.numbering;
        pf->dxStartIndent = p.start;
        pf->dxOffset = p.offset;
        if (size >= sizeof(PARAFORMAT2)) {
            pf->dwMask |= PFM_SPACEBEFORE | PFM_SPACEAFTER | PFM_LINESPACING;
            pf->dySpaceBefore = p.before;
            pf->dySpaceAfter = p.after;
            pf->dyLineSpacing = p.line;
            pf->bLineSpacingRule = p.rule;
        }
    }
    void SetShape(const PARAFORMAT2* pf) {
        LONG a, b;
        Sel(a, b);
        Keep(a, b, false);
        for (LONG e = ParaEnd(a);; e = ParaEnd(e + 1)) {
            if (!(e < Size() && Mark(e) && t.s[e] != kCell)) {
                Shape p = shapes[t.shape[e]];
                DWORD m = pf->dwMask;
                if (m & PFM_ALIGNMENT) p.align = pf->wAlignment;
                if (m & PFM_NUMBERING) p.numbering = pf->wNumbering;
                if (m & PFM_OFFSETINDENT) p.start += pf->dxStartIndent;
                else if (m & PFM_STARTINDENT) p.start = pf->dxStartIndent;
                if (m & PFM_OFFSET) p.offset = pf->dxOffset;
                if (m & PFM_SPACEBEFORE) p.before = pf->dySpaceBefore;
                if (m & PFM_SPACEAFTER) p.after = pf->dySpaceAfter;
                if (m & PFM_LINESPACING) { p.line = pf->dyLineSpacing; p.rule = pf->bLineSpacingRule; }
                t.shape[e] = ShapeOf(p);
            }
            if (e >= Size() || e + 1 >= b) break;
        }
        Changed();
    }

    void Font() {
        HDC dc = GetDC(h);
        int px = MulDiv((int)baseHeight * zoom / 100, GetDeviceCaps(dc, LOGPIXELSY), 1440);
        ReleaseDC(h, dc);
        HFONT f = CreateFontW(-std::max(8, px), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, baseFace.c_str());
        if (!f) return;
        Base(WM_SETFONT, (WPARAM)f, TRUE);
        if (font) DeleteObject(font);
        font = f;
    }

    // ------------------------------------------------------------ rich text in
    Text FromRtf(const std::string& r, bool selection);
    std::string ToRtf(LONG a, LONG b, bool page = false) const;

    // ------------------------------------------------------------ clipboard
    bool Copy() {
        LONG a, b;
        Sel(a, b);
        if (a == b) return false;
        std::wstring x;
        for (LONG i = a; i < b; ++i) {
            wchar_t c = t.s[i];
            if (c == kRow || c == kRowEnd || (c == L'\r' && i && t.s[i - 1] == kRow)) continue;
            if (c == kCell) { if (i + 1 < Size() && t.s[i + 1] != kRowEnd) x += L'\t'; }
            else if (c == L'\r' || c == L'\v') x += L"\r\n";
            else x += c;
        }
        std::string rtf = ToRtf(a, b);
        if (!OpenClipboard(h)) return false;
        EmptyClipboard();
        auto put = [](UINT f, const void* p, size_t n) {
            HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
            void* to = g ? GlobalLock(g) : nullptr;
            if (!to) { if (g) GlobalFree(g); return false; }
            memcpy(to, p, n);
            GlobalUnlock(g);
            if (SetClipboardData(f, g)) return true;
            GlobalFree(g);
            return false;
        };
        bool ok = put(CF_UNICODETEXT, x.c_str(), (x.size() + 1) * sizeof(wchar_t));
        put(RegisterClipboardFormatW(L"Rich Text Format"), rtf.c_str(), rtf.size() + 1);
        CloseClipboard();
        return ok;
    }
    void Paste() {
        if (!OpenClipboard(h)) return;
        std::string rtf;
        std::wstring x;
        if (HANDLE g = GetClipboardData(RegisterClipboardFormatW(L"Rich Text Format"))) {
            if (const char* p = (const char*)GlobalLock(g)) { rtf.assign(p, strnlen(p, GlobalSize(g))); GlobalUnlock(g); }
        }
        if (HANDLE g = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* p = (const wchar_t*)GlobalLock(g)) { x.assign(p, wcsnlen(p, GlobalSize(g) / sizeof(wchar_t))); GlobalUnlock(g); }
        }
        CloseClipboard();
        LONG a, b;
        Sel(a, b);
        if (rtf.compare(0, 5, "{\\rtf") == 0) {
            Text n = FromRtf(rtf, true);
            for (auto& l : n.look) l = Unprotected(l);
            if (!n.s.empty() && Change(a, b, n, false)) return;
        }
        if (!x.empty()) Change(a, b, Plain(x, a, b), false);
    }

    // Tab in a table: the next cell, and after the last one a new row.
    bool TabKey(bool back) {
        LONG a, b;
        Sel(a, b);
        if (!InTable(a)) return false;
        LONG c = a;
        if (back) {
            LONG s = a;
            while (s > 0 && t.s[s - 1] != kCell && t.s[s - 1] != L'\r') --s;
            while (s > 0 && t.s[s - 1] == L'\r' && !(s > 1 && t.s[s - 2] == kRow)) { --s; while (s > 0 && t.s[s - 1] != kCell && t.s[s - 1] != L'\r') --s; }
            LONG e = s - 1;  // the mark before this cell
            if (e >= 0 && t.s[e] == kCell) c = e;
            else if (s >= 4 && t.s[s - 3] == L'\r' && t.s[s - 4] == kRowEnd) c = s - 5;
            else return true;
            while (c > 0 && t.s[c - 1] != kCell && !(t.s[c - 1] == L'\r' && c > 1 && t.s[c - 2] == kRow)) --c;
        } else {
            while (c < Size() && t.s[c] != kCell) ++c;
            if (c >= Size()) return true;
            ++c;
            if (c < Size() && t.s[c] == kRowEnd) {
                if (c + 2 < Size() && t.s[c + 2] == kRow) c += 4;
                else {
                    LONG s = c;
                    while (s > 0 && t.s[s] != kRow) --s;
                    Text n;
                    for (LONG i = s; i < c + 2; ++i) if (Mark(i)) n.Add(t.s[i], t.look[i], t.shape[i]);
                    LONG sa, sb;
                    Sel(sa, sb);
                    Keep(sa, sb, false);
                    t.Insert(c + 2, n);
                    Refresh(c + 4, c + 4);
                    Changed();
                    return true;
                }
            }
        }
        SetSel(c, c);
        Base(EM_SCROLLCARET);
        return true;
    }

    LRESULT Message(UINT m, WPARAM w, LPARAM l);
};

// ---------------------------------------------------------------- rich text
Text Editor::FromRtf(const std::string& r, bool selection) {
    struct State {
        Look look;
        Shape shape;
        LONG li = 0, fi = 0, sl = 0;
        bool mult = false, intbl = false, skip = false, sym = false;
        int uc = 1, dest = 0;  // 1 fonts, 2 colors, 3 list text (skipped), 4 \pn
    };
    std::map<int, std::wstring> fonts;
    std::map<int, bool> symbol;
    std::vector<std::pair<bool, COLORREF>> colors;
    int deff = 0, curFont = 0, cr = -1, cg = 0, cb = 0;
    UINT cp = 1252;
    std::vector<State> stack;
    State st;
    st.look.face = baseFace;
    Text out;
    bool rowOpen = false;
    std::string bytes;  // of \'hh and plain characters, in the code page
    int skipChars = 0;
    std::wstring fontName;
    auto shapeOf = [&](const State& s) {
        Shape p = s.shape;
        p.start = s.li + s.fi;
        p.offset = -s.fi;
        if (s.sl > 0 && s.mult) { p.rule = 5; p.line = s.sl / 12; }
        else if (s.sl > 0) { p.rule = 3; p.line = s.sl; }
        else if (s.sl < 0) { p.rule = 4; p.line = -s.sl; }
        return ShapeOf(p);
    };
    auto openRow = [&]() {
        if (rowOpen) return;
        if (!out.s.empty() && out.s.back() != L'\r') out.Add(L'\r', LookOf(st.look), shapeOf(st));
        out.Add(kRow, LookOf(st.look), 0);
        out.Add(L'\r', LookOf(st.look), 0);
        rowOpen = true;
    };
    auto put = [&](wchar_t c) {
        if (st.skip || st.dest == 2 || st.dest == 3) return;
        if (st.dest == 1) { if (c == L';') { fonts[curFont] = fontName; fontName.clear(); } else fontName += c; return; }
        if (st.dest == 4) return;
        if (st.intbl) openRow();
        out.Add(c, LookOf(st.look), 0xFFFF);
    };
    auto flush = [&]() {
        if (bytes.empty()) return;
        std::string b = std::move(bytes);
        bytes.clear();
        if (st.sym) { for (char c : b) put((unsigned char)c == 0xB7 ? 0x2022 : (wchar_t)(unsigned char)c); return; }
        int n = MultiByteToWideChar(cp, 0, b.data(), (int)b.size(), nullptr, 0);
        std::wstring x(n, L'\0');
        MultiByteToWideChar(cp, 0, b.data(), (int)b.size(), &x[0], n);
        for (wchar_t c : x) put(c);
    };
    size_t i = 0, n = r.size();
    bool first = false;  // right after "{"
    bool star = false;
    while (i < n) {
        char c = r[i];
        if (c == '{') { flush(); stack.push_back(st); ++i; first = true; star = false; skipChars = 0; continue; }
        if (c == '}') {
            flush();
            if (stack.size() <= 1) break;  // the end; the last paragraph keeps the format it has now
            bool pn = st.dest == 4;
            WORD num = st.shape.numbering;
            st = stack.back();
            stack.pop_back();
            if (pn) st.shape.numbering = num;
            ++i;
            first = star = false;
            skipChars = 0;
            continue;
        }
        if (c == '\r' || c == '\n') { ++i; continue; }
        if (c != '\\') {
            if (skipChars > 0) { --skipChars; ++i; continue; }
            if (st.dest == 2 && c == ';') { colors.push_back({cr < 0, RGB(std::max(0, cr), cg, cb)}); cr = -1; cg = cb = 0; ++i; continue; }
            bytes += c;
            ++i;
            continue;
        }
        ++i;
        if (i >= n) break;
        c = r[i];
        if (c == '\'') {
            int v = i + 2 < n ? (int)strtol(r.substr(i + 1, 2).c_str(), nullptr, 16) : 0;
            i += 3;
            if (skipChars > 0) { --skipChars; continue; }
            bytes += (char)v;
            continue;
        }
        if (!isalpha((unsigned char)c)) {
            ++i;
            if (c == '*') { star = true; continue; }
            flush();
            if (skipChars > 0) { --skipChars; continue; }
            if (c == '\\' || c == '{' || c == '}') { bytes += c; flush(); }
            else if (c == '~') put(0x00A0);
            else if (c == '_') put(0x2011);
            else if (c == '\r' || c == '\n') { out.Add(L'\r', LookOf(st.look), shapeOf(st)); }
            continue;
        }
        size_t w0 = i;
        while (i < n && isalpha((unsigned char)r[i])) ++i;
        std::string word = r.substr(w0, i - w0);
        bool has = false;
        long v = 0;
        if (i < n && (r[i] == '-' || isdigit((unsigned char)r[i]))) {
            size_t v0 = i++;
            while (i < n && isdigit((unsigned char)r[i])) ++i;
            v = strtol(r.substr(v0, i - v0).c_str(), nullptr, 10);
            has = true;
        }
        if (i < n && r[i] == ' ') ++i;
        flush();
        bool wasFirst = first, wasStar = star;
        first = star = false;
        if (word == "bin") { i = std::min(n, i + (size_t)std::max(0L, v)); continue; }
        if (word == "u") { skipChars = st.uc; if (!st.skip) put((wchar_t)(unsigned short)v); continue; }
        skipChars = 0;
        if (word == "uc") { st.uc = (int)std::max(0L, v); continue; }
        if (wasFirst || wasStar) {
            if (word == "fonttbl") { st.dest = 1; continue; }
            if (word == "colortbl") { st.dest = 2; continue; }
            if (word == "pntext" || word == "listtext") { st.dest = 3; continue; }
            if (word == "pn") { st.dest = 4; continue; }
            static const char* gone[] = {"stylesheet", "info", "pict", "header", "footer", "headerl", "headerr", "headerf", "footerl", "footerr",
                                         "footerf", "footnote", "annotation", "object", "fldinst", "filetbl", "revtbl", "nonshppict", "shpinst",
                                         "listtable", "listoverridetable", "generator", "pntxta", "pntxtb", "xe", "tc", "bkmkstart", "bkmkend"};
            bool drop = wasStar && word != "shppict";
            for (auto g : gone) if (word == g) drop = true;
            if (drop) { st.skip = true; continue; }
        }
        if (st.skip) continue;
        if (st.dest == 4) {
            if (word == "pnlvlblt") st.shape.numbering = PFN_BULLET;
            else if (word == "pnlvlbody" || word == "pndec") st.shape.numbering = 2;
            continue;
        }
        if (st.dest == 3) continue;
        if (word == "ansicpg") { if (IsValidCodePage((UINT)v)) cp = (UINT)v; }
        else if (word == "deff") deff = (int)v;
        else if (word == "f") {
            if (st.dest == 1) { curFont = (int)v; symbol[curFont] = false; }
            else {
                auto it = fonts.find((int)v);
                if (it != fonts.end() && !it->second.empty()) st.look.face = it->second;
                st.sym = symbol.count((int)v) && symbol[(int)v];
            }
        }
        else if (word == "fcharset") { if (st.dest == 1) symbol[curFont] = v == 2; }
        else if (st.dest == 1) {}
        else if (word == "red") cr = (int)v;
        else if (word == "green") cg = (int)v;
        else if (word == "blue") cb = (int)v;
        else if (word == "plain") {
            Look k;
            k.face = fonts.count(deff) && !fonts[deff].empty() ? fonts[deff] : baseFace;
            st.look = k;
            st.sym = false;
        }
        else if (word == "fs") st.look.height = std::max(2L, v) * 10;
        else if (word == "b" || word == "i" || word == "strike" || word == "protect" || word == "ul" || word == "ulnone") {
            DWORD e = word == "b" ? CFE_BOLD : word == "i" ? CFE_ITALIC : word == "strike" ? CFE_STRIKEOUT : word == "protect" ? CFE_PROTECTED : CFE_UNDERLINE;
            bool on = word != "ulnone" && !(has && v == 0);
            st.look.effects = on ? st.look.effects | e : st.look.effects & ~e;
        }
        else if (word == "super" || word == "sub" || word == "nosupersub") {
            st.look.effects &= ~(DWORD)(CFE_SUPERSCRIPT | CFE_SUBSCRIPT);
            if (word == "super") st.look.effects |= CFE_SUPERSCRIPT;
            if (word == "sub") st.look.effects |= CFE_SUBSCRIPT;
        }
        else if (word == "cf") {
            bool automatic = v <= 0 || v >= (long)colors.size() || colors[v].first;
            st.look.effects = automatic ? st.look.effects | CFE_AUTOCOLOR : st.look.effects & ~(DWORD)CFE_AUTOCOLOR;
            st.look.color = automatic ? 0 : colors[v].second;
        }
        else if (word == "pard") { st.shape = Shape(); st.li = st.fi = st.sl = 0; st.mult = st.intbl = false; }
        else if (word == "ql") st.shape.align = PFA_LEFT;
        else if (word == "qc") st.shape.align = PFA_CENTER;
        else if (word == "qr") st.shape.align = PFA_RIGHT;
        else if (word == "qj") st.shape.align = PFA_JUSTIFY;
        else if (word == "sb") st.shape.before = v;
        else if (word == "sa") st.shape.after = v;
        else if (word == "li") st.li = v;
        else if (word == "fi") st.fi = v;
        else if (word == "sl") st.sl = v;
        else if (word == "slmult") st.mult = v != 0;
        else if (word == "intbl") st.intbl = true;
        else if (word == "tab" || word == "nestcell") put(L'\t');
        else if (word == "line" || word == "lbr") put(L'\v');
        else if (word == "page") put(L'\f');
        else if (word == "par" || word == "sect") {
            if (st.intbl) openRow();
            out.Add(L'\r', LookOf(st.look), shapeOf(st));
        }
        else if (word == "cell") { openRow(); out.Add(kCell, LookOf(st.look), shapeOf(st)); }
        else if (word == "row") {
            if (rowOpen) {
                if (out.s.back() != kCell) out.Add(kCell, LookOf(st.look), shapeOf(st));
                out.Add(kRowEnd, LookOf(st.look), 0);
                out.Add(L'\r', LookOf(st.look), 0);
                rowOpen = false;
            }
        }
        else if (word == "emdash") put(0x2014);
        else if (word == "endash") put(0x2013);
        else if (word == "lquote") put(0x2018);
        else if (word == "rquote") put(0x2019);
        else if (word == "ldblquote") put(0x201C);
        else if (word == "rdblquote") put(0x201D);
        else if (word == "bullet") put(0x2022);
    }
    flush();
    if (rowOpen) {
        if (out.s.back() != kCell) out.Add(kCell, LookOf(st.look), 0);
        out.Add(kRowEnd, LookOf(st.look), 0);
        out.Add(L'\r', LookOf(st.look), 0);
    }
    out.shape.back() = selection ? 0xFFFF : shapeOf(st);
    if (!selection) {
        // the last paragraph needs no end of its own
        size_t m = out.s.size();
        if (m && out.s[m - 1] == L'\r' && !(m > 1 && out.s[m - 2] == kRowEnd)) {
            uint16_t p = out.shape[m - 1];
            out.Erase(m - 1, m);
            out.shape.back() = p;
        } else if (m && out.s[m - 1] == L'\r') out.shape.back() = 0;
        for (auto& x : out.shape) if (x == 0xFFFF) x = 0;
    }
    return out;
}

std::string Editor::ToRtf(LONG a, LONG b, bool page) const {
    std::vector<std::wstring> faces{baseFace};
    std::vector<COLORREF> colors;
    std::string body;
    auto esc = [](wchar_t c) {
        std::string o;
        if (c == L'\\' || c == L'{' || c == L'}') { o = '\\'; o += (char)c; }
        else if (c == L'\t') o = "\\tab ";
        else if (c == L'\v') o = "\\line ";
        else if (c == L'\f') o = "\\page ";
        else if (c < 32) return o;
        else if (c < 128) o = (char)c;
        else o = "\\u" + std::to_string((int)(short)c) + "?";
        return o;
    };
    auto para = [&](LONG c, bool cell) {
        const Shape& p = shapes[t.shape[ParaEnd(c)]];
        std::string s = "\\pard";
        if (cell) s += "\\intbl";
        s += p.align == PFA_CENTER ? "\\qc" : p.align == PFA_RIGHT ? "\\qr" : p.align == PFA_JUSTIFY ? "\\qj" : "";
        if (p.before) s += "\\sb" + std::to_string(p.before);
        if (p.after) s += "\\sa" + std::to_string(p.after);
        if (p.rule == 5 && p.line) s += "\\sl" + std::to_string(p.line * 12) + "\\slmult1";
        if (p.numbering == PFN_BULLET) s += "{\\pntext\\'B7\\tab}{\\*\\pn\\pnlvlblt\\pnindent360{\\pntxtb\\'B7}}";
        else if (p.numbering) s += "{\\*\\pn\\pnlvlbody\\pnindent360\\pnstart1\\pndec{\\pntxta.}}";
        if (p.start + p.offset) s += "\\li" + std::to_string(p.start + p.offset);
        if (p.offset) s += "\\fi" + std::to_string(-p.offset);
        return s + " ";
    };
    int look = -1;
    bool begin = true;
    for (LONG i = a; i < b; ++i) {
        wchar_t c = t.s[i];
        bool cell = InTable(i + 1);
        if (c == kRow) {
            int cells = 0;
            for (LONG k = i; k < Size() && t.s[k] != kRowEnd; ++k) if (t.s[k] == kCell) ++cells;
            body += "\\trowd\\trgaph108";
            for (int k = 1; k <= cells; ++k)
                body += "\\clbrdrt\\brdrs\\clbrdrl\\brdrs\\clbrdrb\\brdrs\\clbrdrr\\brdrs\\cellx" + std::to_string(9000 / std::max(1, cells) * k);
            begin = true;
            ++i;
            continue;
        }
        if (c == kRowEnd) { body += "\\row\r\n"; ++i; begin = true; continue; }
        if (begin) { body += para(i, cell); begin = false; }
        if (c == L'\r') { body += "\\par\r\n"; begin = true; continue; }
        if (c == kCell) { body += "\\cell "; begin = true; continue; }
        if (t.look[i] != look) {
            look = t.look[i];
            const Look& k = looks[look];
            size_t f = std::find(faces.begin(), faces.end(), k.face) - faces.begin();
            if (f == faces.size()) faces.push_back(k.face);
            body += "\\plain\\f" + std::to_string(f) + "\\fs" + std::to_string(k.height / 10);
            if (k.effects & CFE_BOLD) body += "\\b";
            if (k.effects & CFE_ITALIC) body += "\\i";
            if (k.effects & CFE_UNDERLINE) body += "\\ul";
            if (k.effects & CFE_STRIKEOUT) body += "\\strike";
            if (k.effects & CFE_SUPERSCRIPT) body += "\\super";
            if (k.effects & CFE_SUBSCRIPT) body += "\\sub";
            if (k.effects & CFE_PROTECTED) body += "\\protect";
            if (!(k.effects & CFE_AUTOCOLOR)) {
                size_t x = std::find(colors.begin(), colors.end(), k.color) - colors.begin();
                if (x == colors.size()) colors.push_back(k.color);
                body += "\\cf" + std::to_string(x + 1);
            }
            body += " ";
        }
        body += esc(c);
    }
    // the end of the last paragraph too, as Windows writes it: without it an empty line at the end of the page was lost
    if (page) { if (begin) body += para(b, false); body += "\\par\r\n"; }
    std::string head = "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1{\\fonttbl";
    for (size_t i = 0; i < faces.size(); ++i) {
        head += "{\\f" + std::to_string(i) + "\\fnil ";
        for (wchar_t c : faces[i]) if (c != L';') head += esc(c);
        head += ";}";
    }
    head += "}{\\colortbl;";
    for (COLORREF c : colors) head += "\\red" + std::to_string(GetRValue(c)) + "\\green" + std::to_string(GetGValue(c)) + "\\blue" + std::to_string(GetBValue(c)) + ";";
    return head + "}\r\n" + body + "}";
}

// ---------------------------------------------------------------- messages
const UINT kLineIndex = WM_APP + 0x2A1, kLineLength = WM_APP + 0x2A2;

LRESULT Editor::Message(UINT m, WPARAM w, LPARAM l) {
    if (inside) return Base(m, w, l);
    switch (m) {
    case EM_EXGETSEL: { auto* c = (CHARRANGE*)l; Sel(c->cpMin, c->cpMax); return 0; }
    case EM_EXSETSEL: {
        auto* c = (CHARRANGE*)l;
        if (c->cpMin == 0 && c->cpMax == -1) SetSel(0, Size());
        else if (c->cpMin == c->cpMax && c->cpMin >= 0) { LONG x = Place(std::min(c->cpMin, Size()), false); SetSel(x, x); }
        else { LONG x = c->cpMin, y = c->cpMax < 0 ? Size() : c->cpMax; WholeRows(x, y); SetSel(x, y); }
        TellSel();
        LONG a, b;
        Sel(a, b);
        return b;
    }
    case EM_EXLINEFROMCHAR: {
        LONG c = (LONG)l;
        if (c < 0) { LONG a; Sel(a, c); c = a; }
        return Base(EM_LINEFROMCHAR, ToBox(c));
    }
    case kLineIndex: { LRESULT x = Base(EM_LINEINDEX, w); return x < 0 ? -1 : FromBox((LONG)x); }
    case kLineLength: {
        LONG x = ToBox((LONG)w);
        LONG s = (LONG)Base(EM_LINEINDEX, Base(EM_LINEFROMCHAR, x)), e = s + (LONG)Base(EM_LINELENGTH, x);
        return FromBox(e) - FromBox(s);
    }
    case EM_GETTEXTLENGTHEX: return Size();
    case EM_GETTEXTEX: {
        auto* g = (GETTEXTEX*)w;
        LONG room = (LONG)(g->cb / sizeof(wchar_t)) - 1, n = std::min(room, Size());
        if (n < 0) return 0;
        memcpy((void*)l, t.s.data(), n * sizeof(wchar_t));
        ((wchar_t*)l)[n] = 0;
        return n;
    }
    case EM_GETTEXTRANGE: {
        auto* r = (TEXTRANGEW*)l;
        LONG a = std::max(0L, r->chrg.cpMin), b = r->chrg.cpMax < 0 ? Size() : std::min(Size(), r->chrg.cpMax);
        LONG n = std::max(0L, b - a);
        memcpy(r->lpstrText, t.s.data() + a, n * sizeof(wchar_t));
        r->lpstrText[n] = 0;
        return n;
    }
    case EM_GETCHARFORMAT: GetLook((CHARFORMAT2W*)l, false); return ((CHARFORMAT2W*)l)->dwMask;
    case EM_SETCHARFORMAT: SetLook((const CHARFORMAT2W*)l); return 1;
    case EM_GETPARAFORMAT: GetShape((PARAFORMAT2*)l); return ((PARAFORMAT2*)l)->dwMask;
    case EM_SETPARAFORMAT: SetShape((const PARAFORMAT2*)l); return 1;
    case EM_SETEVENTMASK: { DWORD old = events; events = (DWORD)l; Sel(selA, selB); return old; }
    case EM_GETEVENTMASK: return events;
    case EM_EXLIMITTEXT: return Base(EM_SETLIMITTEXT, 0);
    case EM_GETMODIFY: return modified;
    case EM_SETMODIFY: modified = w != 0; return 0;
    case EM_CANUNDO: return !undo.empty();
    case EM_CANREDO: return !redo.empty();
    case EM_UNDO:
    case WM_UNDO: { bool ok = Step(undo, redo); TellSel(); return ok; }
    case EM_REDO: { bool ok = Step(redo, undo); TellSel(); return ok; }
    case EM_EMPTYUNDOBUFFER: undo.clear(); redo.clear(); typing = false; return 0;
    case EM_CANPASTE: return IsClipboardFormatAvailable(CF_UNICODETEXT) || IsClipboardFormatAvailable(RegisterClipboardFormatW(L"Rich Text Format"));
    case EM_SETZOOM: zoom = l ? std::max(10, (int)(100 * w / l)) : 100; Font(); return 1;
    case EM_GETLANGOPTIONS: case EM_SETLANGOPTIONS: case EM_SETTYPOGRAPHYOPTIONS: case EM_SETTARGETDEVICE: case EM_SETUNDOLIMIT:
    case EM_GETOLEINTERFACE: return 0;
    case EM_REPLACESEL: Replace((const wchar_t*)l); TellSel(); return 0;
    case WM_SETTEXT: {
        undo.clear();
        redo.clear();
        t = Text();
        std::wstring x = l ? (const wchar_t*)l : L"";
        Text n = Plain(x, 0, 0);
        for (auto& p : n.shape) if (p == 0xFFFF) p = 0;
        t = n;
        next = -1;
        Refresh(0, 0);
        return TRUE;
    }
    case WM_COPY: Copy(); return 0;
    case WM_CUT: if (Copy()) Replace(L""); TellSel(); return 0;
    case WM_CLEAR: Replace(L""); TellSel(); return 0;
    case WM_PASTE: Paste(); TellSel(); return 0;
    case WM_KEYDOWN: {
        bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
        if (alt) break;
        if (w == VK_BACK) {
            LONG a, b;
            Sel(a, b);
            if (a == b && a > 0) {
                a = b - 1;
                if (a > 0 && t.s[a] >= 0xDC00 && t.s[a] <= 0xDFFF && t.s[a - 1] >= 0xD800 && t.s[a - 1] <= 0xDBFF) --a;
                if (ctrl) {
                    while (a > 0 && t.s[a] == L' ') --a;
                    while (a > 0 && t.s[a - 1] > L' ' && !Mark(a - 1) && t.s[a] != L'\r') --a;
                }
            }
            if (a < b && !Change(a, b, Text(), false)) MessageBeep(MB_OK);
            TellSel();
            return 0;
        }
        if ((w == VK_DOWN || w == VK_UP) && ctrl && !shift) {  // by paragraphs, which an ordinary edit box does not know
            LONG a, c;
            Sel(a, c);
            if (w == VK_DOWN) { while (c < Size() && t.s[c] != L'\r') ++c; if (c < Size()) ++c; }
            else do { if (c > 0) --c; while (c > 0 && t.s[c - 1] != L'\r') --c; } while (c > 0 && t.s[c] == kRow);  // the mark before a row is no paragraph
            c = Place(c, w == VK_UP && InTable(a));  // from below a table into its last row
            SetSel(c, c);
            Base(EM_SCROLLCARET);
            TellSel();
            return 0;
        }
        if ((w == VK_DOWN || w == VK_UP) && !ctrl) Base(EM_SCROLLCARET);  // an edit box counts from the last line it shows when the caret is below that
        if (w == VK_TAB && !ctrl) { dropTab = TabKey(shift); if (dropTab) { TellSel(); return 0; } break; }
        if ((ctrl && !shift && (w == 'C' || w == VK_INSERT))) { Copy(); return 0; }
        if ((ctrl && !shift && w == 'X') || (shift && !ctrl && w == VK_DELETE)) return Message(WM_CUT, 0, 0);
        if ((ctrl && !shift && w == 'V') || (shift && !ctrl && w == VK_INSERT)) return Message(WM_PASTE, 0, 0);
        if (ctrl && !shift && w == 'Z') return Message(EM_UNDO, 0, 0);
        if (ctrl && !shift && w == 'Y') return Message(EM_REDO, 0, 0);
        if (ctrl && !shift && w == 'A') { SetSel(0, Size()); TellSel(); return 0; }
        break;
    }
    case WM_CHAR:
        if (w == 8 || w == 127 || (w < 32 && w != 13 && w != 9)) return 0;  // done as keys
        if (w == 9 && dropTab) { dropTab = false; return 0; }
        if (w == 13) {
            if (!Replace(GetKeyState(VK_SHIFT) < 0 ? L"\v" : L"\r")) MessageBeep(MB_OK);
            TellSel();
            return 0;
        }
        break;
    case WM_NCDESTROY: {
        LRESULT r = Base(m, w, l);
        if (font) DeleteObject(font);
        return r;
    }
    }
    LONG a0, b0;
    Sel(a0, b0);
    LRESULT r = Base(m, w, l);
    if (m == WM_NCDESTROY || m == WM_PAINT || m == WM_GETOBJECT) return r;
    if (Base(EM_GETMODIFY)) Take();
    LONG a, b;
    Sel(a, b);
    if (a == b && (a != a0 || b != b0)) {
        bool lines = m == WM_KEYDOWN && (w == VK_UP || w == VK_DOWN || w == VK_PRIOR || w == VK_NEXT);
        LONG c = Place(a, a < a0 && !(lines && a + 2 < a0));  // a key that goes by lines stays in the row that it comes to
        if (c != a) SetSel(c, c);
    }
    TellSel();
    return r;
}

std::map<HWND, std::unique_ptr<Editor>>& All() {
    static std::map<HWND, std::unique_ptr<Editor>> all;
    return all;
}
Editor* Of(HWND h) {
    auto it = All().find(h);
    return it == All().end() ? nullptr : it->second.get();
}

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Editor* e = Of(h);
    if (!e) return DefWindowProcW(h, m, w, l);
    LRESULT r = e->Message(m, w, l);
    if (m == WM_NCDESTROY) All().erase(h);
    return r;
}

}  // namespace

HWND CreateOwnEditor(HWND parent, int id, bool visible, HINSTANCE inst) {
    HWND h = CreateWindowExW(0, visible ? TextClass(L"EDIT") : L"EDIT", L"", WS_CHILD | (visible ? WS_VISIBLE | WS_VSCROLL | WS_TABSTOP : 0) | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL | ES_WANTRETURN,
                             0, 0, 600, 400, parent, (HMENU)(UINT_PTR)id, inst, nullptr);
    if (!h) return nullptr;
    auto e = std::make_unique<Editor>();
    e->h = h;
    e->looks[0].face = e->baseFace;
    Editor* p = e.get();
    All()[h] = std::move(e);
    SendMessageW(h, EM_SETLIMITTEXT, 0, 0);
    p->base = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)Proc);
    p->at = {0};
    p->Font();
    return h;
}

bool IsOwnEditor(HWND h) { return Of(h) != nullptr; }

LRESULT EditLineIndex(HWND h, LONG line) { return SendMessageW(h, Of(h) ? kLineIndex : EM_LINEINDEX, line, 0); }
LRESULT EditLineLength(HWND h, LONG pos) { return SendMessageW(h, Of(h) ? kLineLength : EM_LINELENGTH, pos, 0); }

LONG OwnLook(HWND h, LONG at, LONG end, DWORD& effects, COLORREF& color) {
    effects = CFE_AUTOCOLOR;
    color = 0;
    Editor* e = Of(h);
    if (!e) return end;
    end = std::min(end, e->Size());
    if (at < 0 || at >= end) return end;
    uint16_t k = e->t.look[at];
    effects = e->looks[k].effects;
    color = e->looks[k].color;
    while (at < end && e->t.look[at] == k) ++at;
    return at;
}

void OwnFormat(HWND h, LONG at, CHARFORMAT2W& f, PARAFORMAT2& p) {
    Editor* e = Of(h);
    if (!e) return;
    at = std::max<LONG>(0, std::min(at, e->Size()));
    const Look& k = e->looks[at < e->Size() ? e->t.look[at] : 0];
    f.dwEffects = k.effects;
    f.yHeight = k.height;
    f.crTextColor = k.color;
    wcsncpy(f.szFaceName, k.face.c_str(), LF_FACESIZE - 1);
    LONG end = at;
    while (end < e->Size() && e->t.s[end] != L'\r' && e->t.s[end] != kCell) ++end;
    const Shape& s = e->shapes[e->t.shape[end]];
    p.wNumbering = s.numbering;
    p.wAlignment = s.align;
    p.dySpaceBefore = s.before;
}

POINT OwnWhere(HWND h, LONG at) {
    Editor* e = Of(h);
    LRESULT p = e ? e->Base(EM_POSFROMCHAR, e->ToBox(at)) : -1;
    if (p == -1 && e && at > 0) p = e->Base(EM_POSFROMCHAR, e->ToBox(at - 1));  // the end of the text
    return p == -1 ? POINT{0, 0} : POINT{(short)LOWORD(p), (short)HIWORD(p)};
}
LONG OwnAt(HWND h, POINT p) {
    Editor* e = Of(h);
    return e ? e->FromBox(LOWORD(e->Base(EM_CHARFROMPOS, 0, MAKELPARAM(p.x, p.y)))) : 0;
}

void OwnSelect(HWND h, LONG from, LONG to) {
    Editor* e = Of(h);
    if (!e) return;
    e->Base(EM_SETSEL, e->ToBox(from), e->ToBox(to));
    e->Base(EM_SCROLLCARET);
    e->TellSel();
}

void OwnGroup(HWND h, bool on) {
    if (Editor* e = Of(h)) { e->group = on; e->grouped = false; }
}

void OwnStreamIn(HWND h, const std::string& rtf, bool selection) {
    Editor* e = Of(h);
    if (!e) return;
    if (selection) {
        LONG a, b;
        e->Sel(a, b);
        e->Change(a, b, e->FromRtf(rtf, true), false);
        e->TellSel();
        return;
    }
    // the first font and size of the page are those of normal text
    size_t f = rtf.find("\\viewkind4");
    size_t fs = f == std::string::npos ? f : rtf.find("\\fs", f), face = rtf.find("{\\f0\\fnil ");
    LONG height = fs == std::string::npos ? e->baseHeight : atol(rtf.c_str() + fs + 3) * 10;
    std::wstring name = e->baseFace;
    if (face != std::string::npos) {
        size_t s = face + 10, end = rtf.find(";}", s);
        if (end != std::string::npos && rtf.find('\\', s) > end) name = Utf8ToWide(rtf.substr(s, end - s));
    }
    e->undo.clear();
    e->redo.clear();
    e->next = -1;
    e->typing = false;
    e->looks.assign(1, Look());
    e->looks[0].face = name;
    e->looks[0].height = height;
    e->shapes.assign(1, Shape());
    if (name != e->baseFace || height != e->baseHeight) { e->baseFace = name; e->baseHeight = height; e->Font(); }
    e->t = e->FromRtf(rtf, false);
    e->Refresh(0, 0);
    e->Sel(e->selA, e->selB);
}

std::string OwnStreamOut(HWND h) {
    Editor* e = Of(h);
    return e ? e->ToRtf(0, e->Size(), true) : std::string();
}
