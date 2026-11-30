#include "profile.h"

#include "base/file.h"
#include "base/strings.h"

#include <algorithm>
#include <arpa/inet.h>
#include <fcntl.h>
#include <map>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace rdp {
namespace fs = std::filesystem;
namespace strings = cutefish::base::strings;
using std::runtime_error;
using std::string;
using std::string_view;

bool singleLine(string_view value)
{
    return strings::isValidUtf8(value)
        && std::ranges::none_of(value, [](unsigned char c) { return c < 32 || c == 127; });
}

static bool endpoint(string_view address)
{
    string_view host, port;
    if (address.starts_with('[')) {
        auto end = address.find(']');
        if (end == address.npos)
            return false;
        in6_addr ipv6 {};
        if (inet_pton(AF_INET6, string(address.substr(1, end - 1)).c_str(), &ipv6) != 1)
            return false;
        if (end + 1 == address.size())
            return true;
        if (address[end + 1] != ':')
            return false;
        port = address.substr(end + 2);
    } else {
        auto end = address.find(':');
        host = address.substr(0, end);
        if (host.empty() || host.size() > 253 || !std::ranges::all_of(host, [](char c) {
                return strings::isAsciiAlpha(c) || strings::isAsciiDigit(c) || c == '.' || c == '-' || c == '_';
            }))
            return false;
        if (end == address.npos)
            return true;
        port = address.substr(end + 1);
    }
    auto n = strings::toNumber<int>(port, 10);
    return !port.empty() && std::ranges::all_of(port, strings::isAsciiDigit) && n && *n > 0 && *n <= 65535;
}

void validate(const Profile& p)
{
    for (auto* s : { &p.name, &p.host, &p.user, &p.domain, &p.program, &p.arguments, &p.workDir, &p.gateway,
             &p.gatewayUser, &p.broker, &p.folder }) {
        if (s->size() > 8192 || !singleLine(*s))
            throw runtime_error("Connection fields must contain a single line of text.");
    }
    if (!endpoint(p.host))
        throw runtime_error("Enter a server name or IP address, optionally followed by a port. Enclose IPv6 "
                            "addresses in brackets.");
    if (!p.gateway.empty() && !endpoint(p.gateway))
        throw runtime_error("Enter a gateway name or IP address, optionally followed by a port.");
    if (p.gatewayUser.find('"') != string::npos)
        throw runtime_error("Enter a gateway user name without double quotes.");
    if (p.remoteApp && strings::trimmed(p.program).empty())
        throw runtime_error("Enter the published RemoteApp alias or remote executable path.");
    if (p.width < 200 || p.width > 8192 || p.height < 200 || p.height > 8192)
        throw runtime_error("Enter a desktop width and height between 200 and 8192 pixels.");
    if (!p.folder.empty() && (!fs::path(p.folder).is_absolute() || p.folder.find('"') != string::npos))
        throw runtime_error("Choose an absolute shared folder path without double quotes.");
}

static string decode(string bytes)
{
    if (bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff")) {
        bool little = static_cast<unsigned char>(bytes[0]) == 255;
        if (bytes.size() % 2)
            throw runtime_error("Incomplete UTF-16 connection file.");
        std::u16string text;
        for (size_t i = 2; i < bytes.size(); i += 2) {
            auto a = static_cast<unsigned char>(bytes[i]);
            auto b = static_cast<unsigned char>(bytes[i + 1]);
            text.push_back(little ? a | (b << 8) : b | (a << 8));
        }
        bytes = strings::utf16ToUtf8(text);
    } else if (bytes.starts_with("\xef\xbb\xbf")) {
        bytes.erase(0, 3);
    }
    if (!strings::isValidUtf8(bytes) || bytes.find('\0') != string::npos)
        throw runtime_error("Open a UTF-8 or UTF-16 .rdp file.");
    return bytes;
}

Profile parse(string bytes, FileKind kind)
{
    bytes = decode(std::move(bytes));
    std::map<string, string> fields;
    for (auto line : strings::splitViews(bytes, '\n')) {
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        auto pos = line.find(':');
        if (pos == line.npos || line.size() < pos + 3 || line[pos + 2] != ':')
            continue;
        fields[strings::toAsciiLower(strings::trimmed(line.substr(0, pos + 2)))] = line.substr(pos + 3);
    }
    auto s = [&](const string& key) {
        auto it = fields.find(key + ":s");
        return it == fields.end() ? string() : it->second;
    };
    auto i = [&](string key, int fallback) {
        auto it = fields.find(key + ":i");
        if (it == fields.end())
            return fallback;
        auto n = strings::toNumber<int>(it->second, 10);
        if (!n)
            throw runtime_error("Invalid number for " + key + ".");
        return *n;
    };
    Profile p;
    p.host = strings::trimmed(s("full address"));
    auto alt = s("alternate full address");
    if (!alt.empty())
        p.host = strings::trimmed(alt);
    if (fields.contains("server port:i")) {
        if (!endpoint(p.host))
            throw runtime_error("Invalid server address in the connection file.");
        auto end = p.host.starts_with('[') ? p.host.find(']') + 1 : p.host.find(':');
        p.host = p.host.substr(0, end) + ":" + std::to_string(i("server port", 3389));
    }
    p.user = s("username");
    p.domain = s("domain");
    p.remoteApp = i("remoteapplicationmode", 0) != 0;
    p.program = s("remoteapplicationprogram");
    p.arguments = s("remoteapplicationcmdline");
    p.workDir = s("shell working directory");
    p.name = s("remoteapplicationname");
    p.gateway = s("gatewayhostname");
    int gatewayMode = i("gatewayusagemethod", p.gateway.empty() ? 0 : 1);
    if (gatewayMode == 0 || gatewayMode == 4)
        p.gateway.clear();
    else if (gatewayMode == 1 || gatewayMode == 2)
        p.gatewayMode = gatewayMode;
    else
        throw runtime_error(
            "This file needs a system gateway policy. Enter the gateway address in a new connection.");
    if ((gatewayMode == 1 || gatewayMode == 2) && p.gateway.empty())
        throw runtime_error("The connection file requires a gateway address.");
    p.separateGateway = !i("promptcredentialonce", 1);
    p.broker = s("loadbalanceinfo");
    p.width = i("desktopwidth", p.width);
    p.height = i("desktopheight", p.height);
    if (i("use multimon", 0))
        p.display = Display::Monitors;
    else if (i("screen mode id", 1) == 2)
        p.display = Display::Fullscreen;
    else if (!i("dynamic resolution", !fields.contains("desktopwidth:i")))
        p.display = Display::Fixed;
    p.audio = i("audiomode", 0);
    if (p.audio < 0 || p.audio > 2)
        throw runtime_error("Invalid audio mode in the connection file.");
    p.reconnect = i("autoreconnection enabled", 1) != 0;
    // Only a profile explicitly saved here may recall local access and certificate choices.
    if (kind == FileKind::Library) {
        p.name = s("cutefish name");
        p.folder = s("cutefish folder");
        p.gatewayUser = s("cutefish gateway user");
        p.tofu = i("cutefish trust on first use", 0) != 0;
        p.clipboard = i("redirectclipboard", 0) != 0;
        p.microphone = i("audiocapturemode", 0) != 0;
        p.printers = i("redirectprinters", 0) != 0;
    }
    validate(p);
    return p;
}

Profile read(const fs::path& path, FileKind kind)
{
    constexpr size_t limit = 1024 * 1024;
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    struct stat info {};
    if (fd < 0 || fstat(fd, &info) < 0 || !S_ISREG(info.st_mode) || info.st_size < 0
        || static_cast<uintmax_t>(info.st_size) > limit) {
        if (fd >= 0)
            close(fd);
        throw runtime_error("Choose a readable .rdp file of at most 1 MiB.");
    }
    string bytes(info.st_size, '\0');
    size_t used = 0;
    while (used < bytes.size()) {
        auto n = ::read(fd, bytes.data() + used, bytes.size() - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        used += n;
    }
    close(fd);
    if (used != bytes.size())
        throw runtime_error("Could not read the complete connection file.");
    return parse(std::move(bytes), kind);
}

string serialize(const Profile& p, FileKind kind)
{
    validate(p);
    string out;
    auto s = [&](string key, const string& value) {
        if (!value.empty())
            out += key + ":s:" + value + "\r\n";
    };
    auto i = [&](string key, int value) { out += key + ":i:" + std::to_string(value) + "\r\n"; };
    s("full address", p.host);
    s("username", p.user);
    s("domain", p.domain);
    i("remoteapplicationmode", p.remoteApp);
    if (p.remoteApp) {
        s("remoteapplicationname", p.title());
        s("remoteapplicationprogram", p.program);
        s("remoteapplicationcmdline", p.arguments);
        s("shell working directory", p.workDir);
    }
    s("gatewayhostname", p.gateway);
    i("gatewayusagemethod", p.gateway.empty() ? 0 : p.gatewayMode);
    i("promptcredentialonce", !p.separateGateway);
    s("loadbalanceinfo", p.broker);
    const bool desktopDisplay = !p.remoteApp || kind == FileKind::Library;
    i("screen mode id",
        desktopDisplay && (p.display == Display::Fullscreen || p.display == Display::Monitors) ? 2 : 1);
    i("use multimon", desktopDisplay && p.display == Display::Monitors);
    i("dynamic resolution", desktopDisplay && p.display == Display::Resizable);
    i("desktopwidth", p.width);
    i("desktopheight", p.height);
    i("audiomode", p.audio);
    i("audiocapturemode", p.microphone);
    i("redirectclipboard", p.clipboard);
    i("redirectprinters", p.printers);
    i("autoreconnection enabled", p.reconnect);
    i("authentication level", 1);
    if (kind == FileKind::Library) {
        s("cutefish name", p.name);
        s("cutefish folder", p.folder);
        s("cutefish gateway user", p.gatewayUser);
        i("cutefish trust on first use", p.tofu);
    }
    return out;
}

void write(const fs::path& path, const Profile& p, FileKind kind)
{
    if (!cutefish::base::file::writeAtomically(path.string(), serialize(p, kind)))
        throw runtime_error("Could not save the connection file. Check the folder permissions.");
}
} // namespace rdp
