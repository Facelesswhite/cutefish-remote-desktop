# Cutefish Remote Desktop

Open **Remote Desktop** from the Cutefish launcher. Enter the server and your account, then choose **Connect**. A server can be a DNS name, IPv4 address or bracketed IPv6 address with an optional port. For example, `office.example.com:3390` or `[2001:db8::10]:3389`.

Choose **RemoteApp** to open an individual application published by a Remote Desktop Services host. Enter the alias supplied by your administrator, such as `||Finance`, or an executable path that the server permits. Program arguments and the working directory refer to the remote computer. You can also open an administrator-provided `.rdp` file from Files or the **File** menu and review it before connecting.

## Connection settings

- **Display & sharing** controls window resizing, fixed resolution, full screen, multiple monitors and audio playback. Enable clipboard, microphone, printer or folder redirection here. The chosen local folder appears on the remote computer as `\\tsclient\Shared`. Redirection also depends on server policy and devices available to FreeRDP.
- **Gateway & security** configures an RD Gateway, optional separate gateway credentials, a broker routing hint and automatic reconnection. Certificate verification uses the system trust store by default. For a known self-signed server, **Trust on first use** remembers its first certificate and rejects subsequent changes.
- **Save** keeps the current profile in the saved connections list. **File** includes new, open, export and delete. Open sessions run independently. Choose one under **Open sessions** to disconnect it. Closing the manager asks before disconnecting all sessions.

Passwords go to FreeRDP through its standard input and are cleared from the editor after launch. The profile library lives in `$XDG_CONFIG_HOME/cutefish/remote-desktop/profiles`, normally `~/.config/cutefish/remote-desktop/profiles`. Import reads supported settings from UTF-8 and BOM-marked UTF-16 files. Imported files open with local sharing disabled and the default certificate policy. Export writes a standard password-free `.rdp` file. Local folder paths and trust-on-first-use preferences stay in the library.

## Build and install

From the root of this repository, with the Cutefish toolkit installed on Debian 13:

```sh
sudo apt install cmake ninja-build g++ freerdp3-x11 xwayland shared-mime-info desktop-file-utils
cmake -S . -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
sudo update-mime-database /usr/share/mime
sudo update-desktop-database /usr/share/applications
```

The connection manager uses Cutefish's native Wayland toolkit. FreeRDP 3 opens the remote windows through XWayland. File and folder pickers use the desktop file chooser portal.

```sh
cutefish-remote-desktop
cutefish-remote-desktop ~/Downloads/work.rdp
```
