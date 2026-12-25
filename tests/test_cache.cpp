// The saved copy of the sheet, run against an in-memory file system.
#include <cstdio>
#include <string>
#include "../dad_notes/cache.h"

static int fails = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main() {
  std::string got;
  CHECK(!cacheLoad(got));                                   // nothing saved yet
  CHECK(cacheSave("2026-12-24,a\n"));
  CHECK(cacheLoad(got) && got == "2026-12-24,a\n");
  CHECK(cacheSave("2026-12-24,a\n"));                       // unchanged counts as saved

  LittleFS.room = 5;                                        // storage fills up mid-write
  CHECK(!cacheSave("2026-12-25,b\n"));
  CHECK(cacheLoad(got) && got == "2026-12-24,a\n");         // the old copy survives
  LittleFS.room = (size_t)-1;

  LittleFS.renameFails = true;
  CHECK(!cacheSave("2026-12-25,b\n"));
  CHECK(cacheLoad(got) && got == "2026-12-24,a\n");
  LittleFS.renameFails = false;

  cacheClear();
  CHECK(!cacheLoad(got) && LittleFS.files.empty());

  if (fails == 0) printf("CACHE TESTS PASSED\n");
  return fails ? 1 : 0;
}
