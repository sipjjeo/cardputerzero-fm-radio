# Application Store Publish Record

Keep this file in the application project root. Update it when package
metadata, listing copy, assets, privacy choices, or submission status changes.

Portal: <https://dev.cardputer.cc/#/upload>

## Package

- Debian package path: `dist/fmradio_2.0.0-m5stack1_arm64.deb`
- Package: `fmradio`
- Version: `2.0.0`
- Architecture: `arm64`
- Maintainer: Michael He <sipjjeo@users.noreply.github.com>
- APPLaunch desktop path: `/usr/share/APPLaunch/applications/fmradio.desktop`
- Executable path: `/usr/share/APPLaunch/bin/run-fmradio` → `bin/fmradio`

## Source and Ownership

- Public source repository: https://github.com/sipjjeo/cardputerzero-fm-radio
- Expected GitHub uploader/owner: `sipjjeo`
- Hide uploader email: `true`

## Listing

- Application name: FM Radio / FM 收音机
- One-line summary (maximum 80 characters): TEA5767 FM 收音机：无闪烁界面、硬件搜台、SNC/HCC/软静音跟随降噪
- Description: see `app-builder.json` → `store.description`
- Categories: Audio

## Assets

- 256 x 256 source icon: `share/images/fmradio.png`
- Icon packaged in `.deb`: `share/images/fmradio.png`
- Screenshot 1 (320 x 170): `store/screenshots/01-main.png`
- Screenshot 2 (320 x 170): `store/screenshots/02-scan.png`
- Screenshot 3 (320 x 170): `store/screenshots/03-entry.png`
- Screenshot 4 (320 x 170): `store/screenshots/04-sound.png`

## Preflight

- [ ] v2.0.0 `.deb` built by CI and `prepublish_check.py` run on it (pending)
- [x] `.deb` exists and can be parsed (v1.0.2 checked).
- [x] Control fields contain Package, Version, Architecture, and Maintainer (v1.0.2 checked).
- [x] Architecture is appropriate for the package (`arm64` for native binaries).
- [x] APPLaunch `.desktop`, executable, and PNG icon exist inside the package.
- [ ] Package name ownership and update version are valid.
- [x] Listing copy and categories have been reviewed (v2.0.0 copy written).
- [x] Four clean 320 x 170 screenshots exist (v2.0.0: real host renders).
- [x] No credentials, tokens, or private server details are embedded.
- [ ] The user explicitly approved external submission.

> v1.0.2 prepublish `prepublish_check.py` passed against the CI-built arm64 deb
> (Actions run `49812273686`, artifact `17007102948`). Installed on CardputerZero
> 192.168.2.52 and verified on device: with Grove 5V/mux switches reset to 0 the app
> enables both on start, finds the TEA5767 on I2C1, shows 97.50 MHz / 33 % signal and
> a full-band scan lists 22 stations.

## GitHub Release

- v2.0.0: tag / Release / assets — TODO (pending CI build and on-device verification)
- v1.0.2: https://github.com/sipjjeo/cardputerzero-fm-radio/releases/tag/v1.0.2
  - Tag commit `d95c91d50d232d3b2b4cc86f4fbb29f4cfee68da` (code fix `6886dfa5e9eb19b0b8a9b9a32db161db601e017f`)
  - Assets: `fmradio_1.0.2-m5stack1_arm64.deb` (sha256 `f7f9f21d13e29bbe7b01121de3a2236f1e38dd5a61677b8cd67efd8c490922b8`), `cardputerzero-fm-radio-1.0.2-src.tar.gz`, `SHA256SUMS`
  - CI build: Actions run `49812273686` (arm64 + amd64 green)
  - Installed on device `192.168.2.52` (daxiong) — `fmradio 1.0.2 arm64`
- v1.0.0: https://github.com/sipjjeo/cardputerzero-fm-radio/releases/tag/v1.0.0
  - Tag commit `bb78ddcc44c3442c1466c1a63eaa8bb971c1c5c4`
  - Assets: `fmradio_1.0.0-m5stack1_arm64.deb`, `cardputerzero-fm-radio-1.0.0-src.tar.gz`, `SHA256SUMS`
  - CI build: Actions run `49771149036` (arm64 ELF verified)

## Submission Result

- Status: `not submitted` (Application Store portal / `czdev` pending)
- Submitted at: TODO
- Portal message: TODO
- Actions URL: TODO
- Tracking or pull-request URL: TODO
