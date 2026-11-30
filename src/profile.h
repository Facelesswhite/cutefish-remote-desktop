#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace rdp {

enum class Display { Resizable, Fixed, Fullscreen, Monitors };
enum class FileKind { Interchange, Library };

struct Profile {
    std::string name, host, user, domain;
    bool remoteApp = false;
    std::string program, arguments, workDir;
    std::string gateway, gatewayUser, broker;
    bool separateGateway = false;
    int gatewayMode = 1; // 1 always uses the gateway, 2 bypasses it for local addresses
    Display display = Display::Resizable;
    int width = 1280, height = 800;
    int audio = 0; // .rdp audiomode: local, remote, silent
    bool clipboard = false, microphone = false, printers = false;
    bool reconnect = true, tofu = false;
    std::string folder;
    bool operator==(const Profile&) const = default;
    std::string title() const { return name.empty() ? host : name; }
};

// Throws std::runtime_error with a message suitable for the connection editor.
void validate(const Profile& profile);
Profile parse(std::string bytes, FileKind kind);
Profile read(const std::filesystem::path& path, FileKind kind);
std::string serialize(const Profile& profile, FileKind kind);
void write(const std::filesystem::path& path, const Profile& profile, FileKind kind);
bool singleLine(std::string_view value);

} // namespace rdp
