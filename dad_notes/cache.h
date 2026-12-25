// The last good copy of the sheet, kept in the data partition so the dial can browse it without Wi-Fi.
#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <string>

constexpr const char *CACHE_PATH = "/notes.csv";
constexpr const char *CACHE_TMP = "/notes.tmp";

inline bool cacheBegin() { return LittleFS.begin(true); }   // formats the partition the first time

inline bool cacheExists() { return LittleFS.exists(CACHE_PATH); }

inline bool cacheLoad(std::string &csv) {
  if (!cacheExists()) return false;
  File f = LittleFS.open(CACHE_PATH, "r");
  if (!f) return false;
  csv.resize(f.size());
  const size_t n = csv.empty() ? 0 : f.read((uint8_t *)&csv[0], csv.size());
  f.close();
  return n == csv.size();
}

// Compared in small chunks, so a big sheet is never held in memory twice.
inline bool cacheMatches(const std::string &csv) {
  if (!cacheExists()) return false;
  File f = LittleFS.open(CACHE_PATH, "r");
  if (!f || f.size() != csv.size()) return false;
  uint8_t chunk[256];
  for (size_t at = 0; at < csv.size();) {
    const size_t want = csv.size() - at < sizeof chunk ? csv.size() - at : sizeof chunk;
    const size_t n = f.read(chunk, want);
    if (!n || memcmp(chunk, csv.data() + at, n) != 0) return false;
    at += n;
  }
  return true;
}

// Writes only when the sheet changed. The rename swaps the file in one step, so a power cut leaves the old copy.
// False when the new sheet could not be saved.
inline bool cacheSave(const std::string &csv) {
  if (cacheMatches(csv)) return true;
  File f = LittleFS.open(CACHE_TMP, "w");
  if (f) {
    const bool whole = f.write((const uint8_t *)csv.data(), csv.size()) == csv.size();
    f.close();
    if (whole && LittleFS.rename(CACHE_TMP, CACHE_PATH)) return true;
  }
  Serial.println("could not save the sheet");
  return false;
}

inline void cacheClear() {
  if (cacheExists()) LittleFS.remove(CACHE_PATH);
  if (LittleFS.exists(CACHE_TMP)) LittleFS.remove(CACHE_TMP);
}
