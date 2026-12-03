# x64 ZoneTool

x64-zt is a standalone fastfile unlinker and linker for x64 Call of Duty titles. x64-zt can link, unlink, and convert assets between games with accurate conversions for the source & target engines in mind.

> [!WARNING]
> `main` currently contains the old x64-zt code. `develop` has been overhauled and is pending a major release. to try the new x64-zt, you can check out [Pre-build releases](https://github.com/auroramod/x64-zt/releases/tag/develop-latest) (which can be unstable and prone to errors)

## Supported games

| Codename | Game |
|---|---|
| **IW3** | Call of Duty 4: Modern Warfare *(dumping)* |
| **IW4** | Modern Warfare 2 *(dumping)* |
| **IW5** | Modern Warfare 3 *(dumping)* |
| **IW6** | Ghosts |
| **S1** | Advanced Warfare |
| **H1** | Modern Warfare Remastered |
| **H2** | Modern Warfare 2 Campaign Remastered |
| **S2** | WWII |
| **IW7** | Infinite Warfare |
| **IW8** | Modern Warfare (2019) |
| **IW9** | Modern Warfare II (2022) |
| **JUP** | Modern Warfare III (2023) *(experimental)* |
| **T9** | Black Ops Cold War *(extremely experimental)* |
| **S4** | Vanguard |

<details>
<summary>Standalone modding support</summary>

What x64-zt can do inside one game, without conversion.

| Game | Dump | Build | Maps | Weapons |
|---|:-:|:-:|:-:|:-:|
| **IW3** | ✅ | ❌ | ❌ | ❌ |
| **IW5** | ✅ | ❌ | ❌ | ❌ |
| **IW6** | ✅ | ✅ | ✅ | ✅ |
| **S1** | ✅ | ✅ | ✅ | ✅ |
| **H1** | ✅ | ✅ | ✅ | ✅ |
| **H2** | ✅ | ✅ | ✅ | ✅ |
| **S2** | ✅ | ✅ | ✅ | ✅ |
| **IW7** | ✅ | ✅ | ✅ | ✅ |
| **IW8** | ✅ | ✅ | ✅ | ✅ |
| **IW9** | ✅ | ⚠️ | ⚠️ | ⚠️ |
| **JUP** | ✅ | 🧪 | 🧪 | 🧪 |
| **T9** | 🧪 | ❌ | ❌ | ❌ |
| **S4** | ✅ | ✅ | ✅ | ⚠️ |

✅ works, ⚠️ partial, 🧪 experimental, ❌ no support

</details>

## Asset conversion

Each arrow is one `--target` port. You can "chain" port stuff, so a IW7 map can go to IW8, build it, then port the IW8 zone to IW9, and so on forward. For example, S1 → S2 works because S1 → H1 and H1 → S2 both work well. S1 → H2 is **S1 → H1 → H2**, a well studied pipeline with no known errors. Other chains can lose data that the source engine has due to being work in progress, but we try our best to minimize data lost and provide accurate conversion.

```mermaid
flowchart TB
    IW3["IW3<br/>Call of Duty 4"] --> IW7
    IW5["IW5<br/>Modern Warfare 3"] --> IW7
    IW7["IW7<br/>Infinite Warfare"] <--> IW8["IW8<br/>Modern Warfare 2019"]
    IW8 --> IW9["IW9<br/>Modern Warfare II"]
    IW9 -.-> JUP["JUP<br/>Modern Warfare III"]
    IW8 -- backport --> OLD["IW8 1.20.4<br/>developer build"]
    S4["S4<br/>Vanguard"] --> IW8
    T9["T9<br/>Black Ops Cold War"] -.-> IW8
    linkStyle 0 stroke:#3fb950,stroke-width:2px
    linkStyle 1,2,3,5,6 stroke:#d29922,stroke-width:2px
    linkStyle 4,7 stroke:#f85149,stroke-width:2px
```

```mermaid
flowchart LR
    IW6["IW6<br/>Ghosts"] --> H1["H1<br/>MW Remastered"]
    S1["S1<br/>Advanced Warfare"] --> H1
    H1 <--> IW7["IW7<br/>Infinite Warfare"]
    H1 <--> H2["H2<br/>MW2 Remastered"]
    H1 <--> S2["S2<br/>WWII"]
    linkStyle 0,1,3 stroke:#3fb950,stroke-width:2px
    linkStyle 2,4 stroke:#d29922,stroke-width:2px
```

| Arrow | Status |
|:-:|---|
| 🟩 | Supported |
| 🟨 | Partial |
| 🟥 | Experimental (dotted) |

The [x64-zt documentation](https://docs.auroramod.dev/x64-zt#game-conversion-support) has more information about asset conversion ([this includes IW8 backporting](https://docs.auroramod.dev/iw8-backport))

## Quick start

1. Put `zonetool.exe` in the game folder next to game exe
2. Dump a zone:

   ```bash
   zonetool.exe dumpzone mp_shipment
   ```

   The assets + `mp_shipment.csv` go to `dump/mp_shipment/`.
3. Put the asset files in `zonetool/<name>/` (create folder if it doesn't exist), and the asset list CSV (like `mp_shipment.csv` or `mod.csv`) in `zone_source/<name>.csv`. A dump CSV is a good start, or the `generatecsv` command for maps. Then build:

   ```bash
   zonetool.exe buildzone <name>
   ```

   The result is `zone/<name>.ff` in the game folder.

> [!CAUTION]
> `buildzone` replaces a zone that has the same name. Back up the stock zone first, or give your zone a new name.

The [x64-zt documentation](https://docs.auroramod.dev/x64-zt) has every command, option, conversion with `--target`, folder layout and the common errors to help you with everything you need.

## Building

You can use `generate.bat`, which uses Visual Studio 2022/2026 and Windows to do so. You can supply specific games through the generate file to include games you're not actively working on:

```bash
generate.bat --games=h1,iw7
```

| Option | Effect |
|---|---|
| `--games=<list>` | Games to build: `all` (default), or a list such as `h1,s2,iw7` |
| `--no-convert` | Skips the converter projects |
| `--copy-to=<folder>` | Copies `zonetool.exe` to this folder after each build |

Then open `build/x64-zt.sln`, or build Release x64 with MSBuild. The result is `build/bin/x64/Release/zonetool.exe`. A converter builds only when its source and target games are both selected.

## Guides

- [x64-zt](https://docs.auroramod.dev/x64-zt)
- [Zonetool Extra](https://docs.auroramod.dev/zonetool-extra)
- [Map porting IW3/4/5 → H1](https://docs.auroramod.dev/map-porting-iw5)
- [Map porting S1 ↔ H1 ↔ H2](https://docs.auroramod.dev/map-porting-s1)
- [Weapon porting H1 → S2](https://docs.auroramod.dev/h1-to-s2-weapon)
- [Weapon porting IW7 → IW8](https://docs.auroramod.dev/iw7-to-iw8-weapon)

If you get stuck, feel free to ask the community in the [Aurora Discord server](http://auroramod.dev/discord).
