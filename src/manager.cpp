#include "manager.h"

#include "base/event_loop.h"
#include "base/paths.h"
#include "base/strings.h"
#include "base/uuid.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/combo_box.h"
#include "ui/color_provider.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/segmented_control.h"
#include "ui/switch.h"
#include "ui/text_field.h"
#include "ui/window_header.h"

#include <algorithm>
#include <cstdlib>

namespace rdp {
namespace fs = std::filesystem;
namespace base = cutefish::base;
using namespace ui;

namespace {
class Card : public Column {
public:
    Card()
    {
        setLayoutHints({ .fillWidth = true });
        setMargins({ 16, 12, 16, 12 });
        setSpacing(4);
    }
    void paint(Painter& painter) override
    {
        painter.fillRoundedRect(localRect(), 12, color(ColorId::SecondBackground));
    }
};

Column* group(Column* page, const std::string& title)
{
    auto label = page->addChild<Label>(title);
    label->setWeight(600);
    return page->addChild<Card>();
}

Row* row(Column* column, const std::string& caption)
{
    auto r = column->addChild<Row>();
    r->setLayoutHints({ .fillWidth = true, .preferredHeight = 40 });
    r->setSpacing(8);
    auto label = r->addChild<Label>(caption);
    label->setLayoutHints({ .preferredWidth = 150 });
    label->setVerticallyCentered(true);
    return r;
}

TextField* field(Row* r, const std::string& hint)
{
    auto f = r->addChild<TextField>();
    f->setPlaceholder(hint);
    f->setMaximumLength(8192);
    f->setLayoutHints({ .fillWidth = true });
    return f;
}

ComboBox* choices(Row* r, std::vector<std::string> items)
{
    auto c = r->addChild<ComboBox>(std::move(items));
    c->setLayoutHints({ .fillWidth = true });
    return c;
}

Switch* toggle(Column* c, const std::string& label)
{
    auto r = row(c, label);
    r->addStretch();
    return r->addChild<Switch>();
}
} // namespace

Manager::Manager(const fs::path& file)
{
    const char* config = std::getenv("XDG_CONFIG_HOME");
    directory = config && fs::path(config).is_absolute() ? config : base::paths::configHome();
    directory /= "cutefish/remote-desktop/profiles";
    window.setTitle("Remote Desktop");
    window.setMinimumSize({ 560, 440 });
    window.resize({ 680, 710 });
    auto content = std::make_unique<Column>();
    build(content.get());
    window.setContentView(std::move(content));
    window.onCloseRequested = [this] {
        auto quit = [] { Application::instance()->quit(); };
        if (!sessions.empty())
            confirm("Close Remote Desktop?",
                "Closing this window disconnects all open sessions and discards unsaved edits.",
                "Disconnect and close", quit);
        else
            replaceDraft(quit);
    };
    load({});
    scanLibrary();
    if (!file.empty())
        open(file);
    window.show();
}

void Manager::build(Column* root)
{
    auto header = root->addChild<WindowHeader>();
    header->setLayoutHints({ .fillWidth = true, .preferredHeight = 44 });
    auto tools = header->setContent<Row>();
    tools->setMargins({ 8, 0, 12, 0 });
    auto title = tools->addChild<Label>("Remote Desktop");
    title->setWeight(600);
    tools->addStretch();
    auto fileButton = tools->addChild<Button>("File");
    fileButton->onClicked = [this, fileButton] { menu.popupFor(fileButton); };
    menu.addItem("New connection", [this] { replaceDraft([this] { load({}); }); });
    menu.addItem("Open .rdp file…", [this] { chooseFile(false); });
    menu.addItem("Export .rdp file…", [this] { chooseFile(true); });
    menu.addSeparator();
    deleteItem = menu.addItem("Delete saved connection…", [this] { remove(); });

    auto bar = root->addChild<Column>();
    bar->setMargins({ 20, 10, 20, 6 });
    bar->setSpacing(12);
    bar->setLayoutHints({ .fillWidth = true });
    auto libraryRow = row(bar, "Saved connections");
    saved = choices(libraryRow, {});
    saved->setName("rdp:saved");
    saved->onActivated = [this](int index) {
        fs::path path = index > 0 ? library.at(index - 1) : fs::path();
        updateLibrarySelection();
        replaceDraft([this, path] {
            try {
                load(path.empty() ? Profile() : read(path, FileKind::Library), path);
            } catch (const std::exception& e) {
                status(e.what());
            }
        });
    };
    tabs = bar->addChild<SegmentedControl>(
        std::vector<std::string> { "Connection", "Display & sharing", "Gateway & security" });
    tabs->setName("rdp:tabs");
    tabs->setLayoutHints({ .fillWidth = true });
    tabs->onCurrentChanged = [this](int) {
        updateControls();
        scroll->setScrollPosition({ 0, 0 });
    };

    scroll = root->addChild<ScrollView>();
    scroll->setLayoutHints({ .fillWidth = true, .fillHeight = true });
    auto body = scroll->setContent<Column>();
    body->setMargins({ 20, 12, 20, 16 });
    for (auto& page : pages) {
        page = body->addChild<Column>();
        page->setSpacing(8);
        page->setLayoutHints({ .fillWidth = true });
    }
    auto pc = group(pages[0], "Destination");
    name = field(row(pc, "Connection name"), "Optional");
    host = field(row(pc, "Server"), "pc.example.com or host:port");
    host->setName("rdp:host");
    mode = choices(row(pc, "Session"), { "Desktop", "RemoteApp" });
    mode->setName("rdp:mode");
    mode->onActivated = [this](int) { updateControls(); };
    appFields = pc->addChild<Column>();
    appFields->setLayoutHints({ .fillWidth = true });
    program = field(row(appFields, "Published program"), "||Alias or remote program path");
    program->setName("rdp:program");
    arguments = field(row(appFields, "Arguments"), "Optional");
    workDir = field(row(appFields, "Working directory"), "Remote folder (optional)");
    auto account = group(pages[0], "Sign in");
    user = field(row(account, "User name"), "User or user@example.com");
    domain = field(row(account, "Domain"), "Optional");
    password = field(row(account, "Password"), "Used for this session only");
    password->setName("rdp:password");
    password->setEchoMode(TextField::EchoMode::Password);
    password->onAccepted = [this] { connect(); };

    auto screen = group(pages[1], "Desktop display");
    display = choices(
        row(screen, "Window"), { "Resize with window", "Fixed resolution", "Full screen", "All monitors" });
    display->onActivated = [this](int) { updateControls(); };
    dimensions = row(screen, "Resolution");
    width = field(dimensions, "Width");
    dimensions->addChild<Label>("×");
    height = field(dimensions, "Height");
    auto sharing = group(pages[1], "Local resources");
    audio = choices(row(sharing, "Play sound"), { "On this computer", "On the remote computer", "Muted" });
    clipboard = toggle(sharing, "Share clipboard");
    microphone = toggle(sharing, "Share microphone");
    printers = toggle(sharing, "Share printers");
    auto dir = row(sharing, "Shared folder");
    folder = field(dir, "None");
    dir->addChild<Button>("Choose…")->onClicked = [this] {
        chooser.setMode(FileChooser::Mode::OpenFolder);
        chooser.setTitle("Share a local folder");
        chooser.setFilters({});
        chooser.onAccepted = [this](const auto& paths, const auto&) {
            if (!paths.empty())
                folder->setText(paths.front());
        };
        chooser.open();
    };

    auto route = group(pages[2], "Remote Desktop Gateway");
    gateway = field(row(route, "Gateway"), "gateway.example.com (optional)");
    gatewayMode = choices(row(route, "Route"), { "Always use gateway", "Bypass for local addresses" });
    gatewayAccount
        = choices(row(route, "Gateway sign-in"), { "Use session credentials", "Use a separate account" });
    gatewayAccount->onActivated = [this](int) { updateControls(); };
    gatewayFields = route->addChild<Column>();
    gatewayFields->setLayoutHints({ .fillWidth = true });
    gatewayUser = field(row(gatewayFields, "Gateway user"), "DOMAIN\\user or user@example.com");
    gatewayPassword = field(row(gatewayFields, "Gateway password"), "Used for this session only");
    gatewayPassword->setEchoMode(TextField::EchoMode::Password);
    broker = field(row(route, "Broker routing hint"), "Optional load balancing information");
    auto security = group(pages[2], "Connection settings");
    cert = choices(
        row(security, "Server certificate"), { "Require a trusted certificate", "Trust on first use" });
    reconnect = toggle(security, "Reconnect on loss");

    sessionBar = root->addChild<Row>();
    sessionBar->setMargins({ 20, 4, 20, 4 });
    sessionBar->setSpacing(8);
    sessionBar->setLayoutHints({ .fillWidth = true });
    sessionBar->addChild<Label>("Open sessions");
    active = choices(sessionBar, {});
    sessionBar->addChild<Button>("Disconnect")->onClicked = [this] {
        int index = active->currentIndex();
        if (index >= 0)
            sessions.at(sessionIds.at(index)).session->disconnect();
    };
    sessionBar->setVisible(false);
    auto footer = root->addChild<Row>();
    footer->setLayoutHints({ .fillWidth = true });
    footer->setMargins({ 20, 8, 20, 16 });
    footer->setSpacing(8);
    message = footer->addChild<Label>();
    message->setName("rdp:message");
    message->setLayoutHints({ .fillWidth = true });
    message->setWrap(true);
    footer->addChild<Button>("Save")->onClicked = [this] { save(); };
    footer->addChild<DialogButton>("Connect", true)->onClicked = [this] { connect(); };
}

void Manager::updateControls()
{
    for (size_t i = 0; i < pages.size(); ++i)
        pages[i]->setVisible(int(i) == tabs->currentIndex());
    appFields->setVisible(mode->currentIndex() == 1);
    gatewayFields->setVisible(gatewayAccount->currentIndex() == 1);
    display->setEnabled(mode->currentIndex() == 0);
    dimensions->setVisible(mode->currentIndex() == 0 && display->currentIndex() <= 1);
}

Profile Manager::form() const
{
    Profile p;
    p.name = name->text();
    p.host = base::strings::trimmed(host->text());
    p.user = user->text();
    p.domain = domain->text();
    p.remoteApp = mode->currentIndex() == 1;
    p.program = program->text();
    p.arguments = arguments->text();
    p.workDir = workDir->text();
    p.display = static_cast<Display>(display->currentIndex());
    p.width = base::strings::toNumber<int>(width->text(), 10).value_or(0);
    p.height = base::strings::toNumber<int>(height->text(), 10).value_or(0);
    p.audio = audio->currentIndex();
    p.folder = folder->text();
    p.clipboard = clipboard->isChecked();
    p.microphone = microphone->isChecked();
    p.printers = printers->isChecked();
    p.gateway = base::strings::trimmed(gateway->text());
    p.gatewayUser = gatewayUser->text();
    p.separateGateway = gatewayAccount->currentIndex() == 1;
    p.gatewayMode = gatewayMode->currentIndex() + 1;
    p.broker = broker->text();
    p.tofu = cert->currentIndex() == 1;
    p.reconnect = reconnect->isChecked();
    return p;
}

void Manager::load(const Profile& p, fs::path id)
{
    current = std::move(id);
    original = p;
    name->setText(p.name);
    host->setText(p.host);
    user->setText(p.user);
    domain->setText(p.domain);
    password->clear();
    gatewayPassword->clear();
    mode->setCurrentIndex(p.remoteApp);
    program->setText(p.program);
    arguments->setText(p.arguments);
    workDir->setText(p.workDir);
    display->setCurrentIndex(static_cast<int>(p.display));
    width->setText(std::to_string(p.width));
    height->setText(std::to_string(p.height));
    audio->setCurrentIndex(p.audio);
    folder->setText(p.folder);
    clipboard->setChecked(p.clipboard);
    microphone->setChecked(p.microphone);
    printers->setChecked(p.printers);
    gateway->setText(p.gateway);
    gatewayUser->setText(p.gatewayUser);
    gatewayAccount->setCurrentIndex(p.separateGateway);
    gatewayMode->setCurrentIndex(p.gatewayMode - 1);
    broker->setText(p.broker);
    cert->setCurrentIndex(p.tofu);
    reconnect->setChecked(p.reconnect);
    tabs->setCurrentIndex(0);
    updateControls();
    scroll->setScrollPosition({ 0, 0 });
    updateLibrarySelection();
    status("");
}

void Manager::scanLibrary()
{
    std::vector<std::pair<std::string, fs::path>> entries;
    unsigned skipped = 0;
    std::error_code ec;
    if (fs::exists(directory, ec)) {
        for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() != ".rdp")
                continue;
            try {
                entries.emplace_back(read(it->path(), FileKind::Library).title(), it->path());
            } catch (const std::exception&) {
                ++skipped;
            }
        }
    }
    std::ranges::sort(entries);
    library.clear();
    std::vector<std::string> names { "New connection" };
    for (auto& [label, path] : entries) {
        names.push_back(label);
        library.push_back(path);
    }
    saved->setItems(std::move(names));
    updateLibrarySelection();
    if (ec || skipped)
        status("Some saved connections could not be read.");
}

void Manager::updateLibrarySelection()
{
    auto it = std::ranges::find(library, current);
    saved->setCurrentIndex(it == library.end() ? 0 : 1 + int(it - library.begin()));
    menu.setItemEnabled(deleteItem, !current.empty());
}

void Manager::status(const std::string& text) { message->setText(text); }

void Manager::confirm(std::string title, std::string text, std::string action, std::function<void()> accept)
{
    alert = std::make_unique<ConfirmDialog>(&window, std::move(title), std::move(text));
    alert->setConfirmText(std::move(action));
    alert->setDestructive(true);
    alert->onAccepted = std::move(accept);
    alert->show();
}

void Manager::replaceDraft(std::function<void()> action)
{
    if (form() == original)
        action();
    else
        confirm("Discard connection edits?", "Your changes to this connection have not been saved.", "Discard",
            std::move(action));
}

void Manager::save()
{
    try {
        Profile p = form();
        if (!current.empty()
            && serialize(read(current, FileKind::Library), FileKind::Library)
                != serialize(original, FileKind::Library))
            throw std::runtime_error("This profile changed in another window. Reopen it before saving.");
        auto path = current.empty() ? directory / (base::Uuid::generate().toString() + ".rdp") : current;
        write(path, p, FileKind::Library);
        current = path;
        original = p;
        scanLibrary();
        status("Connection saved.");
    } catch (const std::exception& e) {
        status(e.what());
    }
}

void Manager::remove()
{
    confirm("Delete saved connection?", original.title(), "Delete", [this] {
        std::error_code ec;
        if (fs::remove(current, ec) || !ec) {
            load({});
            scanLibrary();
            status("Connection deleted.");
        } else
            status("Could not delete this connection.");
    });
}

void Manager::open(const fs::path& path)
{
    try {
        auto p = read(path, FileKind::Interchange);
        if (p.name.empty())
            p.name = path.stem().string();
        replaceDraft([this, p] {
            load(p);
            if (p.gateway.empty())
                status("Imported. Review the destination and enable any local sharing you need.");
            else
                status("Imported. This connection uses gateway " + p.gateway + ".");
        });
    } catch (const std::exception& e) {
        status(e.what());
    }
}

void Manager::chooseFile(bool exporting)
{
    Profile p = form();
    if (exporting) {
        try {
            validate(p);
        } catch (const std::exception& e) {
            status(e.what());
            return;
        }
    }
    chooser.setMode(exporting ? FileChooser::Mode::SaveFile : FileChooser::Mode::OpenFile);
    chooser.setFilters({ FileChooser::Filter::fromNameFilter("Remote Desktop (*.rdp *.RDP)") });
    chooser.setTitle(exporting ? "Export connection" : "Open connection");
    if (exporting)
        chooser.setCurrentFile("connection.rdp");
    chooser.onAccepted = [this, exporting, p](const auto& paths, const auto&) {
        if (paths.empty())
            return;
        if (!exporting) {
            open(paths.front());
            return;
        }
        try {
            write(paths.front(), p, FileKind::Interchange);
            status("Connection exported.");
        } catch (const std::exception& e) {
            status(e.what());
        }
    };
    chooser.open();
}

void Manager::connect()
{
    try {
        auto p = form();
        validate(p);
        auto executable = base::paths::findExecutable("xfreerdp3");
        if (executable.empty())
            throw std::runtime_error("Install freerdp3-x11 to connect.");
        if (!std::getenv("DISPLAY"))
            throw std::runtime_error("Enable XWayland in the desktop session to connect.");
        auto session = std::make_unique<Session>(base::paths::runtimeDirectory());
        int id = nextSession++;
        session->onEnded = [this, id](std::string reason) {
            // The process completes inside its event callback. Release it on the next dispatch.
            Application::instance()->loop().post([this, id, reason = std::move(reason)] {
                int selection = active->currentIndex();
                int keep = selection >= 0 ? sessionIds.at(selection) : 0;
                sessions.erase(id);
                updateSessions(keep);
                status(reason);
            });
        };
        session->start(executable, p, password->text(), gatewayPassword->text());
        password->clear();
        gatewayPassword->clear();
        sessions.emplace(id, Active { p.title() + " (" + std::to_string(id) + ")", std::move(session) });
        updateSessions(id);
        status("Started FreeRDP for " + p.title() + ".");
    } catch (const std::exception& e) {
        status(e.what());
    }
}

void Manager::updateSessions(int selection)
{
    std::vector<std::string> labels;
    sessionIds.clear();
    int index = 0;
    for (const auto& [id, entry] : sessions) {
        if (id == selection)
            index = int(labels.size());
        labels.push_back(entry.label);
        sessionIds.push_back(id);
    }
    active->setItems(std::move(labels));
    if (!sessions.empty())
        active->setCurrentIndex(index);
    sessionBar->setVisible(!sessions.empty());
}
} // namespace rdp
