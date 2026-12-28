// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
#pragma once
// Mesh-Station: Hinweis auf neue offizielle (stabile) Firmware-Versionen.
//
// Ein eigener Task fragt nach dem WLAN-Start (und dann alle 24 h) bei GitHub nach der neuesten stabilen
// Version von Meshtastic (Releases ohne "prerelease") und MeshCore (Tags "room-server-v...").
// Das Ergebnis liegt im NVS "meshstation" und ist damit fuer beide Firmwares lesbar:
//   v_mt / v_mc   laufende Version (schreibt jede Firmware beim Start selbst)
//   l_mt / l_mc   neueste stabile Version auf GitHub
//   u_ts / u_ok   Zeitpunkt (Unix) und Erfolg der letzten Pruefung
// Es wird nur gelesen und angezeigt, nichts automatisch installiert.
// Das TLS-Zertifikat wird nicht geprueft (setInsecure): es geht nur um eine Versionsnummer.
//
// Diese Datei ist identisch in der Meshtastic- und der MeshCore-Variante (Quelle: shared/).

#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

#define MSU_NS "meshstation"
#define MSU_URL_MESHTASTIC "https://api.github.com/repos/meshtastic/firmware/releases/latest"   // GitHub liefert hier nur stabile Releases
#define MSU_URL_MESHCORE "https://api.github.com/repos/meshcore-dev/MeshCore/releases?per_page=15"
#define MSU_INTERVAL_MS (24UL * 3600UL * 1000UL)
#define MSU_RETRY_MS (3600UL * 1000UL)

// Gemeinsamer Zustand. Bewusst in einer inline-Funktion (nicht "static" auf Dateiebene): unter Meshtastic
// binden zwei Quelldateien diesen Kopf ein (Pruef-Task und Webserver) und muessen dieselben Werte sehen.
struct MsuState {
    volatile bool checkNow = false;
    volatile bool checking = false;
    volatile uint32_t busyAt = 0; // millis() des letzten Upload-Blocks, 0 = kein Upload
};
inline MsuState &msuState()
{
    static MsuState s;
    return s;
}

// Bei jedem Block eines Firmware-Uploads aufrufen: solange (und 30 s danach) startet keine Pruefung.
static inline void msuUploadActive()
{
    msuState().busyAt = millis() | 1;
}
static inline bool msuUploadBusy()
{
    uint32_t t = msuState().busyAt;
    return t && millis() - t < 30000;
}

// Laufende Version im NVS ablegen (nur bei Aenderung schreiben)
static inline void msuStoreRunningVersion(bool meshtastic, const char *ver)
{
    Preferences p;
    if (!p.begin(MSU_NS, false))
        return;
    const char *key = meshtastic ? "v_mt" : "v_mc";
    if (p.getString(key, "") != ver)
        p.putString(key, ver);
    p.end();
}

// Liest die Release-Liste als Datenstrom und liefert das erste Release, dessen Tag mit prefix beginnt
// und das kein Vorab-Release ist. Kein JSON-Parser noetig, die Antwort kann gross sein.
static inline bool msuFetchStableTag(const char *url, const char *prefix, char *out, size_t outLen)
{
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(15);
    HTTPClient http;
    http.useHTTP10(true); // keine Chunked-Antwort, Strom direkt lesbar
    http.setTimeout(15000);
    if (!http.begin(client, url))
        return false;
    http.setUserAgent("mesh-station");
    http.addHeader("Accept", "application/vnd.github+json");
    int code = http.GET();
    if (code != 200) {
        http.end();
        return false;
    }
    WiFiClient *s = http.getStreamPtr();
    static const char K_TAG[] = "\"tag_name\":";
    static const char K_PRE[] = "\"prerelease\":";
    size_t mTag = 0, mPre = 0;
    char tag[48] = "";
    size_t tagLen = 0;
    bool inTag = false, afterKey = false, found = false;
    uint32_t deadline = millis() + 30000;
    uint32_t count = 0;
    while ((s->connected() || s->available()) && (int32_t)(millis() - deadline) < 0) {
        int c = s->read();
        if (c < 0) {
            delay(5);
            continue;
        }
        // Regelmaessig abgeben: die Antwort ist gross, sonst kommt der Leerlauf-Task auf diesem Kern
        // nicht dran und der Watchdog startet die Station neu.
        if ((++count & 0xFF) == 0)
            delay(2);
        if (afterKey) { // Leerzeichen zwischen ':' und '"' erlauben (GitHub formatiert je nach Anfrage)
            if (c == '"') {
                afterKey = false;
                inTag = true;
                tagLen = 0;
            } else if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
                afterKey = false;
            }
            continue;
        }
        if (inTag) {
            if (c == '"') {
                tag[tagLen] = 0;
                inTag = false;
            } else if (tagLen < sizeof(tag) - 1) {
                tag[tagLen++] = (char)c;
            }
            continue;
        }
        // "tag_name":  erkennen
        mTag = (c == K_TAG[mTag]) ? mTag + 1 : (c == K_TAG[0] ? 1 : 0);
        if (mTag == sizeof(K_TAG) - 1) {
            mTag = 0;
            afterKey = true;
            continue;
        }
        // "prerelease":  -> naechstes Zeichen t/f bezieht sich auf den zuletzt gelesenen Tag
        mPre = (c == K_PRE[mPre]) ? mPre + 1 : (c == K_PRE[0] ? 1 : 0);
        if (mPre == sizeof(K_PRE) - 1) {
            mPre = 0;
            int v;
            do {
                v = s->read();
                if (v < 0)
                    delay(2);
            } while (v == ' ' || v == '\n' || v == '\r' || (v < 0 && (s->connected() || s->available())));
            if (v == 'f' && tag[0] && strncmp(tag, prefix, strlen(prefix)) == 0) {
                strncpy(out, tag, outLen - 1);
                out[outLen - 1] = 0;
                found = true;
                break;
            }
            tag[0] = 0;
        }
    }
    http.end();
    return found;
}

// "v2.8.4.85b7877", "2.8.4.85b7877", "room-server-v1.19.0" -> Zahlen und optionaler Commit-Hash
static inline void msuParse(const char *s, int num[3], char *hash, size_t hashLen)
{
    num[0] = num[1] = num[2] = 0;
    hash[0] = 0;
    while (*s && !isdigit((unsigned char)*s))
        s++;
    for (int i = 0; i < 3 && *s; i++) {
        num[i] = atoi(s);
        while (isdigit((unsigned char)*s))
            s++;
        if (*s == '.')
            s++;
        else
            break;
    }
    // Rest bis zum ersten Nicht-Hex-Zeichen ist der Commit-Hash (nur bei Meshtastic)
    size_t n = 0;
    while (*s && isxdigit((unsigned char)*s) && n < hashLen - 1)
        hash[n++] = *s++;
    hash[n] = 0;
}

// Neuer als die laufende Version? Gleiche Nummer mit anderem Commit zaehlt auch (laufende Vorabversion).
static inline bool msuIsNewer(const char *running, const char *latest)
{
    if (!running[0] || !latest[0])
        return false;
    int a[3], b[3];
    char ha[16], hb[16];
    msuParse(running, a, ha, sizeof(ha));
    msuParse(latest, b, hb, sizeof(hb));
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i])
            return b[i] > a[i];
    return ha[0] && hb[0] && strncmp(ha, hb, 7) != 0;
}

static void msuTask(void *)
{
    uint32_t next = 0;
    bool first = true;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        if (WiFi.status() != WL_CONNECTED)
            continue;
        if (first) {
            vTaskDelay(pdMS_TO_TICKS(20000)); // Start abwarten
            first = false;
        } else if (!msuState().checkNow && (int32_t)(millis() - next) < 0) {
            continue;
        }
        while (msuUploadBusy()) // nicht gleichzeitig mit einem Firmware-Upload
            vTaskDelay(pdMS_TO_TICKS(1000));
        msuState().checkNow = false;
        msuState().checking = true;
        char mt[48] = "", mc[48] = "";
        bool okMt = msuFetchStableTag(MSU_URL_MESHTASTIC, "v", mt, sizeof(mt));
        bool okMc = msuFetchStableTag(MSU_URL_MESHCORE, "room-server-v", mc, sizeof(mc));
        Preferences p;
        if (p.begin(MSU_NS, false)) {
            if (okMt)
                p.putString("l_mt", mt);
            if (okMc)
                p.putString("l_mc", mc);
            p.putUInt("u_ts", (uint32_t)time(nullptr));
            p.putBool("u_ok", okMt && okMc);
            p.end();
        }
        Serial.printf("Mesh-Station: Update-Pruefung Meshtastic %s, MeshCore %s\n", okMt ? mt : "Fehler", okMc ? mc : "Fehler");
        msuState().checking = false;
        next = millis() + ((okMt && okMc) ? MSU_INTERVAL_MS : MSU_RETRY_MS);
    }
}

// Beim Start aufrufen: laufende Version merken und den Pruef-Task starten
static inline void msuBegin(bool meshtastic, const char *runningVersion)
{
    msuStoreRunningVersion(meshtastic, runningVersion);
    static bool started = false;
    if (!started) {
        started = true;
        xTaskCreatePinnedToCore(msuTask, "msupdate", 10240, nullptr, 1, nullptr, 0);
    }
}

// JSON-Objekt fuer die Webseiten und Home Assistant
static inline void msuJson(char *out, size_t n)
{
    Preferences p;
    String vmt, vmc, lmt, lmc;
    uint32_t ts = 0;
    bool ok = false;
    if (p.begin(MSU_NS, true)) {
        vmt = p.getString("v_mt", "");
        vmc = p.getString("v_mc", "");
        lmt = p.getString("l_mt", "");
        lmc = p.getString("l_mc", "");
        ts = p.getUInt("u_ts", 0);
        ok = p.getBool("u_ok", false);
        p.end();
    }
    snprintf(out, n,
             "{\"versions\":{\"meshtastic\":\"%s\",\"meshcore\":\"%s\"},\"latest\":{\"meshtastic\":\"%s\",\"meshcore\":\"%s\"},"
             "\"update\":{\"meshtastic\":%s,\"meshcore\":%s},\"checked\":%u,\"ok\":%s,\"checking\":%s}",
             vmt.c_str(), vmc.c_str(), lmt.c_str(), lmc.c_str(), msuIsNewer(vmt.c_str(), lmt.c_str()) ? "true" : "false",
             msuIsNewer(vmc.c_str(), lmc.c_str()) ? "true" : "false", (unsigned)ts, ok ? "true" : "false",
             msuState().checking ? "true" : "false");
}

// Haengt ",\"updates\":{...}" an ein fertiges JSON-Objekt (z. B. aus dualbootInfoJson) an
static inline void msuAppendToInfo(char *buf, size_t n)
{
    size_t len = strlen(buf);
    if (len < 2 || buf[len - 1] != '}')
        return;
    buf[len - 1] = 0;
    len--;
    len += snprintf(buf + len, n - len, ",\"updates\":");
    msuJson(buf + len, n - len - 1);
    strncat(buf, "}", n - strlen(buf) - 1);
}
