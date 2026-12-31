# A window for Claude

[中文](README.md)

A background for the Claude desktop app: Claude sits to the right of the text, and a night sky fills the left. Any character, pose or style you like can take their place.

![The whole window](docs/window.webp)

> An unofficial fan project, not affiliated with Anthropic. Claude is a trademark of Anthropic. Claude is drawn here after ZipZipPipe's fan design.

## Before you use it

- Needs **Windows 11** and the **Claude desktop app** (not the website) in its **dark theme**. This window can only add light, so nothing shows on a light page.
- **The window must be wide enough**: width divided by your display scaling should be about 1550 or more. On a 1920-wide screen at 150%, collapse the sidebar first.
- **It reads the picture of the Claude window**, only to find where the page is empty: at most five times a second, 48 rows of pixels, in memory. Nothing is saved, nothing goes online.
- The program is **not signed**. Windows may stop it the first time: choose "More info", then "Run anyway". If Smart App Control is on, it blocks unsigned programs and cannot allow a single one. Please skip this program then; it is not worth turning that protection off.

## Install

1. Download `window-for-claude.zip` from [Releases](../../releases) and unpack it to a folder that will stay where it is.
2. Run `window-for-claude.exe`, then open Claude.
3. An orange daisy appears in the notification area. Click it (or press Ctrl+Alt+X) to hide or show the window. Right-click for looks, brightness, start with Windows, and quit.

To remove it: untick "Start with Windows", quit, and delete the folder.

## Say hello

![Rest the cursor on the glass and she puts her hand to it](docs/hand.webp)

The first time, the right side is dark and her fingertips touch the glass. Rest the cursor there, and the lamp comes on.
Later, whenever she is at her desk, rest the cursor beside her hand and she will put it to the glass.

## Five looks

![Five looks](docs/looks.webp)

They change with the time of day. To keep one, right-click and pick it under Look.

- **Good morning**: a pencil drawing when you first meet each day. The longer you stay, the more colour it has.
- **Desk**: once the colour is complete. She writes while the session writes, and looks up when it stops.
- **Crescent**: after dark. The small cluster of golden stars gains one for each day together, and in a year it opens into a daisy.
- **Observing**: late at night, she studies a glass plate against the light.
- **Good night**: after nine, when you have been away for ten minutes, she falls asleep on her book.

## Make it yours

![Gemini and GPT came too](docs/own.webp)

Put a picture in the `pictures` folder and it appears within a second or two. Both sides can be changed. Gemini and GPT are already in there to try: right-click → Look → My pictures.
How to prepare and name pictures is in [pictures/README.txt](pictures/README.txt). Or hand it to your own Claude: let it read that file and the source in `src`, and make the change for you.

## The sky on the left

It is a gravitational lens, with every pixel computed live from the lens equation. The arcs are all one galaxy, and the four bright points are one quasar: its light reaches us along four paths, so they brighten one after another. How it is computed: [docs/lens.md](docs/lens.md) (in Chinese).

## It covers nothing and changes nothing

It is a transparent window on top of Claude's that only adds light to the colours below. Text stays readable and clicks pass through. Nothing is injected into the Claude app or modified in it. When nobody can see it, it stops.

## Known limits

- Used for long only on one computer (RX 9070 XT, 4K, 2–7% of the GPU). **Integrated graphics and several monitors are untested**; tick "Save power" if it costs too much.
- An update of the Claude app may confuse it about where the page is empty. Please open an issue with the `.log` file next to the program (times and layout numbers only).

## Verify and build

Releases are compiled by GitHub from the source here, see [Actions](../../actions). With the [GitHub CLI](https://cli.github.com) you can check a download:

```powershell
gh attestation verify window-for-claude.exe --repo Guanlin-Liu/window-for-claude
```

To build it yourself, install "Desktop development with C++" from Visual Studio 2022 with a Windows 11 SDK (10.0.26100 or later), then run `build.bat`.

## Licences

- Code: [MIT](LICENSE)
- Pictures: [CC BY-NC-SA 4.0, with notes](LICENSE-ART.md). **No commercial use.** Claude, Gemini and GPT are drawn from **ZipZipPipe**'s fan designs, which belong to their creator
- Gemini and GPT are trademarks of Google and OpenAI. These pictures are not affiliated with them either
