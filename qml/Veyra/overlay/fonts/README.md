# GameSub HUD fonts

- `SourceHanSansSC-Regular.otf` and `SourceHanSansSC-Medium.otf`: unmodified
  Simplified Chinese Regular (400) and Medium (500) from the
  `OTF/SimplifiedChinese/` directory of [Adobe Source Han Sans 2.005R](https://github.com/adobe-fonts/source-han-sans/releases/tag/2.005R).
  See `OFL-SourceHanSans.txt`.
- `RobotoCondensed-Regular.ttf`, `RobotoCondensed-Italic.ttf` and
  `RobotoCondensed-Medium.ttf`: unmodified hinted static Regular (400),
  Regular Italic (400) and Medium (500) from the `Roboto_v3.008/hinted/static/`
  directory of [Roboto v3.008](https://github.com/googlefonts/roboto-3-classic/releases/tag/v3.008).
  See `OFL-RobotoCondensed.txt`
  (from the [Google Fonts distribution](https://github.com/google/fonts/blob/69d0549e8fc7ad72e1531734c81237be401ec4fd/ofl/robotocondensed/OFL.txt)).

- `SpoqaHanSansNeo-Regular.ttf`, `SpoqaHanSansNeo-Medium.ttf` and
  `SpoqaHanSansNeo-Bold.ttf`: the original font files in the Korean v1.1 HUD
  patch. See the bundled `OFL-SpoqaHanSansNeo.txt`.

- `SUIT-Regular.ttf`, `SUIT-Medium.ttf` and `SUIT-Bold.ttf`: SUIT 2.0.5
  from the Korean HUD redesign (PR #4), used for Korean HUD and subtitle text.
  See `OFL-SUIT.txt`.

- `SourceHanSans-VF.ttf.ttc`: unmodified TrueType variable collection from
  [Adobe Source Han Sans 2.005R](https://github.com/adobe-fonts/source-han-sans/blob/2.005R/Variable/OTC/SourceHanSans-VF.ttf.ttc).
  The police status card requests the SC, TC, Hong Kong, or Japanese face by
  interface locale and sets the weight axis. See `OFL-SourceHanSans.txt`.
- `NotoSans-VF.ttf`: unmodified variable font from
  [Google Fonts](https://github.com/google/fonts/tree/2984c575fdce412ee02b2baaba67672b9a9434d8/ofl/notosans).
  It supplies the Latin, Greek and Cyrillic police status text. See `OFL-NotoSans.txt`.

These fonts use the SIL Open Font License 1.1. Keep the license files with the
fonts in the independent `GameSub/ui` package. The player does not install them
as system fonts.

- `NotoSansArabic.ttf`: unchanged Noto Sans Arabic variable font from
  [google/fonts at 8b0a1d0](https://github.com/google/fonts/tree/8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5/ofl/notosansarabic).
  See `OFL-NotoSansArabic.txt`. Used for Arabic and Persian mixed-script text;
  Qt still supplies fallback glyphs for other scripts.

### Mission lyrics

The local cinematic layouts use Noto Serif CJK SC Medium and Noto Sans CJK
SC Bold (Noto CJK), EB Garamond Roman and Italic, and Barlow Condensed
SemiBold. The unchanged font files and their SIL Open Font License notices
come from the existing 17-song subtitle design set. See
`OFL-NotoSerifCJK.txt`, `OFL-NotoSansCJK.txt`, `OFL-Garamond.txt`
and `OFL-BarlowCondensed.txt`.
