# A window for Claude

[中文](README.md)

A small program that fills the empty space beside the text in the Claude desktop app: a gravitational lens computed live on the left, and Claude on the right. Works on Chat and Code pages, remote sessions included.

![The whole window](docs/window.webp)

> An unofficial fan project, not affiliated with Anthropic. Claude is a trademark of Anthropic. Claude is drawn here after ZipZipPipe's fan design.

## Before you use it

- Needs **Windows 11** and the **Claude desktop app** (not the website) in its **dark theme**. This window can only add light, so nothing shows on a light page.
- **The window must be wide enough.** Width divided by your display scaling: things begin to appear at about 1370, and about 1550 is comfortable. A 1920-wide screen works at 100% and 125% scaling; at 150% it is too narrow unless you collapse the sidebar.
- **It reads the picture of the Claude window**, at most five times a second and only 48 rows of pixels, to find where the page is empty. Everything stays in memory: nothing is saved, nothing goes online, and it does not read your files or conversations. The code is here for you to check.
- The program is **not signed**. Windows may stop it the first time: choose "More info", then "Run anyway". You can also build it yourself, or verify the download as shown below.

## Install

1. Download `window-for-claude.zip` from [Releases](../../releases) and unpack it to a folder that will stay where it is.
2. Run `window-for-claude.exe`, then open Claude.
3. An orange daisy appears in the notification area. Click it, or press Ctrl+Alt+X, to hide or show her. Right-click for looks, brightness, power saving, start with Windows, and quit.

To remove it: untick "Start with Windows", quit, and delete the folder.

## Say hello

![Rest the cursor on the glass and she puts her hand to it](docs/hand.webp)

The first time, the right side is dark. Her fingertips touch the glass, and ripples spread from them. Rest the cursor there, and the lamp comes on: her hand is on the other side. If nothing happens for five seconds, she lights it herself.
Later, whenever she is at her desk, rest the cursor on the glass beside her and she will put her hand to it. Move slowly, and her hand follows. To see the desk at any time, pick it under Look.

## Five looks

![Five looks](docs/looks.webp)

| When | Look |
|---|---|
| Daytime, from the first time you meet each day | **Good morning**: an uncoloured pencil drawing. A blue thread comes from your side to her fingertip, and colour spreads from there the longer you stay |
| Daytime, once the colour is complete | **Desk**: she writes while the session writes, looks up when it stops, and follows your cursor a little. Rest it beside her, and she puts her hand to the glass |
| After dark | **Crescent**: lit only by the moon. Rest the cursor on her and she looks up. The small cluster of golden stars gains one for each day together: 100 days make the disc of a daisy, and the rest of the year its petals |
| Late at night | **Observing**: she studies a glass plate. Its four dark spots are the four images of the quasar on the left, changing with it |
| After nine, when you have been away for ten minutes | **Good night**: asleep on her book. She opens one eye when you come back |

## Use your own picture

![Gemini and GPT came too](docs/own.webp)

Friends are welcome: draw a picture on a dark background and put it in the folder. No code, no compiling.
Right-click the daisy → Look → My pictures → Open the pictures folder, and put the picture there: **it appears within a second or two**. Save it again after a change, and the window follows. To go back, choose another look from the menu.
Gemini and GPT are already in there to try, and both blink.

- PNG, JPG or WEBP, on a **nearly black or transparent background**. No need to cut anything out. Anything darker than the page (#191919) cannot be seen, so let a rim of light draw black clothes and hair.
- Portrait works best, with the subject in the lower part. 1536 × 2784, like the samples, is a good size. A narrow strip at the left edge fades out, so keep important things away from it.
- To make it blink, add a second picture of the same size with only the eyes closed, named with `_closed`: `gemini.png` and `gemini_closed.png`. Change nothing but the eyes.
- Name pictures `day`, `night` and `sleep`, and they will take the place of the built-in looks at those times.

## Known limits

- Used for long only on one computer (RX 9070 XT, 4K): 2–7% of the GPU engine, about 1% of one CPU core. **Integrated graphics are untested**; tick "Save power" if it costs too much.
- Several monitors are untested. With several Claude windows it follows the one in use.
- An update of the Claude app may confuse it about where the page is empty. Please open an issue with the `.log` file next to the program (times and layout numbers only, no titles or text).

## Verify the download

Releases are compiled by GitHub from the public source. With the [GitHub CLI](https://cli.github.com):

```powershell
gh attestation verify window-for-claude.exe --repo Guanlin-Liu/window-for-claude
```

## Build it

Install "Desktop development with C++" from Visual Studio 2022 with a Windows 11 SDK (10.0.26100 or later), then run `build.bat`.

## Licences

- Code: [MIT](LICENSE)
- Pictures: [CC BY-NC-SA 4.0, with notes](LICENSE-ART.md). **No commercial use.** Claude, Gemini and GPT are drawn from **ZipZipPipe**'s fan designs, which belong to their creator
- Gemini and GPT are trademarks of Google and OpenAI. The sample pictures are not affiliated with them either
