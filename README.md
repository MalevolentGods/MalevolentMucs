# Malevolent Mucs

Malevolent Mucs is a free desktop app for Mac and Windows that splits a recording into its parts: vocals, drums, bass and more. Feed it a song, listen to each part on its own, change the mix, and save the parts as separate files for your music software.

Splitting happens on your own computer. Your recordings are never uploaded.

![The stems screen with four colored waveforms, a mixer with a fader, mute and solo for each part, and the export panel](docs/images/stems.png)

- **Two, four or six parts.** Vocals and accompaniment; vocals, drums, bass and other; or those four plus guitar and piano.
- **A choice of models.** Four Demucs models and two Stem Fission models, which you download from inside the app.
- **A mixer.** Level, mute and solo for each part, looping, and a switch back to the original recording.
- **Files that line up.** Every stem starts and ends with the original, so they fall into place in a DAW.
- **Works offline** once you have a model.

> [!NOTE]
> This is a beta. If something goes wrong, please [open an issue](https://github.com/MalevolentGods/MalevolentMucs/issues).

**Contents:** [What you need](#what-you-need) · [Install](#install) · [First steps](#first-steps) · [Choosing a model](#choosing-a-model) · [YouTube](#import-from-youtube) · [Graphics cards on Windows](#graphics-cards-on-windows) · [Privacy](#privacy-and-internet-use) · [Problems](#if-something-goes-wrong) · [Uninstall](#uninstall) · [Licence](#licence-and-rights)

## What you need

| | Mac | Windows |
|---|---|---|
| System | macOS 14 or newer | Windows 11, 64-bit |
| Processor | Apple silicon (M1 or newer) | Intel or AMD |
| Memory | 8 GB or more; for Stem Fission, 16 GB (Small) or 24 GB (Large) | The same |
| Disk space | 84 MB for the Balanced model, and roughly 100 MB of working space for each minute of a recording split into four parts | The same |

There is no version for Intel Macs, Linux or Windows on ARM.

## Install

Download the app from the **[Releases page](https://github.com/MalevolentGods/MalevolentMucs/releases)**. Under the newest version, open **Assets** and pick one file:

| File ending in | For |
|---|---|
| `macOS-arm64.dmg` | Mac |
| `Windows-x64-Setup.exe` | Windows, with an installer |
| `Windows-x64-Portable.zip` | Windows, without installing |

You can ignore the files that start with `mg-`. They are for MG Launcher.

The app isn't signed with Apple or with a Windows certificate, so both systems warn you the first time. Only continue if you downloaded it from the page above.

### Mac

1. Open the `.dmg` file and drag **Malevolent Mucs** to **Applications**.
2. Open the app. macOS says that it can't check it. Close that message.
3. Open **System Settings**, then **Privacy & Security**. Scroll down to the message about Malevolent Mucs and select **Open Anyway**.
4. Confirm. macOS remembers your choice for this copy of the app.

### Windows

1. Run the `Setup.exe` file. If Windows shows "Windows protected your PC", select **More info**, then **Run anyway**.
2. Install for everyone on the PC, which needs an administrator, or only for yourself.
3. Start **Malevolent Mucs** from the Start menu.

For the portable version, extract the whole zip file first, then start `Malevolent Mucs.exe` in the extracted folder.

## First steps

### 1. Get a model

The app needs a model, the part that has learned to tell a voice from a drum. Models aren't included in the download, so the app asks for one the first time. **Balanced** suits most songs and is only 84 MB. Select **Later** to [choose a different one](#choosing-a-model).

![The first screen offers to download the Balanced model](docs/images/first-run.png)

### 2. Feed it a recording

Drop a file on the monster, or select **Choose file**. It takes WAV, FLAC, MP3, MP4, M4A and MOV files, and uses the sound of a video. You can also [paste a YouTube link](#import-from-youtube).

On the right, choose:

- **Model:** which one does the splitting.
- **Split into:** two parts give you vocals and accompaniment. Four give you vocals, drums, bass and other. With the Extended model you get six instead of four.
- **Run on:** GPU is usually much faster, and CPU works everywhere. On Windows, this choice appears only with [certain graphics cards](#graphics-cards-on-windows).
- **Save in:** the folder for exports.

Recordings over 120 minutes need a tick in **Allow recordings over 120 minutes**.

![The import screen with a song loaded, the list of models, and the button that starts the separation](docs/images/import.png)

### 3. Separate

Select **Separate into 4 parts** and wait. You can cancel at any time. If you already have a result, it is kept until the new one is finished.

![The monster chews while a progress bar shows 47 percent](docs/images/separating.png)

### 4. Listen and mix

- Press **Play** or the space bar. Click the waves to jump to another place.
- Drag across the waves to loop a section.
- Use the faders, **Mute** and **Solo** to hear the parts you want.
- Switch **Listen to** between **Original** and **Mix** to compare.

No model is perfect. Parts can share some sound, and a part that the song doesn't have comes out almost silent.

### 5. Export

There are two ways to save your work:

- **Export stems** saves each ticked part as its own file, at its original level. Faders, mute and solo don't change these files.
- **Export this mix** saves one file that sounds the way you hear it now. Mute the vocals first, for example, to make a backing track.

Choose WAV (16-bit, 24-bit or 32-bit float) or FLAC (16-bit or 24-bit). The sample rate matches the recording unless you pick 44.1, 48, 88.2 or 96 kHz.

Files go to `Music/Malevolent Mucs` unless you choose another folder. Each export gets a new folder, and existing files are never replaced. To use the stems in a DAW, drag them all to the same start position.

> [!IMPORTANT]
> Export what you want to keep before you close the app. Separated parts that you haven't exported are not kept for the next time.

![The app lists the four files it saved](docs/images/exported.png)

## Choosing a model

| Model | Parts | Model size | Good to know |
|---|---|---|---|
| **Balanced** | 2 or 4 | 84 MB | The best place to start |
| **Fast** | 2 or 4 | 167 MB | An older, lighter model. The quickest Demucs model on a CPU |
| **High quality** | 2 or 4 | 336 MB | Four specialist models, one for each part. Slow on a CPU |
| **Extended** | 2 or 6 | 55 MB | Adds guitar and piano. Piano is weak, and guitar doesn't work for every sound |
| **Stem Fission Small** | 2 or 4 | 1.8 GB | Meta's newer model, in its faster version |
| **Stem Fission Large** | 2 or 4 | 4.1 GB | The largest and slowest |

To get a model, select it in the list. The app shows what it needs and asks before it downloads anything. Select **Remove** beside a model to free the space again.

With Extended, the mixer shows all six parts:

![The stems screen with vocals, drums, bass, guitar, piano and other](docs/images/stems-six.png)

**Stem Fission** runs on Python, which the app sets up for you in its own folder. That adds to the download: at least 2 GB in total for Small, and a few GB more on a PC with an NVIDIA card. Setup on Windows needs over 10 GB of free disk space. On Windows it may also ask you to install Microsoft's free Visual C++ runtime. The Demucs models need none of this.

![The Stem Fission setup lists the system, download, disk space and memory it needs before anything is downloaded](docs/images/stem-fission-setup.png)

### How long it takes

These are approximate times for a 4-minute song on two fast computers. Others take longer, especially on the CPU with 16 GB of memory or less, because the app then works on less of the song at once.

| Model | Mac with M5 Ultra, GPU | The same Mac, CPU | PC with Ryzen 7 7800X3D, CPU |
|---|---|---|---|
| Balanced | 3 seconds | 1 minute | 3 minutes |
| Fast | 4 seconds | Not measured | 2 minutes |
| High quality | 9 seconds | Not measured | 10 minutes |
| Extended | 3 seconds | 1 minute | 3 minutes |
| Stem Fission Small | 10 seconds | Not measured | Not measured |
| Stem Fission Large | 10 minutes | Not measured | Not measured |

Without a graphics card that it can use, Stem Fission is much slower than the Demucs models.

## Import from YouTube

Paste a link to one public or unlisted video, tick the box that says you have the rights to download and process it, and select **Import**. You confirm this for every video. Private videos, live streams and videos that need a sign-in don't work.

The first time, the app asks to download two free tools, [yt-dlp](https://github.com/yt-dlp/yt-dlp) and [Deno](https://deno.com), about 80 MB together. YouTube changes often, so the app also looks for a newer yt-dlp when you import a video, at most once a day.

![The one-time YouTube setup explains the two tools](docs/images/youtube-setup.png)

## Graphics cards on Windows

On a Mac, the Demucs models use the GPU without any setup. On Windows, the app can use some graphics cards after an extra download. Select **GPU** under **Run on**, and it checks your card and shows what is needed.

| Card | Status | Needs |
|---|---|---|
| AMD Radeon RX 9070, 9070 XT, 9060 XT, 7900 XTX and 7700, AI PRO R9700, PRO W7900 and PRO W7900 Dual Slot | Tested on an RX 7900 XTX: about 10 seconds for a 4-minute song with Balanced | Windows 11, AMD driver 26.2.2 or newer, 2.3 GB download, 10 GB of free disk space |
| NVIDIA RTX and GTX 16 series | **Untested** | Driver 580 or newer, about 3 GB download, 10 GB of free disk space |
| Intel Arc | **Untested** | Windows 11, about 2 GB download, 8 GB of free disk space |

With an NVIDIA card, Stem Fission finds the card during its own setup. If a card fails during a Demucs job, the app splits the song on the processor instead and tells you so.

## Privacy and internet use

Your recordings and stems stay on your computer. The app goes online only for:

- models, from Hugging Face, when you ask for one
- Python and the packages for Stem Fission or GPU support, from GitHub, PyPI, pytorch.org or AMD, when you agree to set them up
- yt-dlp, Deno and the video itself, when you import from YouTube

## If something goes wrong

| Problem | What to try |
|---|---|
| The system won't open the app | Follow the steps for [Mac](#mac) or [Windows](#windows) above. |
| It runs out of memory | Close other apps, or choose a smaller model. |
| There isn't enough disk space | Free some space. The app says how much it needs. For an export, you can also choose another folder. |
| A file is "damaged or cut off" | Get a fresh copy, or select **Use it anyway** to work with the part that can be read. |
| A YouTube video doesn't import | Try again later, since YouTube changes often. You can also open a copy of the recording from your computer. |
| Splitting failed | Select **Show details**, then **Try again**. Your recording and your last result are safe. |

If that doesn't help, [open an issue](https://github.com/MalevolentGods/MalevolentMucs/issues). Include your system, the model you used and the text under **Show details**. Don't attach recordings that you aren't allowed to share, because issues are public.

## Uninstall

- **Mac:** move the app from Applications to the Trash.
- **Windows:** open **Settings**, then **Apps**, then **Installed apps**, and uninstall Malevolent Mucs. For the portable version, delete its folder.

Models and tools stay behind in case you install the app again. To remove them too, delete this folder:

- **Mac:** `~/Library/Application Support/Malevolent Mucs`
- **Windows:** `%LOCALAPPDATA%\Malevolent Mucs`

Working files are in a folder named `.mm` in your home folder, which you can delete when the app is closed. Your exports are not touched.

## Licence and rights

Malevolent Mucs is free, open source software under the [GNU Affero General Public License, version 3](LICENSE). It comes without any warranty. The **About** screen shows the licences of everything inside the app, and [NOTICES.md](Packaging/NOTICES.md) has the details.

The models are separate downloads with their own terms:

- **Stem Fission** is free to use under the MIT licence.
- **Demucs** code is free under the MIT licence, but its author says the terms for the trained models are unclear. The Extended model is probably for non-commercial use only. Check this before any commercial use. The app shows the same warning before each download.

You are responsible for having the rights to the recordings you split and to what you do with the results.

Malevolent Mucs builds on [Demucs](https://github.com/adefossez/demucs) and [Stem Fission](https://github.com/facebookresearch/stem-fission) by Meta, [demucs.cpp](https://github.com/sevagh/demucs.cpp), [JUCE](https://juce.com) and [FFmpeg](https://ffmpeg.org).

## For developers

Build instructions are in [docs/macos.md](docs/macos.md) and [docs/windows.md](docs/windows.md), and releases are described in [docs/releasing.md](docs/releasing.md).
