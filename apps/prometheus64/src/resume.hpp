// Resume points: "carry on where I stopped", on this device or another one (the PC and the
// Android app). When a GBA or Game Boy game is stopped (or the phone puts the app away), the app
// keeps the exact moment: the emulator's save state, the game's own save at that moment, and which
// emulator made it. Drive backup carries the newest one between devices (backup.cpp), and when the
// game starts next, on whichever device, it carries on from there.
//
// It is only used when it fits: the same emulator core version made it (a state can't be loaded by
// another), and the game's save in the library is still the one it was made on top of (the save's
// content id). A device that has played on since, and saved in the game, has newer progress: the
// resume point is then left alone. The game's own saves stay the record of progress, as before.
//
// On disk, next to the game's saves: <library>/<game>/resume/{state.bin, save.bin, resume.json}.
// On Drive: Memories/<console>/<game>/resume/, the same three files.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace p64::resume {

struct Point {
  std::string core, version;  // the emulator core that made the state (retro_system_info)
  std::string saved;          // when, ISO 8601 UTC
  std::string device, device_id;
  std::string save_id;        // the game's save in the library at that moment (its content id)
};

std::filesystem::path dir(const std::filesystem::path& library, const std::string& game);

std::string to_json(const Point& p);
bool from_json(const std::string& text, Point& p);

// The resume point in `folder` (resume.json); false if there is none.
bool read(const std::filesystem::path& folder, Point& p);
// Writes a resume point into `folder`, replacing the one there (all three files or none).
bool write(const std::filesystem::path& folder, const Point& p, const std::vector<uint8_t>& state,
           const std::vector<uint8_t>& save);
// Its state and the game's save from then.
bool load(const std::filesystem::path& folder, std::vector<uint8_t>& state, std::vector<uint8_t>& save);

// The id of the game's current save in the library (current/id.txt), empty when it has none.
std::string current_save_id(const std::filesystem::path& library, const std::string& game);

std::string iso_now();

}  // namespace p64::resume
