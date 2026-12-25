// An in-memory LittleFS with switches to make writing or renaming fail.
#pragma once
#include <algorithm>
#include <map>
#include <string>
#include "Arduino.h"

struct File {
  std::string *data = nullptr;
  size_t at = 0;
  size_t room = (size_t)-1;          // bytes that still fit when writing
  explicit operator bool() const { return data != nullptr; }
  size_t size() const { return data->size(); }
  size_t read(uint8_t *buf, size_t n) {
    n = std::min(n, data->size() - at);
    memcpy(buf, data->data() + at, n);
    at += n;
    return n;
  }
  size_t write(const uint8_t *buf, size_t n) {
    n = std::min(n, room);
    data->append((const char *)buf, n);
    room -= n;
    return n;
  }
  void close() {}
};

struct FakeFS {
  std::map<std::string, std::string> files;
  size_t room = (size_t)-1;
  bool renameFails = false;
  bool begin(bool = false) { return true; }
  bool exists(const char *p) { return files.count(p) != 0; }
  File open(const char *p, const char *mode) {
    File f;
    if (mode[0] == 'w') { files[p].clear(); f.data = &files[p]; f.room = room; }
    else if (exists(p)) f.data = &files[p];
    return f;
  }
  bool rename(const char *from, const char *to) {
    if (renameFails || !exists(from)) return false;
    files[to] = files[from];
    files.erase(from);
    return true;
  }
  bool remove(const char *p) { return files.erase(p) != 0; }
};
inline FakeFS LittleFS;
