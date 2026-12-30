# TNT GUI

Native GTK4/libadwaita client for the [TNT packet radio terminal](https://github.com/do2bbc/tnt).

This repository currently contains the desktop application foundation:

- responsive channel navigation;
- transcript and message entry;
- connect/disconnect application actions;
- GTK4/libadwaita application metadata;
- a clear separation from TNT's historical terminal renderer.

The existing TNT frontend socket transports terminal output and key presses. A
native client should not parse terminal escape sequences, so the GUI waits for
a versioned, structured TNT IPC protocol. The legacy `tnt` and `tntc` clients
remain usable independently.

## Dependencies

On Debian or Ubuntu:

```sh
sudo apt install meson ninja-build libgtk-4-dev libadwaita-1-dev
```

## Build

```sh
meson setup build
meson compile -C build
```

Run the development build with:

```sh
build/src/tnt-gui
```

## Protocol direction

The next implementation step is a versioned protocol served by TNT over its
frontend socket. It will expose typed events for channels, connection state,
traffic and command results, plus typed actions for connecting, disconnecting,
selecting channels and sending messages.
