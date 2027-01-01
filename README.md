# <img src="linux/bloodpix.png" width="32" alt=""> bloodpix

A pixel editor for Windows and Linux, written in [Blood](https://github.com/anomalyco/blood). It has layers, animation, GIFs and
sprite sheets, and a command line for scripts.

![bloodpix with an image open, and its menus in Finnish](docs/screenshot.png)

- **Drawing:** pencil, eraser, lines, shapes and fills, with pixel-perfect strokes, symmetry, locked transparency and seamless
  tiling.
- **Selections:** rectangle, ellipse, lasso and magic wand. Selected pixels can be moved, scaled, turned, and copied to and from
  other programs.
- **Animation:** a timeline with a time for each frame, tags, linked frames and an onion skin.
- **Colours:** palettes of up to 256 colours, also generated from the image with dithering. There are adjustments for brightness,
  contrast, hue and saturation, and tools for replacing a colour and drawing outlines.
- **GIFs:** of the whole animation or one tag, enlarged with sharp pixels if you like.
- **Sprite sheets:** from the frames, the layers or a grid, with JSON in bloodpix's own form or Aseprite's.
- **Unsaved work** is copied in the background, and offered back if the program ends unexpectedly.

The window speaks English and Finnish.

## Files

| | |
| --- | --- |
| Projects | `.bpix`, with the layers, frames, tags and palette |
| Opens | Aseprite files, PNG, JPEG, GIF (the first frame), BMP and WebP |
| Exports | PNG, animated GIF, and sprite sheets as PNG with JSON |

Aseprite files open with their layers, frames, tags and palette, and you're told if something can't come along, such as blend
modes. They're never written over: saving makes a project beside them.

An image can be up to 8192 pixels on a side and 64 million pixels in all, with up to 64 layers.

## Building

There are no ready-made programs to download yet. You need Blood 0.0.30, the version that `workspace.blood` names.

**Linux:** some packages and wgpu-native are needed too. [linux/README.md](linux/README.md) lists them, and tells what's different
from Windows.

```sh
linux/build.sh             # makes build/bloodpix and build/bloodpix_cli
linux/build.sh --install   # also puts them into ~/.local, with a menu entry and the .bpix file type
```

**Windows:** Blood's own support for Windows is still experimental. See its
[Windows guide](https://github.com/anomalyco/blood/blob/v0.0.30/docs/windows-bootstrap.md) for setting it up.

```powershell
mkdir build
blood build app -o build/bloodpix.exe
blood build cli -o build/bloodpix_cli.exe
```

## Keys

| Tools | | Everything else | |
| --- | --- | --- | --- |
| B | Pencil | The wheel, or + and − | Zoom |
| E | Eraser | Middle button, or Space | Move the view |
| L | Line | 0, 1 | Fit to window, actual size |
| R, Shift+R | Rectangle, ellipse | Ctrl and the wheel | Brush size |
| G | Fill | X | Swap colours |
| I, or Alt and a click | Eyedropper | S, Shift+S | Symmetry left-right, top-bottom |
| M, Shift+M | Select a rectangle, an ellipse | A | Lock transparency |
| Q | Lasso | Enter, Shift+Enter | Play the tag, the whole animation |
| W | Magic wand | Alt+N, Alt+B | New frame: a copy, an empty one |
| T | Transform | Alt+T | Name the selected frames with a tag |
| | | F3 | Onion skin |

The menus and tooltips show the rest.

## Scripts

`bloodpix_cli` works without a window. This script makes a small animation:

```
new 16 16
draw rect 2 2 12 12 #c02030 --filled
draw line 2 2 13 13 white
frame duplicate
flip horizontal
frame time all 200
save cross.bpix
```

```sh
bloodpix_cli script cross.txt
bloodpix_cli gif cross.bpix cross.gif --scale 8
bloodpix_cli sheet cross.bpix cross.png --source frames --format json-array
```

Scripts write over files without asking. `bloodpix_cli --help` lists all commands and options.

Another program can also control an open window: `bloodpix --control-pipe` takes commands through a named pipe on Windows and a
socket on Linux, and answers in JSON. The edits show at once, and can be undone as usual. The help has the details.

## The code

- `core` is the editing engine, without a window or files.
- `native` is what's needed from Windows and Linux, such as the file dialogs and the clipboard, partly in C.
- `app` is the window.
- `cli` is the command line.

`blood test` runs the tests. On Linux it needs `BLOOD_CC`, as [linux/README.md](linux/README.md) shows.

[bloodimg](https://github.com/Ed-TL/bloodimg) is an image viewer with the same looks, and can hand images over to bloodpix.

## License

[MIT](LICENSE). The files `native/linux/ext-data-control-v1.*` are made from a Wayland protocol and have their own license in
them.
