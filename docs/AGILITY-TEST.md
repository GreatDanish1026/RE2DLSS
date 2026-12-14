# RE2DLSS 2.0.4-test1: newer Direct3D 12 runtime (for FSR 4 on Windows 10)

A test build. Everything else is RE2DLSS 2.0.3.

Resident Evil 2 asks for an old Direct3D 12 runtime (Agility SDK 1.4, its `D3D12` folder). Windows 11
uses its own newer runtime anyway; Windows 10 may not, and AMD's FSR 4 can crash with an old one.
This build can make the game use a newer runtime instead.

## Setup

1. Install this build as usual (uninstall 2.0.3 first in Fluffy Mod Manager).
2. Get `D3D12Core.dll` from Microsoft's DirectX Agility SDK, version **1.615 or newer**: download the
   NuGet package `Microsoft.Direct3D.D3D12` from https://www.nuget.org/packages/Microsoft.Direct3D.D3D12
   (a .nupkg is a zip), and take `build\native\bin\x64\D3D12Core.dll`.
3. Make a folder `RE2DLSS_D3D12` next to `re2.exe` and put `D3D12Core.dll` in it.
4. Start the game, open REFramework's menu (Insert), RE2DLSS, Advanced tab, tick **Newer Direct3D 12
   runtime (experimental, restart)**, and restart the game. (Or add `AgilitySdkUpgrade=1` under
   `[RE2DLSS]` in `RE2DLSS.ini` next to `re2.exe`.)
5. Choose FSR as the upscaler.

## What to send back

`RE2DLSS.log` from next to `re2.exe`, and if the game crashed, `RE2DLSS-crash.dmp`. The log says:

- `Direct3D 12 runtime in use: ...RE2DLSS_D3D12\D3D12Core.dll (...): upgrade worked` (or why not), and
- `FSR runtime loaded, upscalers offered: ...`: FSR 4 shows as `4.x` first when the driver offers it.

Untick the setting (or delete the folder) to go back to the game's own runtime.

## Notes

- Windows only allows this switch with Developer Mode on. When it's off, RE2DLSS makes Windows think
  it's on for that one call only (as OptiScaler's `FsrAgilitySDKUpgrade` does), then puts it back.
- Tested on Windows 11 with an NVIDIA RTX card (with ReShade and RenoDX installed): DLSS and FSR at
  every render resolution on runtime 1.619. Not tested: Windows 10, AMD cards, FSR 4.
- FSR 4 comes from AMD's driver. Polaris cards (RX 400/500) and the RX 5700 series don't have it.
