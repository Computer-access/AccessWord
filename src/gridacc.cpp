#include "gridacc.h"

#include <oleacc.h>

static const GUID kIID_IAccessible = {0x618736E0, 0x3C3D, 0x11CF, {0x81, 0x0C, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

static const GUID kIID_IOleWindow = {0x00000114, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};

static void (*g_place)(RECT&);
// The last cells by number. A screen reader asks a moment later, so the texts are kept a while.
static const int kKeep = 256;
static struct { LONG id; std::wstring text; } g_cells[kKeep];
static LONG g_id;

void GridAccInit(void (*place)(RECT&)) { g_place = place; }

static const std::wstring* Text(LONG id) {
    auto& c = g_cells[id % kKeep];
    return id > 0 && c.id == id ? &c.text : nullptr;
}

class GridAcc : public IAccessible, public IOleWindow {  // IOleWindow: whose window it is, or a screen reader looks for it from window to window
public:
    explicit GridAcc(HWND h) : h_(h) {}
    HRESULT STDMETHODCALLTYPE GetWindow(HWND* h) override { *h = h_; return S_OK; }
    HRESULT STDMETHODCALLTYPE ContextSensitiveHelp(WINBOOL) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, IID_IDispatch) || IsEqualIID(id, kIID_IAccessible)) { *p = static_cast<IAccessible*>(this); AddRef(); return S_OK; }
        if (IsEqualIID(id, kIID_IOleWindow)) { *p = static_cast<IOleWindow*>(this); AddRef(); return S_OK; }
        *p = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = InterlockedDecrement(&refs_); if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* n) override { *n = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** p) override {
        // The workbook window, not this window's frame: NVDA would see the focus there and read "pane" before the cell.
        *p = nullptr;
        return AccessibleObjectFromWindow(GetParent(h_), (DWORD)OBJID_CLIENT, kIID_IAccessible, (void**)p) == S_OK ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(LONG* n) override { *n = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT v, IDispatch** p) override { *p = nullptr; return v.vt == VT_I4 ? S_FALSE : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT v, BSTR* s) override { return Give(v, s); }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT, BSTR* s) override { *s = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* s) override { *s = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT v, VARIANT* r) override {
        r->vt = VT_I4;
        r->lVal = v.lVal == CHILDID_SELF ? ROLE_SYSTEM_PANE : ROLE_SYSTEM_CELL;
        return v.vt == VT_I4 ? S_OK : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT v, VARIANT* r) override {
        r->vt = VT_I4;
        bool focus = GetFocus() == h_;
        r->lVal = STATE_SYSTEM_FOCUSABLE | (focus && v.lVal == g_id ? STATE_SYSTEM_FOCUSED : 0);  // the cell has it, not the pane around it
        return v.vt == VT_I4 ? S_OK : E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* s) override { *s = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR* s, VARIANT, LONG*) override { *s = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* s) override { *s = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* v) override {
        v->vt = VT_EMPTY;
        if (GetFocus() != h_) return S_FALSE;
        v->vt = VT_I4;
        v->lVal = g_id;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* v) override { v->vt = VT_I4; v->lVal = g_id; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT, BSTR* s) override { *s = nullptr; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE accSelect(LONG f, VARIANT) override { if (f & SELFLAG_TAKEFOCUS) SetFocus(h_); return S_OK; }
    HRESULT STDMETHODCALLTYPE accLocation(LONG* x, LONG* y, LONG* w, LONG* t, VARIANT v) override {
        RECT r;
        GetWindowRect(h_, &r);
        if (v.vt == VT_I4 && v.lVal != CHILDID_SELF && g_place) g_place(r);
        *x = r.left;
        *y = r.top;
        *w = r.right - r.left;
        *t = r.bottom - r.top;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(LONG, VARIANT, VARIANT* v) override { v->vt = VT_EMPTY; return S_FALSE; }
    HRESULT STDMETHODCALLTYPE accHitTest(LONG x, LONG y, VARIANT* v) override {
        RECT r;
        GetWindowRect(h_, &r);
        POINT p{x, y};
        v->vt = VT_EMPTY;
        if (!PtInRect(&r, p)) return S_FALSE;
        v->vt = VT_I4;
        v->lVal = CHILDID_SELF;
        if (g_place) { g_place(r); if (PtInRect(&r, p)) v->lVal = g_id; }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return DISP_E_MEMBERNOTFOUND; }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return DISP_E_MEMBERNOTFOUND; }

private:
    virtual ~GridAcc() {}
    HRESULT Give(VARIANT v, BSTR* s) {
        *s = nullptr;
        if (v.vt != VT_I4) return E_INVALIDARG;
        const std::wstring* t = v.lVal == CHILDID_SELF ? nullptr : Text(v.lVal);
        if (!t || t->empty()) return S_FALSE;
        *s = SysAllocStringLen(t->data(), (UINT)t->size());
        return *s ? S_OK : E_OUTOFMEMORY;
    }
    HWND h_;
    LONG refs_ = 1;
};

LRESULT GridObject(HWND grid, WPARAM w, LPARAM l) {
    if ((DWORD)l != (DWORD)OBJID_CLIENT) return DefWindowProcW(grid, WM_GETOBJECT, w, l);
    GridAcc* a = new GridAcc(grid);
    LRESULT r = LresultFromObject(kIID_IAccessible, w, static_cast<IAccessible*>(a));
    a->Release();
    return r;
}

void GridFocus(HWND grid, const std::wstring& text) {
    if (++g_id > 1000000) g_id = 1;
    auto& c = g_cells[g_id % kKeep];
    c.id = g_id;
    c.text = text;
    GridTell(grid);
}

void GridTell(HWND grid) {
    if (GetFocus() == grid) NotifyWinEvent(EVENT_OBJECT_FOCUS, grid, OBJID_CLIENT, g_id);
}

void GridText(const std::wstring& text) {
    if (g_id) g_cells[g_id % kKeep].text = text;
}
