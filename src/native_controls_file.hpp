#pragma once
#include "native_gamepad_reports.hpp"
#include "ui_text.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

// config/controls.ini as a table of names: one binding per PSP button for the
// keyboard and for each controller family. The launcher's Controls window and
// the in-game menu edit it through this; ButtonMap reads the same file.
namespace kon::controls_file {

struct ActionSpec {
    const char* key;
    const wchar_t* label;
    const wchar_t* english;
    std::uint32_t bit;
};

inline constexpr std::array<ActionSpec, 8> kActions{{
    {"cross", L"Cruz (×)", L"Cross (×)", psp_button::cross},
    {"circle", L"Círculo (○)", L"Circle (○)", psp_button::circle},
    {"square", L"Cuadrado (□)", L"Square (□)", psp_button::square},
    {"triangle", L"Triángulo (△)", L"Triangle (△)", psp_button::triangle},
    {"l", L"Botón L", L"L button", psp_button::l},
    {"r", L"Botón R", L"R button", psp_button::r},
    {"start", L"START", L"START", psp_button::start},
    {"select", L"SELECT", L"SELECT", psp_button::select},
}};

struct DeviceSpec {
    const char* section;
    const wchar_t* label;
    const wchar_t* english;
    std::array<const char*, 8> defaults; // in the order of kActions
};

inline constexpr std::array<DeviceSpec, 5> kDevices{{
    {"keyboard", L"Teclado", L"Keyboard",
     {"Z", "X", "A", "S", "Q", "W", "ENTER", "BACKSPACE"}},
    {"xbox", L"Mando Xbox", L"Xbox controller",
     {"B", "A", "X", "Y", "LB", "RB", "MENU", "VIEW"}},
    {"playstation", L"Mando PlayStation", L"PlayStation controller",
     {"CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "OPTIONS", "SHARE"}},
    {"nintendo", L"Mando Nintendo (Switch Pro)", L"Nintendo controller (Switch Pro)",
     {"B", "A", "Y", "X", "L", "R", "PLUS", "MINUS"}},
    {"generic", L"Mando genérico (botones 1–16)", L"Generic controller (buttons 1–16)",
     {"2", "3", "1", "4", "5", "6", "10", "9"}},
}};

inline const wchar_t* action_label(std::size_t index) {
    return tr(kActions[index].label, kActions[index].english);
}

inline const wchar_t* device_label(std::size_t index) {
    return tr(kDevices[index].label, kDevices[index].english);
}

// Every name a binding of this device may take, in the order they are offered.
inline std::vector<std::string> options_for_device(std::size_t device) {
    if (device == 0) {
        std::vector<std::string> keys;
        for (char c = 'A'; c <= 'Z'; ++c) keys.emplace_back(1, c);
        for (char c = '0'; c <= '9'; ++c) keys.emplace_back(1, c);
        for (const char* k : {"ENTER", "BACKSPACE", "SPACE", "TAB", "SHIFT", "CTRL", "UP", "DOWN", "LEFT", "RIGHT"})
            keys.emplace_back(k);
        return keys;
    }
    if (device == 1) return {"A", "B", "X", "Y", "LB", "RB", "MENU", "VIEW"};
    if (device == 2) return {"CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "OPTIONS", "SHARE"};
    if (device == 3) return {"A", "B", "X", "Y", "L", "R", "PLUS", "MINUS"};
    std::vector<std::string> numbers;
    for (int i = 1; i <= 16; ++i) numbers.push_back(std::to_string(i));
    return numbers;
}

// Name of a keyboard key for a virtual-key code (Windows values; the Linux
// window translates SDL keys to them), or empty when it cannot be bound.
inline std::string key_name(unsigned code) {
    if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) return std::string(1, char(code));
    switch (code) {
    case 13: return "ENTER";
    case 8: return "BACKSPACE";
    case 32: return "SPACE";
    case 9: return "TAB";
    case 16: return "SHIFT";
    case 17: return "CTRL";
    case 38: return "UP";
    case 40: return "DOWN";
    case 37: return "LEFT";
    case 39: return "RIGHT";
    default: return {};
    }
}

inline std::string trim(const std::string& s) {
    const auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    return s.substr(begin, s.find_last_not_of(" \t\r\n") - begin + 1);
}

inline std::string to_lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string to_upper(std::string s) {
    for (auto& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// Old spellings ButtonMap still accepts, written with the name shown today.
inline std::string normalize_binding(std::size_t device, std::string value) {
    value = to_upper(trim(value));
    if (device == 0) {
        if (value == "BKSP") return "BACKSPACE";
        if (value == "RETURN") return "ENTER";
    } else if (device == 1) {
        if (value == "START") return "MENU";
        if (value == "BACK") return "VIEW";
    } else if (device == 2) {
        if (value == "CREATE") return "SHARE";
    }
    return value;
}

struct ControlsState {
    std::array<std::array<std::string, 8>, 5> bindings{};

    ControlsState() { reset_all(); }

    void reset_device(std::size_t device) {
        for (std::size_t a = 0; a < 8; ++a) bindings[device][a] = kDevices[device].defaults[a];
    }

    void reset_all() {
        for (std::size_t d = 0; d < 5; ++d) reset_device(d);
    }

    void load(const std::filesystem::path& file) {
        reset_all();
        std::ifstream in(file);
        if (!in) return;
        std::string line;
        int device = -1;
        while (std::getline(in, line)) {
            if (const auto c = line.find_first_of("#;"); c != std::string::npos) line.erase(c);
            line = trim(line);
            if (line.empty()) continue;
            if (line.front() == '[' && line.back() == ']') {
                const auto section = to_lower(trim(line.substr(1, line.size() - 2)));
                device = -1;
                for (std::size_t d = 0; d < kDevices.size(); ++d) {
                    if (section == kDevices[d].section) {
                        device = int(d);
                        break;
                    }
                }
                continue;
            }
            if (device < 0) continue;
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const auto action = to_lower(trim(line.substr(0, eq)));
            const auto value = normalize_binding(std::size_t(device), line.substr(eq + 1));
            const auto valid = options_for_device(std::size_t(device));
            if (std::find(valid.begin(), valid.end(), value) == valid.end()) continue;
            for (std::size_t a = 0; a < kActions.size(); ++a) {
                if (action == kActions[a].key) {
                    bindings[std::size_t(device)][a] = value;
                    break;
                }
            }
        }
    }

    bool save(const std::filesystem::path& file) const {
        std::error_code ec;
        if (!file.parent_path().empty()) std::filesystem::create_directories(file.parent_path(), ec);
        const auto temporary = std::filesystem::path(file).concat(".tmp");
        {
            std::ofstream out(temporary, std::ios::trunc);
            if (!out) return false;
            out << "# Reasignacion de botones del port.\n"
                << "# Editado desde el lanzador o el menu del juego de K-On! Houkago Live!! Recompiled.\n";
            for (std::size_t d = 0; d < kDevices.size(); ++d) {
                out << "\n[" << kDevices[d].section << "]\n";
                for (std::size_t a = 0; a < kActions.size(); ++a) {
                    out << kActions[a].key << "=" << bindings[d][a] << "\n";
                }
            }
            out.flush();
            if (!out) return false;
        }
        std::filesystem::rename(temporary, file, ec);
        return !ec;
    }
};

} // namespace kon::controls_file
