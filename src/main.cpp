#include "manager.h"
#include "ui/application.h"

#include <cstdio>
#include <sys/stat.h>

int main(int argc, char** argv)
{
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) {
        bool help = argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h");
        std::fprintf(help ? stdout : stderr, "Usage: cutefish-remote-desktop [connection.rdp]\n");
        return help ? 0 : 2;
    }
    umask(0077);
    cutefish::ui::Application app(argc, argv);
    app.setApplicationId("cutefish-remote-desktop");
    rdp::Manager manager(argc == 2 ? argv[1] : "");
    return app.run();
}
