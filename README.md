# AccessWord

A Word (.docx) editor for screen reader users, made for very large books of 1000 to 2000 pages.
One page at a time is in the editor, so even the biggest book opens at once and every key answers
immediately. Footnotes, endnotes and charts stay real Word objects, and the parts you do not change are
saved exactly as they were.

Made for NVDA and for books in Indian languages (Kannada, Sanskrit, Hindi and others).

## What it does
- Opens and saves .docx; also opens .rtf and .txt.
- Excel workbooks (.xlsx, .xlsm) in a window of their own (Ctrl+Shift+O): cells, formulas, sheets, formats, find and
  replace. Charts and everything else it does not show stay in the file.
- Page by page: Ctrl+Page Down / Ctrl+Page Up, or the arrows at the end of a page. A page turn says only
  "Page 2"; the title has "Page 2 of 10".
- Footnotes, endnotes and charts: insert (Ctrl+Shift+F / E / C), read (F8), edit (Shift+F8), list (Ctrl+F8).
- Tables read by the app itself: Ctrl+Alt+arrows move from cell to cell and read only that cell.
- Whole letters in Indian scripts: Left and Right move over ಕಾ, ರ್ಯ, क्ष as one letter, and Backspace says
  the sign it removed.
- Ctrl+A asks: this page only, or all pages. Copy, delete, formats and sort then act on what was chosen.
- Says what a format key did ("Selected text is bold", "Font size 14") and the level of a heading on the arrows.
- Sort paragraphs in alphabetical order for dictionaries and word lists (F9), in the order of the script's
  alphabet.
- Jump by headings, notes, charts, tables and pictures; elements list (F7); find and replace in all pages.
- No shortcut uses Ctrl+Alt (NVDA's keys), except the table arrows.
- F1 lists every shortcut. The full guide (in Kannada) is [Instruction.txt](Instruction.txt).

## Install
Download `AccessWord-Setup-<version>.exe` from the [releases](../../releases) and run it.
Windows 10 or 11, 64-bit.

## Build from the source
- Install [MSYS2](https://www.msys2.org) and its GCC: `pacman -S mingw-w64-x86_64-gcc`.
- `build.cmd` builds `build\AccessWord.exe`.
- `test.cmd` builds and runs the self-test; the results are in `test_output.txt`.
- `installer.cmd` builds the installer with [NSIS](https://nsis.sourceforge.io).
- `sign.cmd` signs the build with your own certificate (optional, see [docs/SIGNING.md](docs/SIGNING.md)).

## A new release
The version is in `src/resource.h` (`APP_VERSION_STR`, `APP_VERSION_W`, `APP_VERSION_NUM`) and in
`installer.nsi` / `installer.cmd`. Change all of them, add a section to [CHANGELOG.md](CHANGELOG.md), push,
then publish a release with the tag `v<version>` (for example `v2.5.0`). GitHub builds the installer and
attaches it to the release, with that version's changelog section as the release notes.

## Code signing policy
Free code signing provided by [SignPath.io](https://signpath.io), certificate by
[SignPath Foundation](https://signpath.org) (once the project is accepted, see [docs/SIGNING.md](docs/SIGNING.md)).
Committers and reviewers: members of the [Computer-access](https://github.com/Computer-access) organization.
Approvers: owners of the organization.

## Privacy
AccessWord sends nothing over the network. It keeps its settings and the last read page of each document in
`%APPDATA%\AccessWord\settings.ini` on your computer.

## Licence
GNU General Public License 3.0, see [LICENSE](LICENSE).
`lib/nvdaControllerClient64.dll` is NVDA's controller client from [NV Access](https://www.nvaccess.org),
under the GNU Lesser General Public License 2.1.
