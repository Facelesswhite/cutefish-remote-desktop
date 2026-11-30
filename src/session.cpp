#include "session.h"

#include <cstdlib>
#include <stdexcept>
#include <unistd.h>

namespace rdp {

Session::Session(const std::string& runtime)
    : directory(runtime, "cutefish-rdp-")
{
    stopTimeout.setSingleShot(true);
    stopTimeout.onTimeout = [this] { process.kill(); };
    process.onFinished = [this](int code, bool crashed) {
        stopTimeout.stop();
        const auto& log = process.standardError();
        // Translate common failures without displaying log data or credentials.
        std::string reason;
        if (stopping || (!crashed && (code == 0 || code == 1 || code == 2)))
            reason = "Disconnected.";
        else if (log.find("ERRCONNECT_LOGON_FAILURE") != log.npos
            || log.find("STATUS_LOGON_FAILURE") != log.npos
            || log.find("ERRCONNECT_AUTHENTICATION_FAILED") != log.npos)
            reason = "Sign-in failed. Check the user name, domain and password.";
        else if (log.find("certificate not trusted") != log.npos || log.find("ERRCONNECT_CERT_") != log.npos)
            reason = "Certificate verification failed. Check the server name and its certificate.";
        else if (log.find("ERRCONNECT_DNS") != log.npos || log.find("ERRCONNECT_CONNECT_FAILED") != log.npos)
            reason = "Could not reach the server. Check its address, port and gateway.";
        else if (log.find("open display") != log.npos)
            reason = "FreeRDP could not open XWayland.";
        else if (crashed)
            reason = "FreeRDP stopped unexpectedly.";
        else
            reason = "FreeRDP ended the session (code " + std::to_string(code) + ").";
        if (onEnded)
            onEnded(title + " — " + reason);
    };
}

void Session::start(const std::string& executable, const Profile& p, std::string_view password,
    std::string_view gatewayPassword)
{
    validate(p);
    for (auto secret : { password, gatewayPassword }) {
        if (!singleLine(secret) || secret.size() > 510)
            throw std::runtime_error("FreeRDP requires a single-line password of at most 510 bytes.");
    }
    if (!p.gateway.empty() && p.separateGateway && p.gatewayUser.empty())
        throw std::runtime_error("Enter the gateway user name under Gateway & security.");
    if (!directory.isValid())
        throw std::runtime_error("Could not create a private session directory.");
    if (!p.folder.empty()) {
        std::error_code ec;
        if (!std::filesystem::is_directory(p.folder, ec))
            throw std::runtime_error("The shared folder is unavailable. Choose another folder.");
    }
    auto file = std::filesystem::path(directory.path()) / "connection.rdp";
    write(file, p, FileKind::Interchange);
    std::vector<std::string> args { file.string(), "/from-stdin:force", "/sec:rdp:off",
        p.tofu ? "/cert:tofu" : "/cert:deny", "/log-level:WARN" };
    if (!p.folder.empty())
        args.push_back("/drive:Shared,\"" + p.folder + "\"");
    std::string input(password);
    input += '\n';
    if (!p.gateway.empty() && p.separateGateway) {
        // The .rdp supplies the host. Add the account using the modern gateway syntax.
        args.push_back("/gateway:g:" + p.gateway + ",\"u:" + p.gatewayUser
            + "\",usage-method:" + (p.gatewayMode == 2 ? "detect" : "direct"));
        input.append(gatewayPassword);
        input += '\n';
    }
    title = p.title();
    // An inherited askpass helper takes precedence over /from-stdin in FreeRDP.
    if (std::getenv("FREERDP_ASKPASS")) {
        std::vector<std::string> environment;
        for (char** entry = environ; *entry; ++entry) {
            if (!std::string_view(*entry).starts_with("FREERDP_ASKPASS="))
                environment.emplace_back(*entry);
        }
        process.setEnvironment(std::move(environment));
    }
    process.setStandardInput(std::move(input));
    if (!process.start(executable, args))
        throw std::runtime_error("Could not start FreeRDP. Install the freerdp3-x11 package.");
}

void Session::disconnect()
{
    if (!process.isRunning() || stopping)
        return;
    stopping = true;
    process.terminate();
    stopTimeout.start(std::chrono::seconds(2));
}
} // namespace rdp
