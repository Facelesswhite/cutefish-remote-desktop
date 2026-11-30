#pragma once

#include "profile.h"
#include "base/file.h"
#include "base/process.h"
#include "base/timer.h"

namespace rdp {

// Owns the FreeRDP process and its password-free settings for one connection.
class Session {
public:
    explicit Session(const std::string& runtimeDirectory);
    void start(const std::string& executable, const Profile& profile, std::string_view password,
        std::string_view gatewayPassword);
    void disconnect();
    std::function<void(std::string)> onEnded;
    bool running() const { return process.isRunning(); }

private:
    cutefish::base::file::TemporaryDirectory directory;
    cutefish::base::Process process;
    cutefish::base::Timer stopTimeout;
    std::string title;
    bool stopping = false;
};

} // namespace rdp
