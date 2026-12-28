// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 AndiBcool (Mesh-Station)
#pragma once
// Mesh-Station: optionales Passwort fuer heikle Aktionen der Webseiten (Firmware wechseln und hochladen,
// Neustart, MeshCore-Einstellungen und -Konsole).
//
// Es liegt im NVS "meshstation" (Schluessel "webpw") und gilt damit fuer beide Firmwares. Ab Werk ist keins
// gesetzt, dann ist alles wie bisher offen. Mitgeschickt wird es im HTTP-Kopf "X-Station-Password".
// Ein eigener Kopf (statt Basic Auth) hat den Vorteil, dass fremde Webseiten im Browser ihn nicht
// unbemerkt mitsenden koennen. Die Verbindung ist http, das Passwort also im Heimnetz mitlesbar.
//
// Wird direkt aus dem NVS gelesen (kein Zwischenspeicher), weil die Datei in mehreren Quelldateien steckt.
//
// Diese Datei ist identisch in der Meshtastic- und der MeshCore-Variante (Quelle: shared/).

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

#define MSA_NS "meshstation"
#define MSA_HEADER "X-Station-Password"
#define MSA_HEADER_NEW "X-Station-New-Password"
#define MSA_MIN 6
#define MSA_MAX 32

// Antworten zweisprachig "deutsch | english"; die Webseiten zeigen nur den passenden Teil.
#define MSA_DENIED "Passwort fehlt oder ist falsch | Password missing or wrong"

static inline String msaStored()
{
    Preferences p;
    String pw;
    if (p.begin(MSA_NS, true)) {
        if (p.isKey("webpw"))
            pw = p.getString("webpw", "");
        p.end();
    }
    return pw;
}

static inline bool msaRequired()
{
    return msaStored().length() > 0;
}

// Ohne gesetztes Passwort ist alles erlaubt.
static inline bool msaOk(const char *given)
{
    String pw = msaStored();
    if (pw.length() == 0)
        return true;
    size_t n = strlen(given);
    uint8_t diff = n != pw.length();
    for (size_t i = 0; i < pw.length(); i++) // immer gleich lang vergleichen
        diff |= (uint8_t)pw[i] ^ (uint8_t)(i < n ? given[i] : 0);
    return diff == 0;
}

// 6 bis 32 sichtbare ASCII-Zeichen ohne Leerzeichen, damit es unveraendert in einen HTTP-Kopf passt
static inline bool msaValid(const char *pw)
{
    size_t n = strlen(pw);
    if (n < MSA_MIN || n > MSA_MAX)
        return false;
    for (; *pw; pw++)
        if (*pw < 33 || *pw > 126)
            return false;
    return true;
}

// pw = nullptr: Passwort entfernen
static inline bool msaStore(const char *pw)
{
    Preferences p;
    if (!p.begin(MSA_NS, false))
        return false;
    bool ok = pw ? p.putString("webpw", pw) == strlen(pw) : (!p.isKey("webpw") || p.remove("webpw"));
    p.end();
    return ok;
}

// Gemeinsamer Ablauf fuer POST /dualboot/password. Liefert den HTTP-Status, msg = Antworttext.
static inline int msaChange(const char *current, const char *wanted, bool clear, const char **msg)
{
    if (!msaOk(current)) {
        *msg = MSA_DENIED;
        return 401;
    }
    if (!clear && !msaValid(wanted)) {
        *msg = "6 bis 32 Zeichen, nur Buchstaben, Ziffern und Sonderzeichen ohne Umlaute und Leerzeichen"
               " | 6 to 32 characters, ASCII letters, digits and symbols, no spaces";
        return 400;
    }
    if (!msaStore(clear ? nullptr : wanted)) {
        *msg = "Speichern fehlgeschlagen | Saving failed";
        return 500;
    }
    *msg = clear ? "Passwort entfernt | Password removed" : "Passwort gespeichert | Password saved";
    return 200;
}

// Haengt weitere Felder an ein fertiges JSON-Objekt an, z. B. fields = "\"protected\":true"
static inline void msaAppendJson(char *buf, size_t n, const char *fields)
{
    size_t len = strlen(buf);
    if (len < 2 || buf[len - 1] != '}' || len + strlen(fields) + 2 > n)
        return;
    snprintf(buf + len - 1, n - len + 1, ",%s}", fields);
}
