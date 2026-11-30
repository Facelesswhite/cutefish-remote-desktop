#include "manager.h"
#include "ui/application.h"
#include "ui/test_driver.h"
#include "ui/view.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv)
try {
    using namespace cutefish;
    base::file::TemporaryDirectory tmp("/tmp", "rdp-editor-");
    if (!tmp.isValid())
        return 1;
    setenv("XDG_CONFIG_HOME", tmp.path().c_str(), 1);
    ui::Application app(argc, argv, ui::Application::Platform::Headless);
    rdp::Manager manager({});
    auto fail = [](const std::string& why) { throw std::runtime_error(why); };
    ui::TestDriver driver(*app.windows().front(), fail);
    driver.setActive(true);
    driver.setKeyboardFocus(true);
    driver.clickText("Connect");
    if (!driver.text("rdp:message").starts_with("Enter a server"))
        fail("Missing host validation");
    driver.click("rdp:host");
    driver.typeText("office.example");
    driver.click("rdp:mode");
    driver.choosePopupItem("RemoteApp");
    driver.click("rdp:program");
    driver.typeText("||Finance");
    driver.chooseSegment("rdp:tabs", 1);
    if (!driver.showsText("Local resources"))
        fail("Sharing settings missing");
    driver.chooseSegment("rdp:tabs", 2);
    if (!driver.showsText("Remote Desktop Gateway"))
        fail("Gateway settings missing");
    driver.clickText("Save");
    if (driver.text("rdp:message") != "Connection saved.")
        fail("Could not save");
    driver.clickText("File");
    driver.choosePopupItem("New connection");
    driver.click("rdp:saved");
    driver.choosePopupItem("office.example");
    if (driver.text("rdp:program") != "||Finance" || !driver.shows("rdp:program"))
        fail("Saved RemoteApp did not reopen");
    std::cout << "Connection editor checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
