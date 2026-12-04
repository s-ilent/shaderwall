# ShaderWall 0.7.0 RC1 — screensaver candidate

Adds native `ShaderWall.scr` with independent configuration, full-screen multi-monitor rendering and Windows preview. See [SCREENSAVER.md](SCREENSAVER.md) for installation, settings and validation. The existing wallpaper architecture is unchanged apart from extracting the shared renderer into `renderer.h`. Windows-specific validation remains pending.

---

# ShaderWall 0.6.1-rc1 — Windows release preparation

Small native C++17 / D3D11 / DirectComposition shader wallpaper renderer.
This cumulative source candidate is based on the distributed 0.6 archive, which Codex reported
passed Windows hardware validation without source changes. The 0.6.1 changes are not yet Windows-validated. It intentionally does not add new rendering features or modify desktop scheduling.

- [Quick start](QUICKSTART.md): portable Windows use, HDR, startup and removal.
- [Compatibility](COMPATIBILITY.md): shader formats, platform status and local corpus tooling.
- [Release gates](RELEASE-GATES.md): isolated build/validation and supervised checks.
- [0.6 documentation](README-0.6.md): multi-monitor settings, tray, recovery and current restrictions.
- [Changelog](CHANGELOG.md).

Build with `build.cmd` in an x64 Visual Studio Native Tools prompt. This version also requires the
Windows SDK resource compiler (rc.exe, normally already on PATH in that prompt).
`ShaderWall.exe --version` identifies the candidate; Windows file properties include version metadata.
`validate_release.cmd ..\ShaderWall-release-validation-001` runs the noninteractive Windows gate.
See release gates for tools, output and limitations. No automatic startup changes or desktop capture.

The normal runtime is native, requires no Python or shader compiler installation for HLSL/prepared
DXBC/SWP. The optional import tools require external compilers. No tools or third-party shader
assets are downloaded, bundled or redistributed by this release-preparation change.

Public release is blocked by pending validation, rights/license decisions, and owner approval.
