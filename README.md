# Unofficial Smash Hit port for PSP

A fan-made PSP remake of the engine behind *Smash Hit*, plus a Windows converter that builds the game from **your own copy** of the Android game.

> **No APK is included. You need your own copy of Smash Hit version 1.0.0 for Android.** The converter is made for that version only.

> **This is not made, approved or supported by Mediocre AB.** *Smash Hit* and everything in it belong to Mediocre. This project contains no levels, pictures, music or sounds from the game, and no APK. Please don't ask for those files or share the ones the converter makes.

## What you need

- A PSP that can run homebrew (custom firmware)
- A memory stick with about 80 MB free
- A Windows PC and a USB cable
- Your own copy of the **Smash Hit 1.0.0** Android APK. Other versions are not supported.

## Setup, step by step

### 1. Get the converter
Download `SmashHit-PSP-Converter.zip` from this repository's **Releases** page and extract it. `SmashHitPSP.exe` is inside. You can also build it yourself, see below.

Windows may show a warning because the program isn't signed. If you'd rather not run it, build it from the source.

### 2. Build your game
1. Open `SmashHitPSP.exe`.
2. Next to **Your Smash Hit 1.0.0 APK**, press **Browse** and pick your APK. You can also drag it onto the window.
3. Under **Where to put the PSP folder**, keep the suggested folder on your desktop, or choose another one. Use a short path such as `C:\PSPGame`, because Windows has trouble with very long paths.
4. Press **Convert** and wait until it says **Done**.

You now have a folder called `PSP`.

### 3. Copy it to the PSP
1. Connect the PSP with USB. On the PSP, go to **Settings > USB Connection**.
2. Copy the `PSP` folder to the top of the memory stick, next to the `PSP` folder that's already there. Let Windows merge them.
3. Check that this file exists: `PSP/GAME/SMASHHIT/EBOOT.PBP`. The `data` folder must be next to it.
4. Eject the drive in Windows, then leave USB mode on the PSP.

### 4. Play
On the PSP, go to **Game > Memory Stick > Smash Hit**.

## Controls

| In a level | |
|---|---|
| Analog stick or D-pad | Aim |
| Cross or R | Throw a ball |
| Square or L | Use a power-up |
| Start | Pause |

| In the menu | |
|---|---|
| Left / Right | Choose a checkpoint |
| Cross | Play |
| Select | Score |
| Triangle | Options |
| Square | More |
| Circle | Help, or back |

## Updating

Run the new converter and copy the `PSP` folder over the old one. Your progress is in `PSP/GAME/SMASHHIT/save.dat`; the converter doesn't make or change that file.

## Problems

- **"Game files are missing"**: the `data` folder isn't next to `EBOOT.PBP`. Copy the whole `PSP` folder again.
- **"Path too long" in Windows**: convert to a short folder such as `C:\PSPGame`.
- **The game isn't in the PSP menu**: check the path in step 3, and that custom firmware is running.

## Known limits

- It has been run on a real PSP-1000, but it doesn't hold 60 fps in every room there. When it gets slow, it turns off smoke, mirror balls and bending glass by itself. Other PSP models haven't been tested.
- The game has no banner, background or music in the PSP's own menu.
- The physics and effects are rebuilt to act like the original, so small differences are possible.

## Building from source

**The PSP program** needs [pspdev](https://github.com/pspdev/pspdev) with Lua 5.4, libvorbis and libogg. In Linux or WSL:

```
psp/build.sh
```

**The converter** uses the C# compiler that comes with Windows. Build the PSP program first, because it gets packed inside the exe:

```
converter\build.cmd
```

`tools/PspMedia.cs` is an optional tool that makes ATRAC3 music and packs an `EBOOT.PBP`. It isn't needed for the steps above.

## Credits

*Smash Hit* was created by [Mediocre](https://www.mediocre.se). If you like it, please support the original game.

The PSP program uses Lua, libvorbis, libogg and PSPSDK. Their licenses are in [`licenses`](licenses).
