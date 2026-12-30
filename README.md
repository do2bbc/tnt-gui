# TNT GUI

Native GTK4/libadwaita client for the [TNT packet radio terminal](https://github.com/do2bbc/tnt).

This repository currently contains the desktop application foundation:

- responsive channel navigation;
- transcript and message entry;
- connect/disconnect application actions;
- GTK4/libadwaita application metadata;
- a clear separation from TNT's historical terminal renderer.

The GUI connects to a TNT daemon through its versioned `TNTGUI 1` JSON frontend.
Its main view follows the TNT terminal layout: horizontal channel keys, input
and sent history at the top, received output in the center, AX.25 monitor at the
bottom, and status/backscroll information below. It does not parse terminal
escape sequences; the legacy `tnt` and `tntc` clients remain usable
independently.

The upper pane is the editable prewrite buffer: earlier lines are protected,
the cursor stays after the current line, and Enter submits that line through
TNT's normal input editor. F1-F10, F11 and F12 select channels, monitor and
command mode. Tab followed by two channel digits selects channels the same way
as TNT's `TAB 02` input. The bottom channel strip displays the TNT 10-channel window and
the opposite backend (`[AFU]` while CB is active, `[CB]` while AFU is active).

F11 replaces the channel panes with the full monitor view and leaves the TNT
status/channel row at the bottom. F1-F10, F12 or a channel command return to the
corresponding channel or command view.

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

Connect directly from the command line with:

```sh
build/src/tnt-gui --tnt-address unix:/path/to/tntsock
```

## Connecting

Start TNT as a daemon with a frontend socket, then select **Connect** and enter
either `unix:/path/to/tntsock` or `host:port`. Prefer an absolute Unix socket
path; a relative path is resolved from the GUI process's working directory.

The current protocol supports channel snapshots, state changes, traffic,
connect, disconnect and sending. File transfers, mailbox and monitor views
remain available through `tntc` until later protocol versions.
