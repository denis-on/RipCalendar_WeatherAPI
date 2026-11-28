#pragma once
#include <GSON.h>
#include <GyverHTTP.h>

class Weather {
   public:
    Weather() : _hours(0) {
        clear();
    }

    // получить погоду по широте и долготе
    bool get(float lat, float lon, bool use_weather_api, String api_key) {
        const uint8_t max_attempts = 3;
        if (use_weather_api && !api_key.length()) return getWeatherApi(lat, lon, api_key);

        for (uint8_t attempt = 1; attempt <= max_attempts; attempt++) {
            clear();

            bool result = use_weather_api ? getWeatherApi(lat, lon, api_key) : getOpenMeteo(lat, lon);
            if (result) return true;

            if (attempt < max_attempts) {
                delay(500);
            }
        }

        return false;
    }

    // На ESP8266 BearSSL может временно возвращать 0 из available(), хотя
    // Content-Length уже известен. Читаем ответ по длине через readBytes(),
    // который сам дожидается поступления данных.
    String readResponseBody(StreamReader& reader) {
        String body;
        char buffer[128];

        if (reader.isChunked()) {
            // WeatherAPI's one-day response is about 20 KB. Reserve the
            // buffer up front to avoid String heap fragmentation while
            // appending chunk by chunk on ESP8266.
            body.reserve(24000);
            while (reader.available()) {
                size_t got = reader.readBytes(buffer, sizeof(buffer));
                if (!got) break;
                body.concat(buffer, got);
            }
            return body;
        }

        size_t left = reader.length();
        body.reserve(left);
        while (left) {
            size_t want = min(left, sizeof(buffer));
            size_t got = reader.readBytes(buffer, want);
            if (!got) break;
            body.concat(buffer, got);
            left -= got;
        }
        return body;
    }

    // получить погоду Open-Meteo по широте и долготе
    bool getOpenMeteo(float lat, float lon) {
        String url = F("/v1/forecast?latitude=");
        url += String(lat, 4);
        url += F("&longitude=");
        url += String(lon, 4);
        url += F("&hourly=apparent_temperature,weather_code,wind_speed_10m&wind_speed_unit=ms&timeformat=unixtime&timezone=auto&forecast_days=1");

        // Open-Meteo HTTPS endpoint. EspInsecureClient still uses TLS;
        // "insecure" only disables certificate verification.
        ghttp::EspInsecureClient http("api.open-meteo.com", 443);
        http.setTimeout(10000);
        if (!http.request(url)) {
            return false;
        }

        ghttp::Client::Response resp = http.getResponse();
        if (resp.code() != 200) {
            return false;
        }

        String body = readResponseBody(resp.body());
        return parseOpenMeteo(body);
    }

    // получить погоду WeatherAPI.com по широте и долготе
    bool getWeatherApi(float lat, float lon, const String& api_key) {
        if (!api_key.length()) {
            return false;
        }

        String url = F("/v1/forecast.json?key=");
        url += api_key;
        url += F("&q=");
        url += String(lat, 4);
        url += ',';
        url += String(lon, 4);
        url += F("&days=1&aqi=no&alerts=no&lang=ru");

        ghttp::EspInsecureClient http("api.weatherapi.com", 443);
        http.setTimeout(10000);
        const Text request_headers = F("Connection: close\r\nAccept-Encoding: identity\r\n");
        if (!http.request(url, "GET", request_headers)) {
            return false;
        }

        ghttp::Client::Response resp = http.getResponse();
        if (!resp) {
            return false;
        }
        if (resp.code() != 200) {
            return false;
        }

        String body = readResponseBody(resp.body());
        return parseWeatherApi(body);
    }

    // t0..t1 утро, t1.. t2 день, t2.. t3 вечер
    void calcRange(int t0, int t1, int t2, int t3) {
        _calc(t0, t1, 0);
        _calc(t1, t2, 1);
        // In the settings, 0 is a natural way to enter midnight.
        // For an interval ending at midnight it is the 24th hour, not 0.
        if (t3 == 0 && t2 > 0) t3 = 24;
        _calc(t2, t3, 2);
        // Serial.println("t.min\tt.max\twnd.min\tcode.max");
        // for (int i = 0; i < 3; i++) {
        //     Serial.print(temp_min[i]);
        //     Serial.print('\t');
        //     Serial.print(temp_max[i]);
        //     Serial.print('\t');
        //     Serial.print(wind_mid[i]);
        //     Serial.print('\t');
        //     Serial.print(code_max[i]);
        //     Serial.println();
        // }
    }

    const __FlashStringHelper* weatherType(uint8_t code) const {
        if (code == 0) return F("ясно");
        if (code == 1) return F("преимущественно ясно");
        if (code == 2) return F("переменная облачность");
        if (code == 3) return F("пасмурно");
        if (code == 45 || code == 48) return F("туман");
        if (code == 51 || code == 53 || code == 55 || code == 56 || code == 57) return F("морось");
        if (code == 61 || code == 63 || code == 65 || code == 66 || code == 67) return F("дождь");
        if (code == 71 || code == 73 || code == 75 || code == 77) return F("снег");
        if (code == 80 || code == 81 || code == 82) return F("ливень");
        if (code == 85 || code == 86) return F("снегопад");
        if (code == 95 || code == 96 || code == 99) return F("гроза");
        return F("неизвестно");
    }

    float temps[24];
    float winds[24];
    uint8_t codes[24];

    int8_t temp_min[3];
    int8_t temp_max[3];
    int8_t wind_mid[3];
    uint8_t code_max[3];

   private:
    uint8_t _hours;

    void clear() {
        _hours = 0;
        for (int i = 0; i < 24; i++) {
            temps[i] = 0;
            winds[i] = 0;
            codes[i] = 0;
        }
    }

    bool parseOpenMeteo(const String& s) {
        gson::Parser json;
        if (!json.parse(s)) return false;

        gson::Entry hourly = json["hourly"];
        size_t count = hourly["time"].length();
        if (!count || count > 24 || hourly["apparent_temperature"].length() != count ||
            hourly["wind_speed_10m"].length() != count || hourly["weather_code"].length() != count) {
            return false;
        }

        // Keep the original GSON array conversion: indexed toFloat()/toInt()
        // returns zero with the GSON version used by this ESP8266 project.
        hourly["apparent_temperature"].parseTo(temps);
        hourly["wind_speed_10m"].parseTo(winds);
        hourly["weather_code"].parseTo(codes);
        _hours = count;
        return true;
    }

    bool parseWeatherApi(const String& s) {
        // The complete WeatherAPI response contains more than 256 JSON nodes
        // for 24 hourly objects. That exceeds GSON's ESP8266 parent index, so
        // extract only the three fields needed by the display from the hour
        // array instead of building a full document tree.
        int hour_key = s.indexOf(F("\"hour\""));
        if (hour_key < 0) return false;
        int hours_start = s.indexOf('[', hour_key);
        if (hours_start < 0) return false;

        size_t count = 0;
        int cursor = hours_start;
        while (count < 24) {
            int temp_pos = s.indexOf(F("\"temp_c\":"), cursor);
            if (temp_pos < 0) break;

            int next_temp = s.indexOf(F("\"temp_c\":"), temp_pos + 1);
            int object_end = next_temp >= 0 ? next_temp : s.length();
            int wind_pos = s.indexOf(F("\"wind_kph\":"), temp_pos);
            int code_pos = s.indexOf(F("\"code\":"), temp_pos);
            if (wind_pos < 0 || wind_pos >= object_end || code_pos < 0 || code_pos >= object_end) return false;

            float temp;
            float wind;
            int code;
            if (!readNumber(s, temp_pos + 9, temp) || !readNumber(s, wind_pos + 11, wind) ||
                !readInteger(s, code_pos + 7, code)) return false;

            temps[count] = temp;
            // WeatherAPI returns km/h; the display and Open-Meteo use m/s.
            winds[count] = wind / 3.6;
            codes[count] = weatherApiCodeToWmo(code);
            count++;
            cursor = next_temp >= 0 ? next_temp : s.length();
        }

        if (count != 24) return false;
        _hours = count;
        return true;
    }

    bool readNumber(const String& s, int pos, float& value) {
        char buf[20];
        uint8_t len = 0;
        while (pos < (int)s.length() && len < sizeof(buf) - 1) {
            char c = s[pos++];
            if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') {
                buf[len++] = c;
            } else {
                break;
            }
        }
        if (!len) return false;
        buf[len] = 0;
        value = atof(buf);
        return true;
    }

    bool readInteger(const String& s, int pos, int& value) {
        float number;
        if (!readNumber(s, pos, number)) return false;
        value = round(number);
        return true;
    }

    uint8_t weatherApiCodeToWmo(int code) {
        if (code == 1000) return 0;
        if (code == 1003) return 2;
        if (code == 1006 || code == 1009) return 3;
        // WeatherAPI's haze, smoke and dust have no separate image in the
        // project, so use the closest reduced-visibility icon.
        if (code == 1012 || code == 1015 || code == 1018 || code == 1021 || code == 1024 ||
            code == 1027 || code == 1030 || code == 1033 || code == 1036 || code == 1039 ||
            code == 1042 || code == 1045 || code == 1048 || code == 1135 || code == 1147) return 45;
        if (code == 1063 || code == 1150 || code == 1153 || code == 1180 || code == 1183) return 61;
        if (code == 1186 || code == 1189 || code == 1240) return 63;
        if (code == 1192 || code == 1195 || code == 1243 || code == 1246) return 65;
        if (code == 1066 || code == 1210 || code == 1213) return 71;
        if (code == 1216 || code == 1219) return 73;
        if (code == 1114 || code == 1117 || code == 1222 || code == 1225) return 75;
        if (code == 1255) return 85;
        if (code == 1258) return 86;
        if (code == 1072 || code == 1168) return 56;
        if (code == 1171) return 57;
        if (code == 1069 || code == 1204 || code == 1249 || code == 1252) return 66;
        if (code == 1198) return 66;
        if (code == 1201 || code == 1207) return 67;
        if (code == 1237 || code == 1261 || code == 1264) return 77;
        if (code == 1087 || code == 1273 || code == 1276) return 95;
        if (code == 1279) return 96;
        if (code == 1282) return 99;
        return 3;
    }

    void _calc(int t0, int t1, int idx) {
        t0 = constrain(t0, 0, _hours);
        t1 = constrain(t1, t0, _hours);
        wind_mid[idx] = 0;
        code_max[idx] = 0;
        temp_min[idx] = 100;
        temp_max[idx] = -100;

        if (t0 == t1) return;

        for (int t = t0; t < t1; t++) {
            wind_mid[idx] += winds[t];
            code_max[idx] = max(code_max[idx], codes[t]);

            int8_t temp = round(temps[t]);
            temp_min[idx] = min(temp_min[idx], temp);
            temp_max[idx] = max(temp_max[idx], temp);
        }
        wind_mid[idx] /= (t1 - t0);
    }
};
