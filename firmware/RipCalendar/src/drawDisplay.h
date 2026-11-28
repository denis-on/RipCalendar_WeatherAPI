#pragma once
#include <Arduino.h>
#include <BufferGFX.h>
#include <GyverNTP.h>
#include <Stamp.h>

#include "db.h"
#include "fonts/ubuntub_150.h"
#include "fonts/ubuntuc_16.h"
#include "fonts/ubuntum_18.h"
#include "fonts/ubuntum_22.h"
#include "icons.h"
#include "printer.h"
#include "text/holidays.h"
#include "text/lang.h"
#include "weather.h"

void drawIcon(GyverGFX& gfx, int x, int y, uint8_t code) {
    uint8_t* index_p = (uint8_t*)memchr(icons_index_index, code, sizeof(icons_index_index));
    if (index_p) {
        int index = index_p - icons_index_index;
        gfx.drawImage(x, y, icons_index[index]);
    }
}

void drawNumbers(GyverGFX& gfx, int cx, int y, int8_t tmin, int8_t tmax, int8_t wind) {
    String s;
    if (tmin > 0) s += '+';
    s += tmin;
    s += ".. ";
    if (tmax > 0) s += '+';
    s += tmax;
    gfx.setFont(ubuntum_18);
    uint16_t w = gfx.textWidth(s);
    gfx.setCursor(cx - w / 2, y);
    gfx.println(s);

    s = "";
    s += wind;
    s += " м/с";
    w = gfx.textWidth(s);
    gfx.setCursorX(cx - w / 2);
    gfx.print(s);
}

struct SunTimes {
    bool sunrise;
    bool sunset;
    uint16_t sunriseMinutes;
    uint16_t sunsetMinutes;
};

float normalizeDegrees(float value) {
    while (value < 0) value += 360;
    while (value >= 360) value -= 360;
    return value;
}

bool solarTime(float latitude, float longitude, uint16_t yearDay, int16_t timezone, bool rising, uint16_t& minutes) {
    const float zenith = 90.833f;
    const float pi = 3.14159265359f;
    const float degToRad = pi / 180.0f;
    const float radToDeg = 180.0f / pi;
    float gamma = 2.0f * pi / 365.0f * (yearDay - 0.5f);
    float equationOfTime = 229.18f * (0.000075f + 0.001868f * cos(gamma) - 0.032077f * sin(gamma) -
                                      0.014615f * cos(2.0f * gamma) - 0.040849f * sin(2.0f * gamma));
    float declination = 0.006918f - 0.399912f * cos(gamma) + 0.070257f * sin(gamma) -
                        0.006758f * cos(2.0f * gamma) + 0.000907f * sin(2.0f * gamma) -
                        0.002697f * cos(3.0f * gamma) + 0.001480f * sin(3.0f * gamma);
    float cosHourAngle = (cos(zenith * degToRad) / (cos(latitude * degToRad) * cos(declination))) -
                         tan(latitude * degToRad) * tan(declination);
    if (cosHourAngle > 1.0f || cosHourAngle < -1.0f) return false;

    float hourAngleMinutes = acos(cosHourAngle) * radToDeg / 15.0f * 60.0f;
    float solarNoon = 720.0f - 4.0f * longitude - equationOfTime + timezone * 60.0f;
    float localMinutes = solarNoon + (rising ? -hourAngleMinutes : hourAngleMinutes);
    while (localMinutes < 0) localMinutes += 1440;
    while (localMinutes >= 1440) localMinutes -= 1440;
    minutes = (uint16_t)round(localMinutes);
    if (minutes >= 1440) minutes = 1439;
    return true;
}

SunTimes calculateSunTimes(float latitude, float longitude, const Datime& dt, int16_t timezone) {
    SunTimes result;
    result.sunrise = solarTime(latitude, longitude, dt.yearDay, timezone, true, result.sunriseMinutes);
    result.sunset = solarTime(latitude, longitude, dt.yearDay, timezone, false, result.sunsetMinutes);
    return result;
}

void appendClock(String& text, uint16_t minutes) {
    if (minutes < 600) text += '0';
    text += String(minutes / 60);
    text += ':';
    if (minutes % 60 < 10) text += '0';
    text += String(minutes % 60);
}

String sunLine(const SunTimes& sun) {
    String text = "Восход ";
    if (sun.sunrise) appendClock(text, sun.sunriseMinutes);
    else text += "нет";
    text += ", закат ";
    if (sun.sunset) appendClock(text, sun.sunsetMinutes);
    else text += "нет";
    return text;
}

String sunClockPart(uint16_t minutes, bool hours) {
    uint16_t value = hours ? minutes / 60 : minutes % 60;
    String result;
    if (value < 10) result += '0';
    result += String(value);
    return result;
}

void drawHybridSunLine(GyverGFX& gfx, int y, uint16_t width, const SunTimes& sun) {
    String sunriseHours;
    String sunriseMinutes;
    String sunsetHours;
    String sunsetMinutes;
    if (sun.sunrise) {
        sunriseHours = sunClockPart(sun.sunriseMinutes, true);
        sunriseMinutes = sunClockPart(sun.sunriseMinutes, false);
    }
    if (sun.sunset) {
        sunsetHours = sunClockPart(sun.sunsetMinutes, true);
        sunsetMinutes = sunClockPart(sun.sunsetMinutes, false);
    }

    String sunriseLabel = "Восход ";
    String sunsetLabel = ", закат ";
    String noSun = "нет";
    uint16_t lineWidth = 0;
    gfx.setFont(ubuntuc_16);
    lineWidth += gfx.textWidth(sunriseLabel);
    lineWidth += gfx.textWidth(sun.sunrise ? ":" : noSun);
    lineWidth += gfx.textWidth(sunsetLabel);
    lineWidth += gfx.textWidth(sun.sunset ? ":" : noSun);
    if (sun.sunrise) {
        gfx.setFont(ubuntum_18);
        lineWidth += gfx.textWidth(sunriseHours) + gfx.textWidth(sunriseMinutes);
    }
    if (sun.sunset) {
        gfx.setFont(ubuntum_18);
        lineWidth += gfx.textWidth(sunsetHours) + gfx.textWidth(sunsetMinutes);
    }

    gfx.setCursor((width - lineWidth) / 2, y);
    gfx.setFont(ubuntuc_16);
    gfx.print(sunriseLabel);
    if (sun.sunrise) {
        gfx.setFont(ubuntum_18);
        gfx.print(sunriseHours);
        gfx.setFont(ubuntuc_16);
        gfx.print(':');
        gfx.setFont(ubuntum_18);
        gfx.print(sunriseMinutes);
    } else {
        gfx.print(noSun);
    }
    gfx.setFont(ubuntuc_16);
    gfx.print(sunsetLabel);
    if (sun.sunset) {
        gfx.setFont(ubuntum_18);
        gfx.print(sunsetHours);
        gfx.setFont(ubuntuc_16);
        gfx.print(':');
        gfx.setFont(ubuntum_18);
        gfx.print(sunsetMinutes);
    } else {
        gfx.print(noSun);
    }
    gfx.setFont(ubuntuc_16);
    gfx.println();
}

void drawWeather(GyverGFX& gfx, int8_t* temp_min, int8_t* temp_max, int8_t* wind_mid, uint8_t* code_max) {
    Datime dt(NTP);
    uint16_t gw = gfx.width();
    String s;
    uint16_t w;
    uint16_t curY = 0;

    // day
    gfx.setFont(ubuntub_150);
    s = dt.day;
    w = gfx.textWidth(s);
    gfx.setCursor(gw / 2 - w / 2, curY);
    gfx.print(s);

    // month weekday
    gfx.setFont(ubuntum_22);
    s = "";
    s += months_list[dt.month - 1].f_str();
    s += ", ";
    s += weekdays_list[dt.weekDay - 1].f_str();
    w = gfx.textWidth(s);
    curY = ubuntub_150.lineHeight + 5;
    gfx.setCursor(gw / 2 - w / 2, curY);
    gfx.print(s);
    curY += ubuntum_22.lineHeight + 8;

    // line
    gfx.lineH(curY, 0, gw - 1, 3);
    curY += 5;

    // holidays
    SunTimes sun = calculateSunTimes((float)db[kk::geo_lat], (float)db[kk::geo_lon], dt, (int16_t)db[kk::gmt]);
    drawHybridSunLine(gfx, curY, gw, sun);
    curY = gfx.getCursorY() + 2;
    gfx.setFont(ubuntuc_16);
    gfx.setCursor(0, curY);
    gfx.println(holidays_list[dt.dayIndex()]);
    curY = gfx.getCursorY() + 10;

    // rects
    int strokew = 3;
    int radius = 10;
    int rectw = gw / 3 - strokew * 2;
    int recth = 190;
    gfx.roundRectWH((gw - rectw) / 2, curY, rectw, recth, radius, GFX_STROKE, strokew);
    gfx.roundRectWH(strokew, curY, rectw, recth, radius, GFX_STROKE, strokew);
    gfx.roundRectWH(gw - (rectw + strokew), curY, rectw, recth, radius, GFX_STROKE, strokew);

    // icons & info
    int cx[3];
    cx[0] = strokew + rectw / 2;
    cx[1] = gw / 2;
    cx[2] = gw - cx[0];
    int imgw2 = 128 / 2;

    for (int i = 0; i < 3; i++) {
        drawIcon(gfx, cx[i] - imgw2, curY, code_max[i]);
        drawNumbers(gfx, cx[i], curY + 128, temp_min[i], temp_max[i], wind_mid[i]);
    }
}

void requestAndPrint() {
    Weather w;
    if (!w.get(db[kk::geo_lat], db[kk::geo_lon], db[kk::weather_api], db[kk::weather_api_key])) {
        Serial.println(F("weather unavailable"));
        return;
    }
    w.calcRange(db[kk::time0], db[kk::time1], db[kk::time2], db[kk::time3]);

    const __FlashStringHelper* names[] = {F("утро"), F("день"), F("вечер")};
    for (int i = 0; i < 3; i++) {
        Serial.print(names[i]);
        Serial.print(F(": температура "));
        Serial.print((int)w.temp_min[i]);
        Serial.print(F(".."));
        Serial.print((int)w.temp_max[i]);
        Serial.print(F(" °C, ветер "));
        Serial.print((int)w.wind_mid[i]);
        Serial.print(F(" м/с, "));
        Serial.println(w.weatherType(w.code_max[i]));
    }
    Datime dt(NTP);
    SunTimes sun = calculateSunTimes((float)db[kk::geo_lat], (float)db[kk::geo_lon], dt, (int16_t)db[kk::gmt]);
    Serial.println(sunLine(sun));

    BufferGFX gfx(384, 450);
    if (db[kk::turn180]) gfx.setRotation(2);
    drawWeather(gfx, w.temp_min, w.temp_max, w.wind_mid, w.code_max);
    printer.printBuffer(gfx, db[kk::ttl_mode]);
    if (db[kk::turn180]) printer.println();
    printer.feed(2);
}
