#include "xml.h"

#include <windows.h>
#include <cstring>

static inline bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool XmlReader::Next(XTok& t) {
    for (;;) {
        t.attrs.clear();
        t.selfClose = false;
        if (pos_ >= n_) { t.type = XTok::END_OF_FILE; t.begin = t.end = n_; return false; }
        size_t start = pos_;
        if (s_[pos_] != '<') {
            const char* lt = static_cast<const char*>(memchr(s_ + pos_, '<', n_ - pos_));
            size_t e = lt ? (size_t)(lt - s_) : n_;
            t.type = XTok::TEXT;
            t.begin = start;
            t.end = e;
            t.text = std::string_view(s_ + start, e - start);
            pos_ = e;
            return true;
        }
        // markup
        if (pos_ + 1 < n_ && (s_[pos_ + 1] == '?' || s_[pos_ + 1] == '!')) {
            if (n_ - pos_ >= 4 && memcmp(s_ + pos_, "<!--", 4) == 0) {
                size_t e = std::string_view(s_, n_).find("-->", pos_ + 4);
                pos_ = e == std::string_view::npos ? n_ : e + 3;
                continue;
            }
            if (n_ - pos_ >= 9 && memcmp(s_ + pos_, "<![CDATA[", 9) == 0) {
                size_t e = std::string_view(s_, n_).find("]]>", pos_ + 9);
                if (e == std::string_view::npos) e = n_;
                t.type = XTok::TEXT;
                t.begin = start;
                t.end = e + 3 > n_ ? n_ : e + 3;
                t.text = std::string_view(s_ + pos_ + 9, e - pos_ - 9);
                pos_ = t.end;
                return true;
            }
            const char* gt = static_cast<const char*>(memchr(s_ + pos_, '>', n_ - pos_));
            pos_ = gt ? (size_t)(gt - s_) + 1 : n_;
            continue;
        }
        size_t p = pos_ + 1;
        bool close = false;
        if (p < n_ && s_[p] == '/') { close = true; ++p; }
        size_t ns = p;
        while (p < n_ && !IsSpace(s_[p]) && s_[p] != '>' && s_[p] != '/') ++p;
        t.name = std::string_view(s_ + ns, p - ns);
        if (close) {
            const char* gt = static_cast<const char*>(memchr(s_ + p, '>', n_ - p));
            pos_ = gt ? (size_t)(gt - s_) + 1 : n_;
            t.type = XTok::END;
            t.begin = start;
            t.end = pos_;
            return true;
        }
        // attributes
        for (;;) {
            while (p < n_ && IsSpace(s_[p])) ++p;
            if (p >= n_) break;
            if (s_[p] == '>') { ++p; break; }
            if (s_[p] == '/') { t.selfClose = true; ++p; while (p < n_ && s_[p] != '>') ++p; ++p; break; }
            size_t an = p;
            while (p < n_ && s_[p] != '=' && !IsSpace(s_[p]) && s_[p] != '>' && s_[p] != '/') ++p;
            std::string_view aname(s_ + an, p - an);
            while (p < n_ && IsSpace(s_[p])) ++p;
            if (p < n_ && s_[p] == '=') {
                ++p;
                while (p < n_ && IsSpace(s_[p])) ++p;
                if (p < n_ && (s_[p] == '"' || s_[p] == '\'')) {
                    char q = s_[p++];
                    size_t vs = p;
                    while (p < n_ && s_[p] != q) ++p;
                    t.attrs.push_back({aname, std::string_view(s_ + vs, p - vs)});
                    ++p;
                }
            } else if (aname.empty()) {
                ++p;
            }
        }
        pos_ = p > n_ ? n_ : p;
        t.type = XTok::START;
        t.begin = start;
        t.end = pos_;
        return true;
    }
}

size_t XmlReader::SkipElement(const XTok& start) {
    if (start.selfClose) return start.end;
    int depth = 1;
    XTok t;
    while (Next(t)) {
        if (t.type == XTok::START && !t.selfClose) ++depth;
        else if (t.type == XTok::END && --depth == 0) return t.end;
    }
    return n_;
}

static void AppendUtf8(std::string& o, unsigned long cp) {
    if (cp < 0x80) o.push_back((char)cp);
    else if (cp < 0x800) { o.push_back((char)(0xC0 | (cp >> 6))); o.push_back((char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
        o.push_back((char)(0xE0 | (cp >> 12)));
        o.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        o.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        o.push_back((char)(0xF0 | (cp >> 18)));
        o.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        o.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        o.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

std::string XmlUnescape(std::string_view v) {
    if (v.find('&') == std::string_view::npos) return std::string(v);
    std::string o;
    o.reserve(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '&') { o.push_back(v[i]); continue; }
        size_t semi = v.find(';', i);
        if (semi == std::string_view::npos || semi - i > 10) { o.push_back('&'); continue; }
        std::string_view ent = v.substr(i + 1, semi - i - 1);
        if (ent == "amp") o.push_back('&');
        else if (ent == "lt") o.push_back('<');
        else if (ent == "gt") o.push_back('>');
        else if (ent == "quot") o.push_back('"');
        else if (ent == "apos") o.push_back('\'');
        else if (!ent.empty() && ent[0] == '#') {
            unsigned long cp = (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X'))
                                   ? strtoul(std::string(ent.substr(2)).c_str(), nullptr, 16)
                                   : strtoul(std::string(ent.substr(1)).c_str(), nullptr, 10);
            AppendUtf8(o, cp);
        } else { o.append(v.substr(i, semi - i + 1)); }
        i = semi;
    }
    return o;
}

std::string XmlEscape(const std::string& s, bool attr) {
    std::string o;
    o.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': if (attr) o += "&quot;"; else o.push_back(c); break;
        default:
            if ((unsigned char)c < 0x20 && c != '\t' && c != '\n' && c != '\r') break;  // invalid in XML
            o.push_back(c);
        }
    }
    return o;
}

std::wstring Utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::string XmlEscapeW(const std::wstring& w, bool attr) { return XmlEscape(WideToUtf8(w), attr); }

std::wstring CollectText(std::string_view xml, std::string_view tag) {
    XmlReader r(xml.data(), xml.size());
    XTok t;
    std::string out;
    int depth = 0;
    while (r.Next(t)) {
        if (t.type == XTok::START && t.name == tag && !t.selfClose) ++depth;
        else if (t.type == XTok::END && t.name == tag && depth > 0) --depth;
        else if (t.type == XTok::TEXT && depth > 0) out += XmlUnescape(t.text);
    }
    return Utf8ToWide(out);
}

int ToInt(std::string_view v, int def) {
    if (v.empty()) return def;
    std::string s(v);
    char* e = nullptr;
    double d = strtod(s.c_str(), &e);
    if (e == s.c_str()) return def;
    return (int)d;
}
