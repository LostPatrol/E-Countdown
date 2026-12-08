<!-- Describe the mod, installation, and how to build the Pak. -->
# E-Countdown

E-Countdown adds a live remaining-time estimate beneath Deep Rock Galactic’s hold-action progress bar. The centered label uses the bar’s fill color and scale and displays seconds as `12.3s`.

The Windows Pak runs on the local client. It follows the dedicated hold bar and both stock interaction prompts. It uses the current interaction’s speed and cooperative state when available and estimates from the game’s progress for other actions.

## Install

Import the ZIP with a DRG Pak loader that supports Blueprint `InitCave` and `InitSpacerig` actors, such as MINT. Each player who wants the label installs their own copy. The [v1.0.0 release](https://github.com/LostPatrol/E-Countdown/releases/tag/v1.0.0) supports the dedicated hold bar. Build this checkout for support for both interaction prompts.

## Build

Run `scripts/Build-Pak.ps1` with Unreal Engine 4.27.2, the Visual Studio C++ build tools and PowerShell 7.4. Supply `-BuildRoot` to use a different scratch directory. The commandlet authors and checks the three Blueprint assets, then builds the installable ZIP in `dist/`.

Source is MIT licensed. Deep Rock Galactic and its game assets belong to their respective owners.
