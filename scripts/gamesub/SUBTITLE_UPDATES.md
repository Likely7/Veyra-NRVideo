# Install or update a LocalizationPlus subtitle pack

For the host and release contracts, see [data update API v1](DATA_UPDATES.md).

In **Settings → Game Subtitle Enhancement**, choose a subtitle language.
**Check subtitle updates** checks translation updates for that language and
fingerprint library updates for the portable installation. **Automatic** uses
the same resolved language as the subtitle worker. Click **Download and install**
in the subtitle row to update translations; recognition pauses during the
SQLite update and resumes afterwards.

**Check subtitle component updates** checks the shared plugin. To install matching
fingerprint deltas, use **Queue fingerprint updates** in the fingerprint row and
restart from the portable launcher. When subtitles require a newer library,
install that library first and check the selected language again.
See [recognition library updates](RECOGNITION_UPDATES.md)
for fingerprint additions and replacements. The first install uses one full SQLite
file per matching resource. Later translation corrections can use small
patches; if a patch fails, the updater tries that resource’s full baseline.

The existing `GameSub/languages/` directory still accepts manual ZIP
installations. For command-line installs, close Veyra and any standalone
subtitle worker before updating.

Example PowerShell commands, using the GameSub directory that actually owns
your active `resources.json` and `languages` directory. In a versioned portable
installation, the runtime and recognition manifest may live in different
GameSub roots.

```powershell
$gameSub = 'D:\Veyra\GameSub'
& "$gameSub\runtime\python.exe" -m gamesub `
  --resources "$gameSub\resources.json" --language zh-Hans update-subtitles `
  --install-root "$gameSub" --resource police_unified
```

Omit `--resource` to check all matching resources in that language. The
default index is the latest stable release of
[GTAVI-LocalizationPlus-Translations](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases).
Use `--index path\to\index.json` for a verified local staging release or an
explicitly trusted HTTPS index. Use `--tier community` for a community installation
if that stream is available; a tier switch requires an explicit reinstall.
The updater installs into the named `--install-root`. Target the same root that
Veyra uses for that locale, especially when a portable user directory overrides
the player directory.

After the one-time baseline upgrade, the updater uses the local SQLite version
and downloads a verified chain only if it is smaller than the current resource
baseline. The recognition library is read only for its binding. The updater
does not run automatically on launch. Local files from verified downloads can
also be tested with no network. Recovery keeps the existing SQLite until the
replacement is complete, and corrupt or incompatible assets never change its
revision.

Subtitle language is independent of display mode and Veyra UI language.
Automatic follows the selected UI locale; Chinese UI retains its CHS/CHT
defaults. An explicitly selected subtitle language falls back to a permitted
variant for a missing resource, then original text. Missing individual
translations fall back directly to original text. A bad optional subtitle
resource is reported independently of the recognition channel.

On the `i18UI` branch, the in-player HUD and recording labels still use the
player's interface language. The selected subtitle pack controls the subtitle
text and script layout. The standalone HUD can use the subtitle locale for
labels when the host does not supply an interface locale.
