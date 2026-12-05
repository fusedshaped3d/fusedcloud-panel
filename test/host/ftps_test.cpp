// Integration test: FtpsClient + remote 3MF reader against fake_ftps_server.py
#include <cstdio>
#include <cstring>
#include <zlib.h>

#include "ftps_client.h"
#include "remote_3mf.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)

static bool zinflate(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen) {
  z_stream z{};
  if (inflateInit2(&z, -15) != Z_OK) return false;
  z.next_in = (Bytef*)in; z.avail_in = (uInt)inLen; z.next_out = out; z.avail_out = (uInt)outLen;
  int r = inflate(&z, Z_FINISH);
  inflateEnd(&z);
  return r == Z_STREAM_END;
}

int main(int argc, char** argv) {
  uint16_t port = (uint16_t)atoi(argv[1]);
  FtpsClient bad;
  CHECK(!bad.connect("127.0.0.1", "00000000", port));
  printf("wrong code -> %s\n", bad.lastError().c_str());

  FtpsClient ftp;
  CHECK(ftp.connect("127.0.0.1", "12345678", port));
  std::vector<RemoteFile> files;
  CHECK(ftp.list("/", files));
  auto pf = ftpPrintableFiles(files);
  printf("root: ");
  for (auto& f : pf) printf("[%s%s %s] ", f.isDir ? "dir " : "", f.name.c_str(), fmtSize(f.size).c_str());
  printf("\n");
  CHECK(pf.size() == 3 && pf[0].name == "cache" && pf[1].name == "Benchy.3mf" && pf[2].name == "old.gcode");
  bool lc = ftp.list("/cache", files); printf("list cache: %d err=%s n=%zu\n", lc, ftp.lastError().c_str(), files.size());
  CHECK(lc && files.size() == 1 && files[0].name == "Bracket set v2.3mf");
  uint64_t sz = 0;
  CHECK(ftp.size("/cache/Bracket set v2.3mf", sz) && sz == files[0].size);

  // ranged read in the middle of the file
  std::vector<uint8_t> part;
  CHECK(ftp.readRange("/Benchy.3mf", 10, 20, part) && part.size() == 20);

  Remote3mf f;
  CHECK(remote3mfOpen(ftp, "/cache/Bracket set v2.3mf", sz, f, zinflate));
  CHECK(f.plates.size() == 2 && f.slice.size() == 2 && !f.slice.empty() && f.slice[0].objects.size() == 2);
  if (!f.slice.empty())
    printf("plates %zu, plate1 %d s, %.1f g, %zu filaments\n", f.plates.size(), f.slice[0].predictionSec,
           f.slice[0].weightG, f.slice[0].filaments.size());
  else
    printf("plates %zu, entries %zu, no slice info (%s)\n", f.plates.size(), f.entries.size(), ftp.lastError().c_str());
  std::vector<uint8_t> png;
  const ZipEntry* t = plateThumbnail(f.entries, 1);
  CHECK(t && remote3mfRead(ftp, f, *t, png, zinflate) && png.size() == t->size && !memcmp(png.data() + 1, "PNG", 3));
  FILE* o = fopen("/tmp/plate1_from_ftps.png", "wb"); fwrite(png.data(), 1, png.size(), o); fclose(o);
  // reading again over the same control connection still works
  CHECK(ftp.list("/", files));
  ftp.quit();
  printf("%d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
// (file service checks are in ftps_service_test.cpp)
