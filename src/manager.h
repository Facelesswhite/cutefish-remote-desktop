#pragma once

#include "session.h"
#include "ui/dialog_window.h"
#include "ui/file_chooser.h"
#include "ui/menu.h"
#include "ui/window.h"

#include <array>
#include <map>

namespace cutefish::ui {
class Column;
class Row;
class ComboBox;
class Label;
class TextField;
class Switch;
class SegmentedControl;
class ScrollView;
} // namespace cutefish::ui
namespace rdp {
namespace ui = cutefish::ui;

class Manager {
public:
    explicit Manager(const std::filesystem::path& file);

private:
    void build(ui::Column* root);
    void updateControls();
    Profile form() const;
    void load(const Profile& p, std::filesystem::path id = {});
    void scanLibrary();
    void updateLibrarySelection();
    void save();
    void remove();
    void open(const std::filesystem::path& path);
    void chooseFile(bool exporting);
    void connect();
    void updateSessions(int selection);
    void status(const std::string& text);
    void confirm(std::string title, std::string text, std::string action, std::function<void()> accept);
    void replaceDraft(std::function<void()> action);

    ui::Window window;
    ui::FileChooser chooser { &window };
    ui::Menu menu;
    std::unique_ptr<ui::ConfirmDialog> alert;
    std::filesystem::path directory, current;
    std::vector<std::filesystem::path> library;
    Profile original;
    int nextSession = 1;
    struct Active {
        std::string label;
        std::unique_ptr<Session> session;
    };
    std::map<int, Active> sessions;
    std::vector<int> sessionIds;

    ui::ComboBox *saved, *mode, *display, *audio, *cert, *gatewayMode, *gatewayAccount, *active;
    ui::SegmentedControl* tabs;
    ui::ScrollView* scroll;
    std::array<ui::Column*, 3> pages;
    ui::Column *appFields, *gatewayFields;
    ui::Row *dimensions, *sessionBar;
    ui::TextField *name, *host, *user, *domain, *password, *program, *arguments, *workDir;
    ui::TextField *width, *height, *folder, *gateway, *gatewayUser, *gatewayPassword, *broker;
    ui::Switch *clipboard, *microphone, *printers, *reconnect;
    ui::Label* message;
    size_t deleteItem;
};
} // namespace rdp
