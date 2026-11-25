# Eclipse Java (`vEclipse`)

Lightweight, stealth-first Windows & Linux overlay built on the non-elevated `v2.1.x` architecture, rebranded as **Eclipse Java** (`eclipse-java.exe` / `eclipse-java-cli.exe`).

### What's New
- **Ctrl + C / Ctrl + V Inside Overlay**: Full clipboard copy/paste (text & images) inside ChatGPT and popups across all typing modes (both Green LED and Black LED).
- **Super Copy (`Ctrl + Shift + C`)**: Hardened, focus-free selection extraction across Win32 (`Edit` / `RichEdit`) and 4-layer UI Automation (`TextPattern` / `TextPattern2`, cursor `ElementFromPoint`, 256-node descendant scan for Electron/Chromium, `SelectionPattern`, and lazy-tree retry) — copies selected text directly to your clipboard without stealing focus.
- **Black Dot LED (`Alt + M`)**: 3-state typing cycle (**Grey** = main app, **Green** = overlay only, **Black** = mirror typing from main window into the overlay's blinking cursor, even when hidden).
- **Streamlined ChatGPT-Only UI**: Removed Lab, Hardware, and Local AI Model (`llama.cpp`) pages; double-click `recovery` on the 404 screen to open ChatGPT mode.
