#pragma once
#include <Arduino.h>
#include <Client.h>
#include <StringUtils.h>

// #define GHTTP_HEADERS_LOG Serial
#define GHTTP_HEADERS_TIMEOUT 500

#include "utils/cfg.h"

namespace ghttp {

class HeadersCollector {
   public:
    virtual void header(Text& name, Text& value) = 0;
};

class HeadersParser {
   public:
    HeadersParser(::Client& client, size_t bufsize = 150, HeadersCollector* collector = nullptr) {
        contentType.reserve(50);
        bool connF = 0, typeF = 0, lengthF = 0, encodingF = 0;
        uint8_t* buf = new uint8_t[bufsize];
        if (!buf) return;

        while (client.connected()) {
            GHTTP_ESP_YIELD();
            size_t n = client.readBytesUntil('\n', buf, bufsize);

            if (n == bufsize && buf[n - 1] != '\n') {
                uint32_t tmr = millis();
                while (client.read() != '\n') {
                    GHTTP_ESP_YIELD();
                    if (millis() - tmr >= GHTTP_HEADERS_TIMEOUT) break;
                }
                continue;
            }

            if (!n || buf[n - 1] != '\r') break;  // пустая или не оканчивается на \r
            if (n == 1) {                         // == \r
                valid = true;
                break;
            }

            Text header(buf, n - 1);

#ifdef GHTTP_HEADERS_LOG
            GHTTP_HEADERS_LOG.println(header);
#endif

            int16_t colon = header.indexOf(':');
            if (colon > 0) {
                Text name = header.substring(0, colon);
                Text value = header.substring(colon + 2);  // ": "
                if (collector) collector->header(name, value);
                if (!typeF && headerNameEquals(name, "Content-Type")) {
                    value.addString(contentType);
                    typeF = 1;
                } else if (!lengthF && headerNameEquals(name, "Content-Length")) {
                    length = value.toInt32();
                    lengthF = 1;
                } else if (!encodingF && headerNameEquals(name, "Transfer-Encoding")) {
                    chunked = (value == F("chunked"));
                    encodingF = 1;
                } else if (!connF && headerNameEquals(name, "Connection")) {
                    close = (value == F("close"));
                    connF = 1;
                }
            }
        }
        delete[] buf;
    }

    String contentType;
    size_t length = 0;
    bool close = false;
    bool valid = false;
    bool chunked = false;

    operator bool() {
        return valid;
    }

   private:
    static bool headerNameEquals(const Text& name, const char* expected) {
        size_t i = 0;
        while (expected[i]) {
            if (i >= name.length()) return false;
            char actual = name[i];
            if (actual >= 'A' && actual <= 'Z') actual += 'a' - 'A';
            char wanted = expected[i];
            if (wanted >= 'A' && wanted <= 'Z') wanted += 'a' - 'A';
            if (actual != wanted) return false;
            i++;
        }
        return i == name.length();
    }
};

}  // namespace ghttp
