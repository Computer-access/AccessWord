#include "textacc.h"

#include <ole2.h>
#include <oleauto.h>
#include <richedit.h>
#include <uiautomationcore.h>

#include <algorithm>
#include <map>

#include "app.h"
#include "looks.h"
#include "scripts.h"

namespace {

// ---------------------------------------------------------------- Windows' part
// From Microsoft's UIAutomationClient.h and UIAutomationCoreApi.h. The functions are looked up, so the program starts
// on a Windows without them.
enum : int {
    kTextPattern = 10014, kTextPattern2 = 10024,
    kEventFocus = 20005, kEventSelection = 20014, kEventText = 20015,
    kPropControlType = 30003, kPropName = 30005, kPropFocus = 30008, kPropFocusable = 30009, kPropEnabled = 30010, kPropId = 30011,
    kPropClass = 30012, kPropControl = 30016, kPropContent = 30017, kPropReadOnly = 30046,
    kEdit = 50004, kHyperlink = 50005,
    kAttrFont = 40005, kAttrSize = 40006, kAttrWeight = 40007, kAttrColor = 40008, kAttrAlign = 40009, kAttrItalic = 40014,
    kAttrReadOnly = 40015, kAttrStrike = 40026, kAttrSub = 40027, kAttrSuper = 40028, kAttrUnderline = 40030,
    kAttrStyleName = 40033, kAttrStyle = 40034, kStyleHeading1 = 70001, kStyleNormal = 70010, kRootId = -25, kOwnId = 3
};
struct {
    HRESULT(WINAPI* host)(HWND, IRawElementProviderSimple**);
    LRESULT(WINAPI* answer)(HWND, WPARAM, LPARAM, IRawElementProviderSimple*);
    HRESULT(WINAPI* raise)(IRawElementProviderSimple*, int);
    BOOL(WINAPI* listening)();
    HRESULT(WINAPI* mixed)(IUnknown**);
    HRESULT(WINAPI* none)(IUnknown**);
    bool looked;
} g_ua;
bool Load() {
    if (!g_ua.looked) {
        g_ua.looked = true;
        if (HMODULE m = LoadLibraryExW(L"UIAutomationCore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            auto get = [&](auto& f, const char* n) { f = reinterpret_cast<std::decay_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, n))); };
            get(g_ua.host, "UiaHostProviderFromHwnd");
            get(g_ua.answer, "UiaReturnRawElementProvider");
            get(g_ua.raise, "UiaRaiseAutomationEvent");
            get(g_ua.listening, "UiaClientsAreListening");
            get(g_ua.mixed, "UiaGetReservedMixedAttributeValue");
            get(g_ua.none, "UiaGetReservedNotSupportedValue");
        }
    }
    return g_ua.host && g_ua.answer && g_ua.raise && g_ua.mixed && g_ua.none;
}

const IID kSimple = {0xd6dd68d1, 0x86fd, 0x4332, {0x86, 0x66, 0x9a, 0xbe, 0xde, 0xa2, 0xd2, 0x4c}};
const IID kFragment = {0xf7063da8, 0x8359, 0x439c, {0x92, 0x97, 0xbb, 0xc5, 0x29, 0x9a, 0x7d, 0x87}};
const IID kFragmentRoot = {0x620ce2a5, 0xab8f, 0x40a9, {0x86, 0xcb, 0xde, 0x3c, 0x75, 0x59, 0x9b, 0x58}};
const IID kText = {0x3589c92c, 0x63f3, 0x4367, {0x99, 0xbb, 0xad, 0xa6, 0x53, 0xb7, 0x7c, 0xf2}};
const IID kText2 = {0x0dc5e6ed, 0x3e16, 0x4bf1, {0x8f, 0x9a, 0xa9, 0x79, 0x87, 0x8b, 0xc1, 0x95}};
const IID kRange = {0x5347ad7b, 0xc355, 0x46f8, {0xaf, 0xf5, 0x90, 0x90, 0x33, 0x58, 0x2f, 0x63}};
const IID kOurLink = {0x9d1a3c52, 0x6b0e, 0x4f7d, {0xa1, 0x5c, 0x2e, 0x8f, 0x40, 0x7b, 0x63, 0x19}};   // only used here
const IID kOurRange = {0x9d1a3c53, 0x6b0e, 0x4f7d, {0xa1, 0x5c, 0x2e, 0x8f, 0x40, 0x7b, 0x63, 0x19}};

// ---------------------------------------------------------------- the boxes
struct Box {
    TextSource* source = nullptr;
    IRawElementProviderSimple* element = nullptr;
    bool read = false;                      // something was read in this way
    bool sawText = false, sawLetters = false, sawHeadings = false;  // asked for since the last key
    bool letters = false, headings = true;  // as NVDA is when nothing was set
};
std::map<HWND, Box>& Boxes() { static std::map<HWND, Box> all; return all; }
Box* Of(HWND h) { auto i = Boxes().find(h); return i == Boxes().end() || !i->second.source ? nullptr : &i->second; }

bool Ends(wchar_t c) { return c == L'\r' || c == L'\n'; }

size_t ParaStart(const std::wstring& t, size_t at) {
    at = std::min(at, t.size());
    while (at > 0 && !Ends(t[at - 1])) --at;
    return at;
}
size_t ParaEnd(const std::wstring& t, size_t at) {  // after its end sign
    while (at < t.size() && !Ends(t[at])) ++at;
    return std::min(at + 1, t.size());
}

int Kind(const std::wstring& t, size_t i) {  // of a letter, for words
    wchar_t c = t[i];
    if (Ends(c)) return 0;
    if (iswspace(c)) return 1;
    if (c == L'_' || iswalnum(c) || c >= 0x300) return (c >= 0x2010 && c <= 0x206F && c != 0x200C && c != 0x200D) || (c >= 0x3000 && c <= 0x3003) ? 3 : 2;
    bool between = i > 0 && i + 1 < t.size() && iswalnum(t[i - 1]) && iswalnum(t[i + 1]);
    return between && (c == L'\'' || c == L'.' || c == L',') ? 2 : 3;
}

// The look at a place: the sign that ends a paragraph looks like the letter before it, or there would be a "not bold" after each bold line.
TextFace FaceAt(TextSource& s, const std::wstring& t, size_t at, size_t to, size_t& end) {
    end = to;
    if (at >= t.size()) { size_t e; TextFace f; if (at > 0 && !Ends(t[at - 1])) f = s.Face(at - 1, at, e); return f; }
    if (Ends(t[at])) {
        end = std::min(to, at + 1);
        size_t e;
        TextFace f = s.Face(at > 0 && !Ends(t[at - 1]) ? at - 1 : at, at > 0 && !Ends(t[at - 1]) ? at : at + 1, e);
        if (at == 0 || Ends(t[at - 1])) f.effects = 0;  // nothing is there that could look like something
        if (f.link) f.effects &= ~CFE_UNDERLINE;
        f.link = false;
        return f;
    }
    size_t stop = at;
    while (stop < to && !Ends(t[stop])) ++stop;
    TextFace f = s.Face(at, stop, end);
    if (end <= at) end = at + 1;
    end = std::min(end, stop);
    while (end < stop) {  // two runs of a file can look the same
        size_t e;
        TextFace n = s.Face(end, stop, e);
        if (!(n == f)) break;
        end = std::max(e, end + 1);
    }
    if (end == stop && stop < to && !f.link) ++end;  // the sign that ends the paragraph
    return f;
}

// The unit with this place: [a, b)
void Unit(TextSource& s, TextUnit u, size_t at, size_t& a, size_t& b) {
    const std::wstring& t = s.Text();
    size_t n = t.size();
    at = std::min(at, n);
    a = b = at;
    switch (u) {
    case TextUnit_Character: {
        if (at >= n) return;
        if (t[at] == L'\n' && at > 0 && t[at - 1] == L'\r') { a = at - 1; b = at + 1; return; }
        if (t[at] == L'\r' && at + 1 < n && t[at + 1] == L'\n') { b = at + 2; return; }
        long from = (long)(at > 40 ? at - 40 : 0), to = (long)std::min(n, at + 40);
        std::vector<char> st = LetterStops(t, from, to);
        while ((long)a > from && !st[a - from]) --a;
        ++b;
        while ((long)b < to && !st[b - from]) ++b;
        return;
    }
    case TextUnit_Format: {
        if (at >= n) return;
        size_t p = ParaStart(t, at), e;
        for (size_t i = p; i < n; i = e) {
            FaceAt(s, t, i, ParaEnd(t, i), e);
            if (at < e) { a = i; b = e; return; }
        }
        return;
    }
    case TextUnit_Word: {
        if (at >= n) return;
        if (Ends(t[at])) { b = at + 1; return; }
        size_t p = ParaStart(t, at);
        while (a > p && Kind(t, a) == 1) --a;  // the spaces after a word are part of it
        int k = Kind(t, a);
        while (a > p && Kind(t, a - 1) == k) --a;
        b = a;
        while (b < n && Kind(t, b) == k) ++b;
        while (b < n && Kind(t, b) == 1) ++b;
        return;
    }
    case TextUnit_Line:
        s.Line(at, a, b);
        b = std::min(b, n);
        a = std::min(a, b);
        return;
    case TextUnit_Paragraph:
        a = ParaStart(t, at);
        b = ParaEnd(t, at);
        return;
    default:
        a = 0;
        b = n;
    }
}
// The next (step 1) or the previous beginning of a unit; false: there is none
bool StepUnit(TextSource& s, TextUnit u, size_t& at, int step) {
    size_t n = s.Text().size(), a, b;
    if (step > 0) {
        if (at >= n) return false;
        Unit(s, u, at, a, b);
        at = std::min(n, std::max(b, at + 1));
        return true;
    }
    if (at == 0) return false;
    Unit(s, u, at, a, b);
    if (a >= at) Unit(s, u, at - 1, a, b);
    at = std::min(a, at - 1);
    return true;
}

SAFEARRAY* Array(const std::vector<IUnknown*>& v) {  // takes over the references
    SAFEARRAY* a = SafeArrayCreateVector(VT_UNKNOWN, 0, (ULONG)v.size());
    for (LONG i = 0; i < (LONG)v.size(); ++i) { if (a) SafeArrayPutElement(a, &i, v[i]); if (v[i]) v[i]->Release(); }
    return a;
}

UiaRect ScreenRect(HWND h, RECT r) {
    MapWindowPoints(h, nullptr, (POINT*)&r, 2);
    return {(double)r.left, (double)r.top, (double)(r.right - r.left), (double)(r.bottom - r.top)};
}
std::vector<RECT> Rects(HWND h, TextSource& s, size_t a, size_t b) {
    std::vector<RECT> v;
    RECT c;
    GetClientRect(h, &c);
    size_t n = s.Text().size(), from, to;
    s.Shown(from, to);
    if (a > to || b < from) return v;
    a = std::max(a, from);
    b = std::min(b, to);
    for (size_t at = a; at <= b && at <= n && v.size() < 200;) {
        size_t x, y;
        Unit(s, TextUnit_Line, at, x, y);
        size_t e = std::min(b, y);
        POINT p = s.Where(at), q = s.Where(e), next = y < n ? s.Where(y) : POINT{0, p.y + 24};
        LONG high = next.y > p.y ? next.y - p.y : 24;
        RECT r{p.x, p.y, q.y == p.y && q.x > p.x ? q.x : e == at ? p.x + 1 : c.right, p.y + std::min<LONG>(high, 200)}, seen;
        if (IntersectRect(&seen, &r, &c)) v.push_back(seen);
        if (y <= at || y >= b) break;
        at = y;
    }
    return v;
}

struct Link;
struct Edit;
HRESULT MakeRange(HWND h, size_t a, size_t b, ITextRangeProvider** p);
IRawElementProviderSimple* MakeLink(HWND h, size_t a, size_t b);

// Reference counting, the same for all
template <class T> struct Counted : T {
    LONG refs = 1;
    virtual ~Counted() {}
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
};

// ---------------------------------------------------------------- a piece of the text
struct Range : Counted<ITextRangeProvider> {
    HWND h;
    size_t a, b;
    Range(HWND w, size_t x, size_t y) : h(w), a(x), b(y) {}
    // The text may be shorter by now. nullptr: the box is gone.
    TextSource* Now(Box** box = nullptr) {
        Box* x = Of(h);
        if (box) *box = x;
        if (!x) return nullptr;
        size_t n = x->source->Text().size();
        b = std::min(b, n);
        a = std::min(a, b);
        return x->source;
    }
    static Range* From(ITextRangeProvider* p) {  // one of ours; no reference is added
        void* v = nullptr;
        if (!p || FAILED(p->QueryInterface(kOurRange, &v)) || !v) return nullptr;
        p->Release();
        return static_cast<Range*>(static_cast<ITextRangeProvider*>(v));
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (!p) return E_POINTER;
        *p = id == IID_IUnknown || id == kRange || id == kOurRange ? static_cast<ITextRangeProvider*>(this) : nullptr;
        if (!*p) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** p) override { return MakeRange(h, a, b, p); }
    HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* o, WINBOOL* r) override {
        Range* x = From(o);
        *r = x && x->h == h && x->a == a && x->b == b;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint mine, ITextRangeProvider* o, TextPatternRangeEndpoint its, int* r) override {
        Range* x = From(o);
        if (!x) return E_INVALIDARG;
        size_t p = mine == TextPatternRangeEndpoint_Start ? a : b, q = its == TextPatternRangeEndpoint_Start ? x->a : x->b;
        *r = p < q ? -1 : p > q;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit u) override {
        TextSource* s = Now();
        if (!s) return E_FAIL;
        size_t x, y;
        Unit(*s, u, a, x, y);
        a = x;
        b = y;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID, VARIANT, WINBOOL, ITextRangeProvider** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE FindText(BSTR what, WINBOOL back, WINBOOL anyCase, ITextRangeProvider** p) override {
        *p = nullptr;
        TextSource* s = Now();
        if (!s) return E_FAIL;
        std::wstring t = s->Text().substr(a, b - a), w(what, SysStringLen(what));
        if (anyCase) { if (!t.empty()) CharLowerBuffW(&t[0], (DWORD)t.size()); if (!w.empty()) CharLowerBuffW(&w[0], (DWORD)w.size()); }
        size_t i = w.empty() ? std::wstring::npos : back ? t.rfind(w) : t.find(w);
        return i == std::wstring::npos ? S_OK : MakeRange(h, a + i, a + i + w.size(), p);
    }

    // The value for one look; false: this is nothing we know
    static bool Value(int id, const TextFace& f, VARIANT* v) {
        auto yes = [&](bool x) { v->vt = VT_BOOL; v->boolVal = x ? VARIANT_TRUE : VARIANT_FALSE; return true; };
        auto number = [&](LONG x) { v->vt = VT_I4; v->lVal = x; return true; };
        auto words = [&](const std::wstring& x) { v->vt = VT_BSTR; v->bstrVal = SysAllocString(x.c_str()); return true; };
        switch (id) {
        case kAttrWeight: return number(f.effects & CFE_BOLD ? 700 : 400);
        case kAttrItalic: return yes(f.effects & CFE_ITALIC);
        case kAttrUnderline: return number(f.effects & CFE_UNDERLINE && !f.link ? 1 : 0);  // every link is
        case kAttrStrike: return number(f.effects & CFE_STRIKEOUT ? 1 : 0);
        case kAttrSub: return yes(f.effects & CFE_SUBSCRIPT);
        case kAttrSuper: return yes(f.effects & CFE_SUPERSCRIPT);
        case kAttrStyle: return number(f.heading ? kStyleHeading1 + f.heading - 1 : kStyleNormal);
        case kAttrStyleName: return words(f.heading ? L"Heading " + std::to_wstring(f.heading) : L"Normal");
        case kAttrAlign: return number(f.align);
        case kAttrFont: return !f.font.empty() && words(f.font);
        case kAttrSize: if (f.size <= 0) return false; v->vt = VT_R8; v->dblVal = f.size; return true;
        case kAttrColor: return number(f.color < 0 ? (LONG)GetSysColor(COLOR_WINDOWTEXT) : f.color);
        }
        return false;
    }
    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID id, VARIANT* v) override {
        v->vt = VT_EMPTY;
        Box* box;
        TextSource* s = Now(&box);
        if (!s) return E_FAIL;
        if (id == kAttrWeight || id == kAttrItalic) box->sawLetters = true;
        if (id == kAttrStyle) box->sawHeadings = true;
        auto reserved = [&](HRESULT(WINAPI* f)(IUnknown**)) { if (f && SUCCEEDED(f(&v->punkVal))) v->vt = VT_UNKNOWN; return S_OK; };
        if (id == kAttrReadOnly) { v->vt = VT_BOOL; v->boolVal = s->ReadOnly() ? VARIANT_TRUE : VARIANT_FALSE; return S_OK; }
        const std::wstring& t = s->Text();
        size_t e;
        TextFace f = FaceAt(*s, t, a, std::max(b, std::min(a + 1, t.size())), e);
        if (!Value(id, f, v)) return reserved(g_ua.none);
        while (e < b) {
            size_t next;
            VARIANT w;
            VariantInit(&w);
            Value(id, FaceAt(*s, t, e, b, next), &w);
            bool same = w.vt == v->vt && (w.vt == VT_BSTR ? !wcscmp(w.bstrVal, v->bstrVal) : w.vt == VT_BOOL ? w.boolVal == v->boolVal : w.vt == VT_R8 ? w.dblVal == v->dblVal : w.lVal == v->lVal);
            VariantClear(&w);
            if (!same) { VariantClear(v); return reserved(g_ua.mixed); }
            e = std::max(next, e + 1);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** p) override {
        TextSource* s = Now();
        if (!s) return E_FAIL;
        std::vector<double> d;
        for (RECT& r : Rects(h, *s, a, b)) { UiaRect u = ScreenRect(h, r); d.insert(d.end(), {u.left, u.top, u.width, u.height}); }
        *p = SafeArrayCreateVector(VT_R8, 0, (ULONG)d.size());
        for (LONG i = 0; *p && i < (LONG)d.size(); ++i) SafeArrayPutElement(*p, &i, &d[i]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** p) override {
        *p = nullptr;
        TextSource* s = Now();
        if (!s) return E_FAIL;
        for (auto& l : s->Links(a, b)) if (l.first <= a && b <= l.second && a < l.second) { *p = MakeLink(h, l.first, l.second); return S_OK; }
        *p = TextElement(h);
        return *p ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE GetText(int most, BSTR* p) override {
        *p = nullptr;
        Box* box;
        TextSource* s = Now(&box);
        if (!s) return E_FAIL;
        box->read = true;
        if (b > a) box->sawText = true;
        const std::wstring& t = s->Text();
        std::wstring x = t.substr(a, b - a);
        if (b > a && (a == 0 || Ends(t[a - 1]))) {  // a list: its bullet or number, but not before the first letter alone
            size_t c, d;
            Unit(*s, TextUnit_Character, a, c, d);
            if (b > d) x = s->Mark(a) + x;
        }
        if (most >= 0 && x.size() > (size_t)most) x.resize(most);
        *p = SysAllocStringLen(x.data(), (UINT)x.size());
        return *p ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE Move(TextUnit u, int count, int* moved) override {
        *moved = 0;
        TextSource* s = Now();
        if (!s) return E_FAIL;
        bool caret = a == b;
        size_t x, y, n = s->Text().size();
        Unit(*s, u, a, x, y);
        size_t at = x;
        for (; *moved < count; ++*moved) {
            size_t next = at;
            // there is no unit after the last one, except the empty line that follows an end of paragraph
            if (!StepUnit(*s, u, next, 1) || (next >= n && !caret && !(u != TextUnit_Character && u != TextUnit_Format && n && Ends(s->Text()[n - 1])))) break;
            at = next;
        }
        for (; *moved > count && StepUnit(*s, u, at, -1);) --*moved;
        if (*moved || !caret) a = at;
        if (caret) b = a;
        else { Unit(*s, u, a, x, y); b = y; }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint which, TextUnit u, int count, int* moved) override {
        *moved = 0;
        TextSource* s = Now();
        if (!s) return E_FAIL;
        size_t& at = which == TextPatternRangeEndpoint_Start ? a : b;
        while (*moved < count && StepUnit(*s, u, at, 1)) ++*moved;
        while (*moved > count && StepUnit(*s, u, at, -1)) --*moved;
        if (a > b) (which == TextPatternRangeEndpoint_Start ? b : a) = at;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint mine, ITextRangeProvider* o, TextPatternRangeEndpoint its) override {
        Range* x = From(o);
        if (!x) return E_INVALIDARG;
        size_t& at = mine == TextPatternRangeEndpoint_Start ? a : b;
        at = its == TextPatternRangeEndpoint_Start ? x->a : x->b;
        if (a > b) (mine == TextPatternRangeEndpoint_Start ? b : a) = at;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Select() override {
        TextSource* s = Now();
        if (!s) return E_FAIL;
        s->Select(a, b);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ScrollIntoView(WINBOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** p) override {
        TextSource* s = Now();
        if (!s) return E_FAIL;
        std::vector<IUnknown*> v;
        auto links = s->Links(a, b);
        bool inside = false;  // all of it is in one link
        for (auto& l : links) if (l.first <= a && b <= l.second && a < l.second) inside = true;
        if (!inside) for (auto& l : links) if (l.first < b && l.second > a) v.push_back(MakeLink(h, l.first, l.second));
        *p = Array(v);
        return S_OK;
    }
};
HRESULT MakeRange(HWND h, size_t a, size_t b, ITextRangeProvider** p) { *p = new Range(h, a, b); return S_OK; }

// ---------------------------------------------------------------- the box, and a link in it
struct Edit : IRawElementProviderSimple, IRawElementProviderFragment, IRawElementProviderFragmentRoot, ITextProvider2 {
    HWND h;
    LONG refs = 1;
    explicit Edit(HWND w) : h(w) {}
    virtual ~Edit() {}
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (!p) return E_POINTER;
        *p = id == IID_IUnknown || id == kSimple ? (void*)static_cast<IRawElementProviderSimple*>(this) : id == kFragment ? (void*)static_cast<IRawElementProviderFragment*>(this)
           : id == kFragmentRoot ? (void*)static_cast<IRawElementProviderFragmentRoot*>(this) : id == kText || id == kText2 ? (void*)static_cast<ITextProvider2*>(this) : nullptr;
        if (!*p) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* o) override {
        *o = (ProviderOptions)(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);  // asked in the thread of the window, between its messages
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** p) override {
        *p = nullptr;
        if ((id == kTextPattern || id == kTextPattern2) && Of(h)) { *p = static_cast<ITextProvider2*>(this); AddRef(); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* v) override {
        v->vt = VT_EMPTY;
        Box* box = Of(h);
        if (!box) return S_OK;
        auto yes = [&](bool x) { v->vt = VT_BOOL; v->boolVal = x ? VARIANT_TRUE : VARIANT_FALSE; };
        switch (id) {
        case kPropControlType: v->vt = VT_I4; v->lVal = kEdit; break;
        case kPropName: v->vt = VT_BSTR; v->bstrVal = SysAllocString(box->source->Name().c_str()); break;
        case kPropFocus: yes(::GetFocus() == h); break;
        case kPropFocusable: case kPropControl: case kPropContent: yes(true); break;
        case kPropEnabled: yes(IsWindowEnabled(h)); break;
        case kPropReadOnly: yes(box->source->ReadOnly()); break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** p) override { *p = nullptr; return g_ua.host ? g_ua.host(h, p) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection d, IRawElementProviderFragment** p) override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** p) override { *p = nullptr; return S_OK; }  // Windows gives the window one
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* r) override { RECT c; GetWindowRect(h, &c); *r = {(double)c.left, (double)c.top, (double)(c.right - c.left), (double)(c.bottom - c.top)}; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFocus() override { ::SetFocus(h); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** p) override { *p = this; AddRef(); return S_OK; }
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double, double, IRawElementProviderFragment** p) override { *p = this; AddRef(); return S_OK; }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** p) override { *p = nullptr; return S_OK; }

    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** p) override {
        Box* box = Of(h);
        if (!box) return E_FAIL;
        size_t a, b;
        box->source->Selection(a, b);
        *p = Array({new Range(h, a, b)});
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** p) override {
        ITextRangeProvider* r = nullptr;
        Box* box = Of(h);
        size_t a = 0, b = 0;
        if (box) box->source->Shown(a, b);
        HRESULT hr = box ? MakeRange(h, a, b, &r) : E_FAIL;
        if (SUCCEEDED(hr)) *p = Array({r});
        return hr;
    }
    HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple* child, ITextRangeProvider** p) override;
    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint point, ITextRangeProvider** p) override {
        Box* box = Of(h);
        if (!box) return E_FAIL;
        POINT q{(LONG)point.x, (LONG)point.y};
        ScreenToClient(h, &q);
        size_t at = box->source->At(q);
        return MakeRange(h, at, at, p);
    }
    HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider** p) override { Box* box = Of(h); return box ? MakeRange(h, 0, box->source->Text().size(), p) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* s) override { *s = SupportedTextSelection_Single; return S_OK; }
    HRESULT STDMETHODCALLTYPE RangeFromAnnotation(IRawElementProviderSimple*, ITextRangeProvider** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetCaretRange(WINBOOL* active, ITextRangeProvider** p) override {
        Box* box = Of(h);
        if (!box) return E_FAIL;
        size_t a, b;
        box->source->Selection(a, b);
        *active = ::GetFocus() == h;
        return MakeRange(h, b, b, p);
    }
};

struct Link : IRawElementProviderSimple, IRawElementProviderFragment {
    HWND h;
    size_t a, b;
    LONG refs = 1;
    Link(HWND w, size_t x, size_t y) : h(w), a(x), b(y) {}
    virtual ~Link() {}
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (!p) return E_POINTER;
        *p = id == IID_IUnknown || id == kSimple || id == kOurLink ? (void*)static_cast<IRawElementProviderSimple*>(this) : id == kFragment ? (void*)static_cast<IRawElementProviderFragment*>(this) : nullptr;
        if (!*p) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* o) override { *o = (ProviderOptions)(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading); return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* v) override {
        v->vt = VT_EMPTY;
        Box* box = Of(h);
        if (!box) return S_OK;
        const std::wstring& t = box->source->Text();
        switch (id) {
        case kPropControlType: v->vt = VT_I4; v->lVal = kHyperlink; break;
        case kPropName: v->vt = VT_BSTR; v->bstrVal = SysAllocString(a < t.size() ? t.substr(a, b - a).c_str() : L""); break;
        case kPropFocus: case kPropFocusable: v->vt = VT_BOOL; v->boolVal = VARIANT_FALSE; break;
        case kPropControl: case kPropContent: case kPropEnabled: v->vt = VT_BOOL; v->boolVal = VARIANT_TRUE; break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection d, IRawElementProviderFragment** p) override {
        *p = nullptr;
        Box* box = Of(h);
        if (!box) return S_OK;
        if (d == NavigateDirection_Parent) { IRawElementProviderSimple* e = TextElement(h); if (e) { e->QueryInterface(kFragment, (void**)p); e->Release(); } return S_OK; }
        if (d != NavigateDirection_NextSibling && d != NavigateDirection_PreviousSibling) return S_OK;
        bool next = d == NavigateDirection_NextSibling;
        auto v = next ? box->source->Links(b, box->source->Text().size()) : box->source->Links(0, a);
        if (next) { for (auto& l : v) if (l.first >= b) { *p = new Link(h, l.first, l.second); break; } }
        else for (size_t i = v.size(); i-- > 0;) if (v[i].second <= a) { *p = new Link(h, v[i].first, v[i].second); break; }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** p) override {
        LONG id[2] = {kOwnId, (LONG)a + 1};
        *p = SafeArrayCreateVector(VT_I4, 0, 2);
        for (LONG i = 0; *p && i < 2; ++i) SafeArrayPutElement(*p, &i, &id[i]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* r) override {
        *r = {0, 0, 0, 0};
        if (Box* box = Of(h)) { auto v = Rects(h, *box->source, a, b); if (!v.empty()) *r = ScreenRect(h, v[0]); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFocus() override { ::SetFocus(h); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** p) override {
        *p = nullptr;
        if (IRawElementProviderSimple* e = TextElement(h)) { e->QueryInterface(kFragmentRoot, (void**)p); e->Release(); }
        return S_OK;
    }
};
IRawElementProviderSimple* MakeLink(HWND h, size_t a, size_t b) { return new Link(h, a, b); }

HRESULT Edit::Navigate(NavigateDirection d, IRawElementProviderFragment** p) {
    *p = nullptr;
    Box* box = Of(h);
    if (!box || (d != NavigateDirection_FirstChild && d != NavigateDirection_LastChild)) return S_OK;
    auto v = box->source->Links(0, box->source->Text().size());
    if (!v.empty()) { auto& l = d == NavigateDirection_FirstChild ? v.front() : v.back(); *p = new Link(h, l.first, l.second); }
    return S_OK;
}
HRESULT Edit::RangeFromChild(IRawElementProviderSimple* child, ITextRangeProvider** p) {
    *p = nullptr;
    void* v = nullptr;
    if (!child || FAILED(child->QueryInterface(kOurLink, &v)) || !v) return E_INVALIDARG;
    Link* l = static_cast<Link*>(static_cast<IRawElementProviderSimple*>(v));
    HRESULT hr = MakeRange(h, l->a, l->b, p);
    l->Release();
    return hr;
}

const wchar_t kPrefix[] = L"AccessibleOffice";
bool NvdaRuns() { return FindWindowW(L"wxWindowClassNR", L"NVDA") != nullptr; }
bool OwnName(HWND h) {
    wchar_t n[64];
    return GetClassNameW(h, n, 64) > 0 && !wcsncmp(n, kPrefix, wcslen(kPrefix));
}
void Raise(HWND h, int event) {
    if (!OwnName(h) || !Load() || (g_ua.listening && !g_ua.listening())) return;
    if (IRawElementProviderSimple* e = TextElement(h)) { g_ua.raise(e, event); e->Release(); }
}

}  // namespace

std::vector<std::pair<size_t, size_t>> TextSource::Links(size_t a, size_t b) {
    std::vector<std::pair<size_t, size_t>> v;
    const std::wstring& t = Text();
    size_t from = ParaStart(t, a), to = std::max(ParaEnd(t, b), std::min(b, t.size()));
    for (size_t i = from, e; i < to; i = std::max(e, i + 1)) {
        TextFace f = FaceAt(*this, t, i, to, e);
        if (!f.link) continue;
        if (!v.empty() && v.back().second == i) v.back().second = e; else v.push_back({i, e});  // with a bold word in it
    }
    v.erase(std::remove_if(v.begin(), v.end(), [&](auto& l) { return l.second < a || l.first > b; }), v.end());
    return v;
}

static bool g_noClass;  // it could not be made: a box is not made again and again for it
const wchar_t* TextClass(const wchar_t* base) {
    if (g_autoTest || !NvdaRuns() || !Load()) return base;
    static std::map<std::wstring, std::wstring> made;
    std::wstring& n = made[base];
    if (n.empty()) {
        WNDCLASSEXW c{};
        c.cbSize = sizeof c;
        g_noClass = !GetClassInfoExW(nullptr, base, &c) && !GetClassInfoExW(g_inst, base, &c);
        if (g_noClass) return base;
        std::wstring name = std::wstring(kPrefix) + (made.size() > 1 ? L"Text" + std::to_wstring(made.size()) : L"Text");
        c.cbSize = sizeof c;
        c.style &= ~CS_GLOBALCLASS;
        c.hInstance = g_inst;
        c.lpszClassName = name.c_str();
        g_noClass = !RegisterClassExW(&c);
        if (g_noClass) return base;
        n = name;
    }
    return n.c_str();
}
bool WantsTextClass(HWND box) { return !g_autoTest && !g_noClass && box && !OwnName(box) && NvdaRuns() && Load(); }

void SetTextSource(HWND box, TextSource* source) { Boxes()[box].source = source; }

IRawElementProviderSimple* TextElement(HWND box) {
    Box* b = Of(box);
    if (!b) return nullptr;
    if (!b->element) b->element = new Edit(box);
    b->element->AddRef();
    return b->element;
}

bool TextMessage(HWND box, UINT m, WPARAM w, LPARAM l, LRESULT& r) {
    if (m == WM_GETOBJECT && (LONG)(DWORD)l == kRootId && OwnName(box) && Of(box) && Load()) {
        IRawElementProviderSimple* e = TextElement(box);
        r = g_ua.answer(box, w, l, e);
        e->Release();
        return true;
    }
    if (m == WM_NCDESTROY) {
        auto i = Boxes().find(box);
        if (i != Boxes().end()) {
            IRawElementProviderSimple* e = i->second.element;
            Boxes().erase(i);
            if (e) { if (g_ua.answer) g_ua.answer(box, 0, 0, nullptr); e->Release(); }  // Windows lets go of it too
        }
    }
    return false;
}
void TextSelectionMoved(HWND box) { Raise(box, kEventSelection); }
void TextWasChanged(HWND box) { Raise(box, kEventText); }

bool WillReadLooks(HWND box) { return Of(box) && OwnName(box) && NvdaRuns(); }
bool ReadsLooks(HWND box) { Box* b = Of(box); return b && b->read && WillReadLooks(box); }

void LooksKey(HWND box) {
    Box* b = Of(box);
    if (!b) return;
    if (b->sawText) { b->letters = b->sawLetters; b->headings = b->sawHeadings; }
    b->sawText = b->sawLetters = b->sawHeadings = false;
}
SaidLooks LooksWanted(HWND box) {
    Box* b = Of(box);
    if (!b) return {true, true};
    return {b->letters || (b->sawText && b->sawLetters), b->headings};
}
