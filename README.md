# HorizonOS Application Store

A website where you can download apps for [HorizonOS](https://github.com/NumberizeGaming/HorizonOS) and ParadiseOS.

**Open the store:** https://numberizegaming.github.io/HorizonOS-AppStore/

Every app is a single `.hzapp` file, the same native app format as the Fireworks app that comes with HorizonOS.

## Installing an app

1. On HorizonOS, open **Start > App Store** (or open the store page in Horizon Browser).
2. Pick an app and click **Download**.
3. The browser installs it to `/Apps` and offers to open it straight away. You can also find it later in **Start > More Apps**.

On HorizonOS 1.5.2 and older, the file is saved to `/Downloads`. Open it from Files to run it.

## The apps

| App | What it is |
| --- | --- |
| Brick Bounce | Bounce the ball and clear the bricks. Nine levels. |
| Sticky Notes | A note that saves itself to your Documents. |
| Stopwatch | Laps and a countdown timer with a chime. |
| Pocket Piano | Two octaves you can play with the mouse or keyboard. |
| Fireworks | The example app from the SDK. |
| Hundred Horizons | A benchmark that boots 100 openHorizon VMs at once and scores your PC out of 100. |
| QwenRunner | Chat with a Qwen AI model, running on your own PC. Bring your own .gguf model. |

Hundred Horizons carries the data sectors of [openHorizon](https://github.com/NumberizeGaming/openHorizon) 1.0 (MIT licence) in `src/hundred/disc.h`, made by `tools/disc.ps1`. QwenRunner doesn't include a model: Qwen2.5 0.5B Instruct (Apache 2.0) from [huggingface.co/Qwen](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF) is a good first one.

## Making an app

- `sdk/` holds the HorizonOS app SDK: `hzapp.h` (the API), `hzrt.c`, `app.ld` and `mkhzapp.c`.
- `src/` holds the source of every app in the store.
- `apps.json` lists the apps, with their names, categories and descriptions.

To build everything (needs [Zig](https://ziglang.org/)):

```powershell
.\tools\build.ps1 -Zig C:\path\to\zig.exe
```

This builds 32-bit and 64-bit images of each app, packs them into `apps/*.hzapp` with their icons, and rebuilds the pages. `.\tools\site.ps1` rebuilds only the pages.

To add your own app, put its source in `src/`, add it to `apps.json`, and open a pull request. The [Make an app](https://numberizegaming.github.io/HorizonOS-AppStore/make.html) page has the details.
