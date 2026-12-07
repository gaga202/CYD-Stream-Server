/**
 * Datei    Util.h
 *
 * Zweck    Kleine Helfer für UTF-8-Texte (Titel, Interpreten, Dateinamen).
 *          Alle Texte werden intern als UTF-8 gehalten: Die Fonts des Displays
 *          (LovyanGFX) dekodieren UTF-8, und das Radio zeigt die ICY-Titel
 *          ebenfalls als UTF-8 an.
 */
#pragma once
#include <Arduino.h>

/** Hängt einen Unicode-Codepoint als UTF-8 an. */
inline void appendUtf8(String &s, uint32_t cp)
{
  if (cp < 0x80)
  {
    s += (char)cp;
  }
  else if (cp < 0x800)
  {
    s += (char)(0xC0 | (cp >> 6));
    s += (char)(0x80 | (cp & 0x3F));
  }
  else if (cp < 0x10000)
  {
    s += (char)(0xE0 | (cp >> 12));
    s += (char)(0x80 | ((cp >> 6) & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
  }
  else
  {
    s += (char)(0xF0 | (cp >> 18));
    s += (char)(0x80 | ((cp >> 12) & 0x3F));
    s += (char)(0x80 | ((cp >> 6) & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
  }
}

/** Kürzt auf höchstens maxBytes, ohne ein UTF-8-Zeichen zu zerschneiden. */
inline void utf8Truncate(String &s, size_t maxBytes)
{
  if (s.length() <= maxBytes) return;
  size_t n = maxBytes;
  while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80) n--;   // nicht mitten in einem Zeichen schneiden
  s.remove(n);
}

/** Text für JSON-Strings maskieren. */
inline String jsonEscape(const String &s)
{
  String o;
  o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++)
  {
    char c = s[i];
    switch (c)
    {
      case '"':  o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n";  break;
      case '\r': o += "\\r";  break;
      case '\t': o += "\\t";  break;
      default:
        if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += c;
    }
  }
  return o;
}

/** Entfernt das letzte UTF-8-Zeichen. */
inline void utf8PopBack(String &s)
{
  if (s.isEmpty()) return;
  int i = s.length() - 1;
  while (i > 0 && ((uint8_t)s[i] & 0xC0) == 0x80) i--;
  s.remove(i);
}
