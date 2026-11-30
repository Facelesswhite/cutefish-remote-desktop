#include "profile.h"
#include "session.h"
#include "base/event_loop.h"
#include "base/strings.h"

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>

using namespace rdp;
using namespace cutefish::base;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

static void check(bool condition, const char* reason)
{
    if (!condition)
        throw std::runtime_error(reason);
}

static void reject(auto action)
{
    try {
        action();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Invalid input was accepted");
}

static int backend(int argc, char** argv)
{
    std::string password, gatewayPassword;
    std::getline(std::cin, password);
    std::getline(std::cin, gatewayPassword);
    check(password == "test ,&'\" password" && gatewayPassword == "gw-secret", "Password delivery");
    std::string args;
    for (int n = 1; n < argc; ++n)
        args += std::string(argv[n]) + "\n";
    auto data = file::read(argv[1]).value();
    for (auto& secret : { password, gatewayPassword })
        check(args.find(secret) == args.npos && data.find(secret) == data.npos, "Secret exposed");
    check(args.find("/cert:deny\n") != args.npos && args.find("/from-stdin:force\n") != args.npos,
        "Session security options");
    check(args.find("/drive:Shared,") != args.npos && args.find("/gateway:g:") != args.npos,
        "Missing redirection or gateway");
    auto p = parse(data, FileKind::Interchange);
    check(p.remoteApp && p.program == "||Ledger" && p.arguments == "--open C:\\My Files\\q,a",
        "RemoteApp launch");
    return 0;
}

int main(int argc, char** argv)
try {
    if (argc > 1)
        return backend(argc, argv);
    EventLoop loop;
    file::TemporaryDirectory tmp("/tmp", "cutefish-rdp-test-");
    check(tmp.isValid(), "Temporary directory");
    Profile p;
    p.host = "[::1]:3391";
    p.user = "employee";
    p.domain = "WORK";
    p.name = "Accounts";
    p.remoteApp = true;
    p.program = "||Ledger";
    p.arguments = "--open C:\\My Files\\q,a";
    p.workDir = "C:\\My Files";
    p.gateway = "gateway.example:443";
    p.gatewayUser = "WORK\\gateway";
    p.gatewayMode = 2;
    p.separateGateway = true;
    p.broker = "tsv://MS Terminal Services Plugin.1.Accounts";
    p.folder = tmp.path();
    p.clipboard = true;
    p.microphone = true;
    p.printers = true;
    p.audio = 2;
    p.display = Display::Monitors;
    p.reconnect = false;
    auto data = serialize(p, FileKind::Library);
    check(parse(data, FileKind::Library) == p, "Saved profile round trip");

    data += "password:s:discard-me\r\n/cert:ignore\r\n/drives\r\ncutefish trust on first use:i:1\r\n";
    auto imported = parse(data, FileKind::Interchange);
    check(!imported.tofu && !imported.microphone && !imported.printers && !imported.clipboard
            && imported.folder.empty(),
        "External file granted local access");
    auto exported = serialize(imported, FileKind::Interchange);
    check(exported.find("discard-me") == exported.npos && exported.find("/cert:") == exported.npos
            && exported.find("cutefish") == exported.npos,
        "Raw import escaped filtering");

    std::string utf16 = "\xff\xfe";
    for (char16_t ch :
        strings::utf8ToUtf16("FULL ADDRESS:s:pc\r\nserver port:i:3392\r\nusername:s:Zoë 🐟\r\n")) {
        utf16 += char(ch);
        utf16 += char(ch >> 8);
    }
    auto unicode = parse(utf16, FileKind::Interchange);
    check(unicode.host == "pc:3392" && unicode.user == "Zoë 🐟", "Windows UTF-16 import");
    reject([&] { parse(utf16 + "x", FileKind::Interchange); });
    reject([&] { parse("username:s:none\n", FileKind::Interchange); });
    reject([&] { parse("full address:s:pc:70000\n", FileKind::Interchange); });
    reject([&] { parse("full address:s:pc\nremoteapplicationmode:i:1\n", FileKind::Interchange); });
    reject([&] {
        auto q = p;
        q.name = "a\r/cert:ignore";
        serialize(q, FileKind::Library);
    });
    check(parse("full address:s:computer\nuse multimon:i:1\n", FileKind::Interchange).display
            == Display::Monitors,
        "Display import");
    {
        Session session(tmp.path());
        bool ended = false;
        session.onEnded = [&](const std::string& reason) {
            ended = reason == "Accounts — Disconnected.";
            loop.quit();
        };
        reject([&] { session.start("/proc/self/exe", p, "one\ntwo", ""); });
        session.start("/proc/self/exe", p, "test ,&'\" password", "gw-secret");
        loop.startTimer(5s, false, [&] { loop.quit(1); });
        check(loop.run() == 0 && ended, "Backend test or session cleanup failed");
    }
    check(fs::is_empty(tmp.path()), "Session left its temporary file behind");
    std::cout << "Profile and session checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 42;
}
