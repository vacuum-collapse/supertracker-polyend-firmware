// A small JSON reader for the tests of the project import: parses the text the firmware writes into a tree.
#pragma once

#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace stctest {

struct JValue {
    enum K { NUL, BOOL, NUM, STR, ARR, OBJ } k = NUL;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<JValue> a;
    std::vector<std::pair<std::string, JValue>> o;

    bool has(const std::string& key) const {
        for (const auto& kv : o)
            if (kv.first == key) return true;
        return false;
    }
    const JValue& operator[](const std::string& key) const {
        static const JValue none;
        for (const auto& kv : o)
            if (kv.first == key) return kv.second;
        return none;
    }
    const JValue& operator[](size_t i) const {
        static const JValue none;
        return i < a.size() ? a[i] : none;
    }
    size_t size() const { return k == ARR ? a.size() : o.size(); }
};

// Returns false when the text is not one JSON value (strict: no spaces expected, as the firmware writes none).
inline bool parseJson(const std::string& t, JValue& out) {
    size_t p = 0;
    struct P {
        const std::string& t;
        size_t& p;
        bool value(JValue& v) {
            if (p >= t.size()) return false;
            char c = t[p];
            if (c == '{') {
                v.k = JValue::OBJ;
                ++p;
                if (p < t.size() && t[p] == '}') return ++p, true;
                for (;;) {
                    JValue key, val;
                    if (!str(key.s) || p >= t.size() || t[p++] != ':' || !value(val)) return false;
                    v.o.emplace_back(key.s, val);
                    if (p < t.size() && t[p] == ',') {
                        ++p;
                        continue;
                    }
                    return p < t.size() && t[p++] == '}';
                }
            }
            if (c == '[') {
                v.k = JValue::ARR;
                ++p;
                if (p < t.size() && t[p] == ']') return ++p, true;
                for (;;) {
                    JValue val;
                    if (!value(val)) return false;
                    v.a.push_back(val);
                    if (p < t.size() && t[p] == ',') {
                        ++p;
                        continue;
                    }
                    return p < t.size() && t[p++] == ']';
                }
            }
            if (c == '"') {
                v.k = JValue::STR;
                return str(v.s);
            }
            if (t.compare(p, 4, "true") == 0) return v.k = JValue::BOOL, v.b = true, p += 4, true;
            if (t.compare(p, 5, "false") == 0) return v.k = JValue::BOOL, v.b = false, p += 5, true;
            size_t q = p;
            if (q < t.size() && t[q] == '-') ++q;
            size_t digits = q;
            while (q < t.size() && ((t[q] >= '0' && t[q] <= '9') || t[q] == '.')) ++q;
            if (q == digits) return false;
            v.k = JValue::NUM;
            v.n = std::strtod(t.substr(p, q - p).c_str(), nullptr);
            p = q;
            return true;
        }
        bool str(std::string& s) {
            if (p >= t.size() || t[p] != '"') return false;
            ++p;
            while (p < t.size() && t[p] != '"') {
                if (t[p] == '\\') ++p;
                if (p >= t.size() || t[p] < 0x20 || t[p] > 0x7E) return false;
                s += t[p++];
            }
            return p < t.size() && t[p++] == '"';
        }
    } parser{t, p};
    return parser.value(out) && p == t.size();
}

}  // namespace stctest
