#include "ftp_proto.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

int ftpReplyCode(const std::string& l) {
  if (l.size() < 3 || !isdigit((unsigned char)l[0]) || !isdigit((unsigned char)l[1]) || !isdigit((unsigned char)l[2])) return 0;
  return (l[0] - '0') * 100 + (l[1] - '0') * 10 + (l[2] - '0');
}

bool ftpIsFinalLine(const std::string& l) { return ftpReplyCode(l) && (l.size() == 3 || l[3] == ' '); }

bool ftpParsePasv(const std::string& r, std::string& ip, uint16_t& port) {
  size_t a = r.find('(');
  size_t b = r.find(')', a == std::string::npos ? 0 : a);
  if (a == std::string::npos || b == std::string::npos) return false;
  int n[6];
  if (sscanf(r.c_str() + a + 1, "%d,%d,%d,%d,%d,%d", &n[0], &n[1], &n[2], &n[3], &n[4], &n[5]) != 6) return false;
  for (int v : n) if (v < 0 || v > 255) return false;
  char buf[24];
  snprintf(buf, sizeof buf, "%d.%d.%d.%d", n[0], n[1], n[2], n[3]);
  ip = buf;
  port = (uint16_t)(n[4] * 256 + n[5]);
  return true;
}

bool ftpParseListLine(const std::string& line, RemoteFile& out) {
  // drwxr-xr-x 1 owner group 4096 Nov 23 18:10 name with spaces
  std::istringstream in(line);
  std::string perms, links, owner, group, size, mon, day, timeOrYear;
  if (!(in >> perms >> links >> owner >> group >> size >> mon >> day >> timeOrYear)) return false;
  if (perms.size() < 10) return false;
  std::string name;
  std::getline(in, name);
  size_t s = name.find_first_not_of(' ');
  if (s == std::string::npos) return false;
  name = name.substr(s);
  while (!name.empty() && (name.back() == '\r' || name.back() == '\n')) name.pop_back();
  if (name == "." || name == "..") return false;
  out.name = name;
  out.isDir = perms[0] == 'd';
  out.size = strtoull(size.c_str(), nullptr, 10);
  out.date = mon + " " + day + " " + timeOrYear;
  return true;
}

std::vector<RemoteFile> ftpParseListing(const std::string& text) {
  std::vector<RemoteFile> v;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    RemoteFile f;
    if (ftpParseListLine(line, f)) v.push_back(f);
  }
  return v;
}

static bool endsWith(const std::string& s, const char* suf) {
  size_t n = strlen(suf);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; i++)
    if (tolower((unsigned char)s[s.size() - n + i]) != suf[i]) return false;
  return true;
}

std::vector<RemoteFile> ftpPrintableFiles(const std::vector<RemoteFile>& all) {
  std::vector<RemoteFile> v;
  for (const RemoteFile& f : all) {
    if (f.isDir) {
      if (!f.name.empty() && f.name[0] != '.' && f.name != "System Volume Information") v.push_back(f);
    } else if (endsWith(f.name, ".3mf") || endsWith(f.name, ".gcode")) {
      v.push_back(f);
    }
  }
  std::stable_sort(v.begin(), v.end(), [](const RemoteFile& a, const RemoteFile& b) {
    if (a.isDir != b.isDir) return a.isDir;
    std::string x = a.name, y = b.name;
    for (char& c : x) c = (char)tolower((unsigned char)c);
    for (char& c : y) c = (char)tolower((unsigned char)c);
    return x < y;
  });
  return v;
}

std::string ftpJoin(const std::string& dir, const std::string& name) {
  if (dir.empty() || dir == "/") return "/" + name;
  return dir.back() == '/' ? dir + name : dir + "/" + name;
}

std::string fmtSize(uint64_t b) {
  char buf[24];
  if (b >= 1024ull * 1024) snprintf(buf, sizeof buf, "%.1f MB", b / 1048576.0);
  else if (b >= 1024) snprintf(buf, sizeof buf, "%.0f KB", b / 1024.0);
  else snprintf(buf, sizeof buf, "%u B", (unsigned)b);
  return buf;
}
