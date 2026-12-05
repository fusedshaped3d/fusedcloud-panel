// FTP protocol helpers (reply codes, PASV, LIST parsing). Portable, unit-tested.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct RemoteFile {
  std::string name;
  uint64_t size = 0;
  bool isDir = false;
  std::string date;      // as listed, e.g. "Nov 23 18:10"
};

int ftpReplyCode(const std::string& line);              // 0 if not a reply line
bool ftpIsFinalLine(const std::string& line);           // "226 ..." (not "226-...")
bool ftpParsePasv(const std::string& reply, std::string& ip, uint16_t& port);
bool ftpParseListLine(const std::string& line, RemoteFile& out);
std::vector<RemoteFile> ftpParseListing(const std::string& text);
// Printable files first sorted newest-name-agnostic: folders, then .3mf / .gcode, by name.
std::vector<RemoteFile> ftpPrintableFiles(const std::vector<RemoteFile>& all);
std::string ftpJoin(const std::string& dir, const std::string& name);
std::string fmtSize(uint64_t bytes);
