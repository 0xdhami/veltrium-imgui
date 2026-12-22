# Veltrium

Veltrium is a standalone Windows UI demo built with C++17, Dear ImGui and Direct3D 11. A shader animates the silk background and diffuses the cursor trail through glass panels. Choose two colors in the sidebar or cycle through nine palettes.

![Veltrium showing animated silk, cursor trails, dropdowns and palette changes](docs/veltrium-preview.webp)

[Full-resolution screenshot](docs/veltrium.png) · [60 FPS video file](docs/veltrium-preview.mp4)

To save the 11-second video, open the video file and select **Download raw file**.

The controls demonstrate local UI interactions. Settings last for the current session. The social buttons have no configured links.

## Controls

| Action | Control |
| --- | --- |
| Cycle through nine palettes | Circular arrows at the bottom left |
| Change either color | Click its swatch. Drag the color or hue controls, edit the hex code or drag the RGB values. Click Original to restore the prior color |
| Expand or collapse settings | Click a card heading or its gear |
| Change an option | Click a switch, checkbox, dropdown or input field. Drag either handle of a range slider |
| Bind a key | Click the key field and press a key or mouse button. Backspace clears it and Esc cancels |
| Scroll | Use the wheel over the desired column |
| Move the menu | Drag the top bar |
| Change size | Ctrl and plus or minus. Ctrl+0 restores the default |
| Pause the background or turn off blur and glow | Open Settings |
| Hide or restore the panel | Insert |
| Switch between fullscreen and windowed mode | F11 |
| Dismiss a popup or exit | Esc |

The default panel measures 1248 × 864 at 1920 × 1080. It scales to fit smaller displays. Rendering synchronizes with the display and uses a one-frame DXGI queue when available. A click leaves a small pulse of light. Moving the pointer draws a narrow highlight with a flowing accent-colored trail. The trail fades independently of the silk animation. Turn off Glow in Settings to stop new trails.

The first three pages follow the recording *ImGui Menu Veltrium | ImGui Blur, Glow & Animated Silk*. The remaining pages are illustrative layouts.

## Build

Install Visual Studio with Desktop development with C++, the Windows SDK and a compatible CMake release (3.21 or newer). Run these commands in PowerShell from this directory.

```powershell
cmake -S . -B build -A x64 -DVELTRIUM_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\Veltrium.exe
```

The executable embeds its assets and runs offline. Use `--capture frame.png` for a 1080p render or `--benchmark timing.txt` for a 240-frame offscreen throughput test. The measurement excludes display presentation.

## Included assets

- [Dear ImGui 1.91.9b](https://github.com/ocornut/imgui/releases/tag/v1.91.9b) under the [MIT license](vendor/imgui/LICENSE.txt).
- [Inter](https://github.com/rsms/inter) at weight 535 under the [SIL Open Font License](assets/Inter-OFL.txt).
- 31 glyphs from the [ff0l icon library](https://ff0l.github.io/ff0l-icon-library/preview/), remapped from Remix Icon 4.9 under the [Remix Icon License](assets/Remix-LICENSE.txt).
