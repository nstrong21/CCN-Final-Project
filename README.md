# Chat and Whiteboard

## Requirements

Windows, Visual Studio C++ build tools, and Qt 6 with the MSVC 64-bit kit. The backend does not require Qt.

## Build and run the server

From the `Code` folder:

```bat
build-windows.cmd
chat_server.exe
```

Keep the server running while using the clients. Stop it before rebuilding.

## Build and run the GUI

Open **x64 Native Tools Command Prompt for Visual Studio**, navigate to `QT Code`, and run:

```bat
set "PATH=C:\Qt\6.12.0\msvc2022_64\bin;%PATH%"
if not exist build-qmake mkdir build-qmake
cd build-qmake
qmake ..\qt-chat.pro
nmake release
release\qt_chat.exe
```

Adjust the Qt path if needed. Close the GUI before rebuilding.

## Use the application

1. Open two GUI instances.
2. Enter a username, server address `127.0.0.1`, and port `5000`, then click **Connect**.
3. Send chat messages or draw using the color and pen-width controls.
4. Select **TCP** or **UDP** for drawing. Changing modes clears the board for everyone.

For two computers, run `chat_server.exe 5000 0.0.0.0` on the server computer. Connect both computers to the same local network and enter the server computer's IPv4 address in each GUI. Allow TCP and UDP port 5000 through the server's firewall. The other computer needs the GUI and its matching Qt runtime dependencies.

## Run a drawing test

Connect both clients, select a mode, and click **Start trial / clear**. Click **Run test drawing** on only one client. After it finishes, wait until counters settle, then **Export CSV** from both clients before clearing or changing modes.
