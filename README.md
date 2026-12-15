# Civil War Generals 2 for Mac

Play the 1997 strategy game natively on macOS, against the computer or with a
friend taking turns on the same Mac. This port includes 213 scenarios, 17
campaigns, the original artwork, music and sound effects. No CD, Windows
installation or Wine required.

## Install and play

You’ll need [Homebrew](https://brew.sh/) and Apple’s Command Line Tools.
If you don’t have the tools yet, run `xcode-select --install` in Terminal
and finish the installer first.

1. Install the prerequisites in Terminal. Git LFS downloads about 1.1 GB of
   HD movies when you clone the game. For a smaller download, install just
   `cmake ninja sdl2` and skip the `git lfs install` step.

   ```sh
   brew install cmake ninja sdl2 git-lfs
   git lfs install
   ```

2. On the [game’s GitHub page](https://github.com/aaymeloglu/cwg2), choose
   **Code → HTTPS** and copy the address. In Terminal, type `git clone`,
   add a space, paste the address and press Return. If you already have Git LFS
   and want to skip movies, use `GIT_LFS_SKIP_SMUDGE=1 git clone` instead.

3. Open the game folder and launch.

   ```sh
   cd cwg2
   ./run.sh
   ```

The first launch needs an internet connection to download and build a few
libraries. Keep the game folder together. To play again, run `./run.sh`
from that folder.

## Start a game

Click or press Space to skip the intro, then do the same to skip the credits.

- **Battles** plays a single battle against the computer. Click your side’s
  flag, select a battle and click **Start**. Press Return after the briefing.
- **Campaigns** links battles together. Your army carries over between battles.
- **Multi Player** lets two people take turns on the same Mac.

During a battle, press **⌘T** to end your turn. Choose **File → Save Game**
to save, then **Load Saved Game** on the main menu to resume.

## Saves and settings

In Finder, press **⇧⌘G** and paste `~/Library/Application Support/CWG2/`.
The `SAVEGAME` folder contains your saves and `prefs.ini` stores your settings.

To give Options and message dialogs a parchment background and gold controls,
quit the game and set `parchmentDialogs=1` in `prefs.ini`. Add the line if it’s
missing. Set it to `0` to restore the classic Windows 95 look.

## Troubleshooting

- **Movies don’t play.** From the game folder, run `brew install git-lfs`,
  `git lfs install` and `git lfs pull`, then launch again.
- **An older installation reports missing game data.** Run `unset CWG2_DATA`
  in Terminal and launch with `./run.sh` to use the included files.
