#include "resume.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iterator>

#include "json.hpp"

namespace p64::resume {
namespace fs = std::filesystem;

namespace {

std::string read_text(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool read_bytes(const fs::path& p, std::vector<uint8_t>& out) {
  std::ifstream in(p, std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

bool write_bytes(const fs::path& p, const void* data, std::size_t size) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
  return static_cast<bool>(out);
}

fs::path from_utf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

}  // namespace

fs::path dir(const fs::path& library, const std::string& game) { return library / from_utf8(game) / "resume"; }

std::string to_json(const Point& p) {
  return "{\n  \"core\": " + json::quote(p.core) + ",\n  \"version\": " + json::quote(p.version) +
         ",\n  \"saved\": " + json::quote(p.saved) + ",\n  \"device\": " + json::quote(p.device) +
         ",\n  \"device_id\": " + json::quote(p.device_id) + ",\n  \"save_id\": " + json::quote(p.save_id) + "\n}\n";
}

bool from_json(const std::string& text, Point& p) {
  json::Value v;
  if (!json::parse(text, v)) return false;
  p.core = v["core"].str();
  p.version = v["version"].str();
  p.saved = v["saved"].str();
  p.device = v["device"].str();
  p.device_id = v["device_id"].str();
  p.save_id = v["save_id"].str();
  return !p.saved.empty() && !p.core.empty();
}

bool read(const fs::path& folder, Point& p) {
  std::error_code ec;
  if (!fs::is_regular_file(folder / "resume.json", ec) || !fs::is_regular_file(folder / "state.bin", ec)) return false;
  return from_json(read_text(folder / "resume.json"), p);
}

bool write(const fs::path& folder, const Point& p, const std::vector<uint8_t>& state, const std::vector<uint8_t>& save) {
  // Into a new folder beside it, then swapped in: a resume point is never half written.
  std::error_code ec;
  const fs::path tmp = fs::path(folder).concat(".new");
  fs::remove_all(tmp, ec);
  fs::create_directories(tmp, ec);
  const std::string text = to_json(p);
  if (!write_bytes(tmp / "state.bin", state.data(), state.size()) || !write_bytes(tmp / "save.bin", save.data(), save.size()) ||
      !write_bytes(tmp / "resume.json", text.data(), text.size())) {
    fs::remove_all(tmp, ec);
    return false;
  }
  fs::remove_all(folder, ec);
  fs::rename(tmp, folder, ec);
  return !ec;
}

bool load(const fs::path& folder, std::vector<uint8_t>& state, std::vector<uint8_t>& save) {
  save.clear();
  if (!read_bytes(folder / "state.bin", state) || state.empty()) return false;
  read_bytes(folder / "save.bin", save);
  return true;
}

std::string current_save_id(const fs::path& library, const std::string& game) {
  return trim(read_text(library / from_utf8(game) / "current" / "id.txt"));
}

std::string iso_now() {
  const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm utc{};
#ifdef _WIN32
  gmtime_s(&utc, &t);
#else
  gmtime_r(&t, &utc);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &utc);
  return buf;
}

}  // namespace p64::resume
