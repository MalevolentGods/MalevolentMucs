# Releases

Pushing a version tag such as `v0.2.0` makes a release, in the same way as Star Smuggler.
`.github/workflows/release.yml` does this on GitHub:

1. Builds and tests the app on a Mac and on Windows, and makes the packages
   (`build_support/release.py`). If anything fails, nothing is published.
2. Publishes a GitHub Release with the three files below.
3. Makes the signed packages for MG Launcher from them and adds them to the release.
4. Tells `mg-catalog`, so that the launcher offers the version.

| File | For |
|------|-----|
| `MalevolentMucs-<tag>-Windows-x64-Setup.exe` | Windows installer: for everyone in Program Files (the default, asks for an administrator), or only for the current user |
| `MalevolentMucs-<tag>-Windows-x64-Portable.zip` | Windows without installing, and the source of the launcher package |
| `MalevolentMucs-<tag>-macOS-arm64.dmg` | Macs with Apple silicon, and the source of the launcher package |
| `mg-malevolent-mucs-<tag>-*.zip`, `mg-release.json` | MG Launcher |

A tag with a suffix, such as `v0.2.0-beta.1`, makes a prerelease. A pull request only
builds and tests. Nothing is signed by Apple or with a Windows certificate, so both
systems warn before the first start.

Uninstalling on Windows keeps the downloaded models in `%LOCALAPPDATA%\Malevolent Mucs`.

## Make a release

On a clean, up-to-date `main`, with Commitizen 4:

    cz bump --increment PATCH
    git push origin HEAD:main
    git push origin "refs/tags/v$(cz version --project)"

Commitizen changes the version in `.cz.toml` and `CMakeLists.txt`, writes the changelog,
commits and tags. The workflow refuses a tag that does not match both. To release the
version that is there already, tag it by hand: `git tag v0.1.0`.

Never replace the files of a published release. Publish a fix under a new tag.

## Make the packages by hand

    python3 build_support/release.py v0.1.0

works on a Mac with Xcode, and on Windows with Python 3.12 or newer, Git and Visual Studio
2022. The packages go to `build/releases`. `release.py test` only builds and tests. Missing
dependencies are downloaded to `cmake/deps` as pinned in `lock.json`, and FFmpeg is built
from source; on Windows that needs MSYS2 in `C:\msys64`, unless `cmake/deps/ffmpeg` is
there already (docs/windows.md). Inno Setup is downloaded to a temporary folder.

The script runs each finished package with `--self-test`, which opens no window. It checks
the files, the FFmpeg libraries and the worker, not the screens or the sound.

## Once, before the first release

- [x] Settle the rights to the Demucs models for a free release (Packaging/NOTICES.md).
- [x] Put the code in a public GitHub repository. The launcher downloads from it, and the
      AGPL asks for the source; the About screen links to it.
- [ ] Make a signing key: `openssl genpkey -algorithm ed25519 -out mucs.pem`, and its public
      half: `openssl pkey -in mucs.pem -pubout -out malevolent-mucs.pub` (OpenSSL 3 or newer).
      Save the contents of `mucs.pem` as the repository secret `MG_PREVIEW_SIGNING_KEY`, keep a safe
      copy, and never commit it.
- [ ] In `mg-catalog`, add `malevolent-mucs.pub` and this entry in `games.json`:

          "malevolent-mucs": {"repo":"MalevolentGods/MalevolentMucs","number":1520261306,"name":"Malevolent Mucs","exe":"Malevolent Mucs.exe","genre":"Audio tool","description":"Split songs into vocals, drums, bass and more, on your own computer."}

- [ ] When that is merged, put its full commit SHA in all four `MalevolentGods/mg-catalog` lines of
      `release.yml` and `notify-catalog.yml`. Each part reads the list of games at its own revision.
- [ ] Create the environment `catalog-notify`, only for the branch `main`, with the variable
      `MG_CATALOG_CLIENT_ID` and the secret `MG_CATALOG_PRIVATE_KEY`, as described in
      `mg-catalog`'s README under "Configure the notifier".
