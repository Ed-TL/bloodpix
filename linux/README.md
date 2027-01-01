# bloodpix on Linux

Made and tested on PikaOS (Debian) with the Zoolander desktop on Wayland, last on 1 January 2027 with Blood 0.0.30.

## Building

You need:

- Blood in the version that `workspace.blood` names, on the `PATH` or in `../tools/blood-<version>`.
- Clang 19 or newer, and the development packages:

  ```sh
  sudo apt install clang pkg-config libwayland-dev libxkbcommon-dev libxcb1-dev libdbus-1-dev libfreetype-dev libharfbuzz-dev libfontconfig-dev
  ```

- [wgpu-native 29](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1): unpack `wgpu-linux-x86_64-release.zip` into
  `../tools/wgpu-native-29`, or set `WGPU` to where it is.

```sh
linux/build.sh             # makes build/bloodpix and build/bloodpix_cli
linux/build.sh --install   # also puts them into ~/.local, with a menu entry and the .bpix file type
BLOOD_CC=../tools/wgpu-native-29/bin/wgpu-clang blood test
```

wgpu-native goes into the program, so `build/bloodpix` runs without it. It needs a Vulkan driver.

## What's different from Windows

- The settings are in `~/.config/bloodpix`, and the list of recent files and copies of unsaved work in `~/.local/state/bloodpix`.
- File dialogs come from the desktop's portal (`xdg-desktop-portal`). They're programs of their own, so the window goes on
  meanwhile: `native.ask_file` says `Open` until the user is done, and the job starts over on every turn until then. Not all of
  them ask before a file is replaced, so the editor does.
- Images on the clipboard need `ext-data-control-v1` or `wlr-data-control` from the desktop. GNOME and X11 have neither, and there
  the editor only pastes its own copies. What was copied is gone when the editor closes, unless the desktop keeps it.
- `--control-pipe name` makes the socket `$XDG_RUNTIME_DIR/name.sock`.
- `ui` doesn't tell when a key comes up on Linux in Blood 0.0.30. So Space turns panning on, and Space, Escape or choosing a tool
  turns it off.
- `ui` has no external image slots and can't read a window back on Linux in Blood 0.0.30. So the canvas is an ordinary image, and
  `screenshot` draws the window once more off the screen.

`native/linux/ext-data-control-v1.*` come from `wayland-scanner` and wayland-protocols 1.50.
