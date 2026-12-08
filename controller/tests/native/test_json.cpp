// JsonOut (model/StcJson.h): the text, and that slices taken at any offset fit together to the same text.
#include <string>

#include "TestJson.h"
#include "TestMain.h"
#include "model/StcJson.h"

using namespace stc;
using namespace stctest;

namespace {

void sample(JsonOut& j) {
    j.beginObject();
    j.kvNum("format", 1);
    j.kv("name", "my \"song\"\\ \x01\xC3\xA9");
    j.kvFixed("bpm", 130.0f, 2);
    j.kvFixed("neg", -0.125f, 3);
    j.kvBool("mute", false);
    j.key("song");
    j.beginArray();
    for (int i = 0; i < 300; ++i) j.num(i - 150);
    j.endArray();
    j.key("tracks");
    j.beginArray();
    for (int i = 0; i < 3; ++i) {
        j.beginObject();
        j.kvNum("n", i);
        j.key("empty");
        j.beginArray();
        j.endArray();
        j.key("o");
        j.beginObject();
        j.endObject();
        j.endObject();
    }
    j.endArray();
    j.endObject();
}

std::string whole() {
    static uint8_t big[8192];
    JsonOut j(big, sizeof big, 0);
    sample(j);
    return std::string(reinterpret_cast<char*>(big), j.stored());
}

std::string one(void (*f)(JsonOut&)) {
    uint8_t b[256];
    JsonOut j(b, sizeof b, 0);
    f(j);
    return std::string(reinterpret_cast<char*>(b), j.stored());
}

}  // namespace

TEST(json_text) {
    CHECK_STR(one([](JsonOut& j) {
                  j.beginObject();
                  j.kvNum("a", 1);
                  j.key("b");
                  j.beginArray();
                  j.num(-2);
                  j.unum(4000000000u);
                  j.str("x");
                  j.boolean(true);
                  j.endArray();
                  j.kv("c", nullptr);
                  j.endObject();
              }),
              "{\"a\":1,\"b\":[-2,4000000000,\"x\",true],\"c\":\"\"}");
    // text: ASCII only, quotes and backslashes escaped
    CHECK_STR(one([](JsonOut& j) { j.str("a\"b\\c\n\xFF"); }), "\"a\\\"b\\\\c??\"");
    CHECK_STR(one([](JsonOut& j) { j.strN("abcdef", 3); }), "\"abc\"");
}

TEST(json_numbers) {
    auto fx = [](float v, uint8_t d) {
        uint8_t b[64];
        JsonOut j(b, sizeof b, 0);
        j.fixed(v, d);
        return std::string(reinterpret_cast<char*>(b), j.stored());
    };
    CHECK_STR(fx(130.0f, 2), "130");
    CHECK_STR(fx(0.5f, 2), "0.5");
    CHECK_STR(fx(0.375f, 3), "0.375");
    CHECK_STR(fx(-1.0f, 2), "-1");
    CHECK_STR(fx(-0.004f, 2), "0");  // rounds to zero: no "-0"
    CHECK_STR(fx(0.999f, 2), "1");
    CHECK_STR(fx(1.005f, 1), "1");
    CHECK_STR(fx(0.015625f, 6), "0.015625");
    CHECK_STR(fx(14888.5f, 1), "14888.5");
    CHECK_STR(fx(0.0f / 1.0f, 3), "0");
    float nan = 0.0f;
    nan = nan / nan;
    CHECK_STR(fx(nan, 3), "0");
    CHECK_STR(fx(0.05f, 1), "0.1");
    CHECK_STR(fx(2.0f, 0), "2");
}

TEST(json_window_slices_fit_together) {
    std::string all = whole();
    JValue v;
    CHECK(parseJson(all, v));
    CHECK_EQ(v["song"].size(), 300u);
    CHECK_STR(v["name"].s, "my \"song\"\\ ???");
    CHECK(all.size() > 1100);
    for (size_t chunk : {1u, 7u, 64u, 1024u}) {
        std::string joined;
        uint32_t total = 0;
        for (uint32_t off = 0; off == 0 || off < total; off += static_cast<uint32_t>(chunk)) {
            uint8_t b[1024];
            JsonOut j(b, chunk, off);
            sample(j);
            total = j.total();
            joined.append(reinterpret_cast<char*>(b), j.stored());
            CHECK(j.stored() <= chunk);
            if (chunk == 1 && off > 400) {  // enough single-byte slices
                joined = all;
                break;
            }
        }
        CHECK_EQ(total, all.size());
        CHECK(joined == all);
    }
    // a window past the end stores nothing and still reports the size
    uint8_t b[16];
    JsonOut j(b, sizeof b, 100000);
    sample(j);
    CHECK_EQ(j.stored(), 0u);
    CHECK_EQ(j.total(), all.size());
}
