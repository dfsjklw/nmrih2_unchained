// The part of JSON that the local save and the service's answers need. Keeps order and numbers as written.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace json {
struct Value {
    enum Kind { Null, Bool, Number, String, List, Object } kind = Null;

    bool on = false;
    std::string text;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> fields;
    Value() = default;

    Value(bool b) : kind(Bool), on(b) {}

    Value(const char* s) : kind(String), text(s) {}

    Value(std::string s) : kind(String), text(std::move(s)) {}

    Value(int64_t n) : kind(Number), text(std::to_string(n)) {}

    Value(int n) : Value(int64_t(n)) {}

    static Value Make(Kind k) {
        Value v;
        v.kind = k;
        return v;
    }

    const Value* Find(const std::string& k) const {
        for (auto& f : fields)
            if (f.first == k) return &f.second;
        return nullptr;
    }

    Value& operator[](const std::string& k) {
        if (kind != Object) *this = Make(Object);
        for (auto& f : fields)
            if (f.first == k) return f.second;
        fields.push_back({k, {}});
        return fields.back().second;
    }

    int64_t Int(int64_t none = 0) const {
        if (kind != Number) return none;
        const double d = strtod(text.c_str(), nullptr);
        return std::isfinite(d) && std::abs(d) < 9e15 ? int64_t(d) : none;
    }

    int64_t Int(const std::string& k, int64_t none = 0) const {
        const Value* v = Find(k);
        return v ? v->Int(none) : none;
    }
};

inline void Quote(std::string& o, const std::string& s) {
    o += '"';
    for (char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += c;
        } else if (c == '\n')
            o += "\\n";
        else if (uint8_t(c) < 32) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else
            o += c;
    }
    o += '"';
}

inline void Put(std::string& o, const Value& v) {
    switch (v.kind) {
        case Value::Null:
            o += "null";
            break;
        case Value::Bool:
            o += v.on ? "true" : "false";
            break;
        case Value::Number:
            o += v.text;
            break;
        case Value::String:
            Quote(o, v.text);
            break;
        case Value::List: {
            o += '[';
            for (size_t i = 0; i < v.items.size(); ++i) {
                if (i) o += ',';
                Put(o, v.items[i]);
            }
            o += ']';
            break;
        }
        case Value::Object: {
            o += '{';
            for (size_t i = 0; i < v.fields.size(); ++i) {
                if (i) o += ',';
                Quote(o, v.fields[i].first);
                o += ':';
                Put(o, v.fields[i].second);
            }
            o += '}';
        }
    }
}

inline std::string Text(const Value& v) {
    std::string o;
    Put(o, v);
    return o;
}

struct Reader {
    const char *p, *end;
    int depth = 0;

    void Space() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
    }

    bool Word(const char* w) {
        const char* q = p;
        while (*w)
            if (q >= end || *q++ != *w++) return false;
        p = q;
        return true;
    }

    static void Utf8(std::string& o, uint32_t c) {
        if (c < 0x80)
            o += char(c);
        else if (c < 0x800) {
            o += char(0xc0 | c >> 6);
            o += char(0x80 | (c & 63));
        } else if (c < 0x10000) {
            o += char(0xe0 | c >> 12);
            o += char(0x80 | (c >> 6 & 63));
            o += char(0x80 | (c & 63));
        } else {
            o += char(0xf0 | c >> 18);
            o += char(0x80 | (c >> 12 & 63));
            o += char(0x80 | (c >> 6 & 63));
            o += char(0x80 | (c & 63));
        }
    }

    bool Hex4(uint32_t& c) {
        c = 0;
        for (int i = 0; i < 4; ++i) {
            if (p >= end) return false;
            const char h = *p++;
            const int d = h >= '0' && h <= '9'                 ? h - '0'
                          : (h | 32) >= 'a' && (h | 32) <= 'f' ? (h | 32) - 'a' + 10
                                                               : -1;
            if (d < 0) return false;
            c = c * 16 + uint32_t(d);
        }
        return true;
    }

    bool Str(std::string& o) {
        if (p >= end || *p++ != '"') return false;
        while (p < end) {
            const char c = *p++;
            if (c == '"') return true;
            if (uint8_t(c) < 32) return false;
            if (c != '\\') {
                o += c;
                continue;
            }
            if (p >= end) return false;
            const char e = *p++;
            if (e == 'u') {
                uint32_t a, b;
                if (!Hex4(a)) return false;
                if (a >= 0xd800 && a < 0xdc00) {
                    if (!Word("\\u") || !Hex4(b) || b < 0xdc00 || b > 0xdfff) return false;
                    a = 0x10000 + ((a - 0xd800) << 10) + (b - 0xdc00);
                } else if (a >= 0xdc00 && a < 0xe000)
                    return false;
                Utf8(o, a);
            } else {
                const char *from = "\"\\/bfnrt", *to = "\"\\/\b\f\n\r\t";
                const char* at = e ? strchr(from, e) : nullptr;
                if (!at) return false;
                o += to[at - from];
            }
        }
        return false;
    }

    bool Read(Value& v) {
        Space();
        if (p >= end || depth > 60) return false;
        const char c = *p;
        if (c == '"') {
            v.kind = Value::String;
            return Str(v.text);
        }
        if (Word("null")) {
            v = {};
            return true;
        }
        if (Word("true")) {
            v = Value(true);
            return true;
        }
        if (Word("false")) {
            v = Value(false);
            return true;
        }
        if (c == '[' || c == '{') {
            const bool list = c == '[';
            v = Value::Make(list ? Value::List : Value::Object);
            ++p;
            ++depth;
            Space();
            if (p < end && *p == (list ? ']' : '}')) {
                ++p;
                --depth;
                return true;
            }
            for (;;) {
                std::string k;
                Value x;
                if (!list) {
                    Space();
                    if (!Str(k)) return false;
                    Space();
                    if (p >= end || *p++ != ':') return false;
                }
                if (!Read(x)) return false;
                if (list)
                    v.items.push_back(std::move(x));
                else
                    v.fields.push_back({std::move(k), std::move(x)});
                Space();
                if (p >= end) return false;
                const char s = *p++;
                if (s == ',') continue;
                if (s != (list ? ']' : '}')) return false;
                --depth;
                return true;
            }
        }
        const char* from = p;
        if (p < end && *p == '-') ++p;
        const char* digits = p;
        while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-'))
            ++p;
        if (p == digits || *digits < '0' || *digits > '9') return false;
        v.kind = Value::Number;
        v.text.assign(from, p);
        char* stop;
        strtod(v.text.c_str(), &stop);
        return !*stop;
    }
};

inline bool Parse(const std::string& s, Value& v) {
    Reader r{s.data(), s.data() + s.size()};
    v = {};
    if (!r.Read(v)) return false;
    r.Space();
    return r.p == r.end;
}
}  // namespace json
