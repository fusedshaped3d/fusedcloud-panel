#include <cstdio>
#include "file_service.h"
void hostFilesPort(uint16_t p);
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)
int main(int argc, char** argv) {
  hostFilesPort((uint16_t)atoi(argv[1]));
  files().setPrinter("127.0.0.1", "12345678");
  files().requestList("/cache");
  FileListing l = files().listing();
  CHECK(l.ok && l.files.size() == 1 && l.version == 1);
  if (l.files.empty()) { std::printf("FAIL: storage empty or unreachable (is the fake server running?)\n"); return 1; }
  files().requestDetails("/cache/" + l.files[0].name, l.files[0].size);
  FileDetails d = files().details();
  CHECK(d.ok && d.plates.size() == 2 && d.thumbs.size() == 2 && d.thumbs[0].size() > 1000 && d.thumbs[1].size() > 1000);
  CHECK(d.slice.size() == 2 && d.slice[0].filaments.size() == 2);
  files().requestDetails("/old.gcode", 4);
  d = files().details();
  CHECK(d.ok && d.plates.size() == 1 && d.thumbs[0].empty());
  // job preview: subtask name -> finds /cache/Bracket set v2.3mf
  files().requestJobPreview("Bracket set v2", "Metadata/plate_2.gcode");
  d = files().jobPreview();
  CHECK(d.ok && d.path == "/cache/Bracket set v2.3mf" && d.thumbs.size() == 2);
  CHECK(plateFromGcodeFile("Metadata/plate_2.gcode") == 2 && plateFromGcodeFile("x") == 1);
  auto cands = jobFileCandidates("Benchy", "/Benchy.3mf");
  CHECK(cands[0] == "/Benchy.3mf" && cands[1] == "/cache/Benchy.3mf");
  files().requestJobPreview("Missing", "");
  CHECK(!files().jobPreview().ok);
  // grid thumbnails over FTPS, also by path only (size 0, as History "Reprint" does)
  {
    std::string p = "/cache/Bracket set v2.3mf";
    files().requestThumbs({{p, 0}, {"/cache/missing.3mf", 0}});
    FileThumb t;
    CHECK(files().thumb(p, t) && t.ok && t.png.size() > 100 && t.predictionSec > 0 && t.plates == 2);
    CHECK(t.colors.size() == 3);
    FileThumb m;
    CHECK(files().thumb("/cache/missing.3mf", m) && m.png.empty());
    uint32_t v = files().thumbsVersion();
    files().requestThumbs({{p, 0}});   // cached: no new fetch
    CHECK(files().thumbsVersion() == v);
    files().requestDetails(p, 0);      // details by path only
    CHECK(files().details().ok && files().details().plates.size() == 2);
  }
  files().setPrinter("127.0.0.1", "99999999");
  files().requestList("/");
  l = files().listing();
  CHECK(!l.ok && !l.error.empty());
  printf("file service: %d checks, %d failed (last error: %s)\n", checks, fails, l.error.c_str());
  return fails;
}
