# Accessible Office

Four small office programs for screen reader users. Each is a program of its own, with its own window, Start menu entry and files:
- **Doc** (`AccessibleDoc.exe`): Word documents (.docx, .doc), made for very large books of 1000 to 2000 pages.
- **Sheet** (`AccessibleSheet.exe`): Excel workbooks (.xlsx, .xls, .csv), with more than 200 formulas to choose from a list.
- **Slide** (`AccessibleSlide.exe`): PowerPoint presentations (.pptx, .ppt), made, read, checked and shown with the keyboard.
- **PDF** (`AccessiblePDF.exe`): files read as text, page after page. The three editors save as PDF too.

A file of another kind opens in the program that is made for it, not in the window that is open.

## Quick in every program
- Alt+Q finds a command by what it does, in English or Kannada. Ctrl+O opens a file, Ctrl+Shift+O the recent ones.
- The Applications key, Shift+F10 or a right click opens a menu of what can be done at that place: a word, selected text, a link, a note, a
  cell, whole rows, a slide, an object, a line of a list. Each item says its shortcut.
- F11 reads the whole document, sheet or presentation as one text; Enter goes to the place. Alt+F7 checks the spelling.
- Files with a password open, and can be locked with one.
- Old files (.doc, .xls, .ppt) are read as they are and saved in the new kind. What cannot come along (macros, animations, the inside of
  embedded objects) is said in a message; the old file stays unchanged.

## Doc
One page at a time is in the editor, so even the biggest book opens at once and every key answers
immediately. Footnotes, endnotes and charts stay real Word objects, and the parts you do not change are
saved exactly as they were.

Made for NVDA and for books in Indian languages (Kannada, Sanskrit, Hindi and others).

## What it does
- Opens and saves .docx; also opens .doc, .rtf and .txt.
- Header and footer texts, tracked changes (list, accept, reject), letters from an Excel list, a check of the document.
- Page by page: Ctrl+Page Down / Ctrl+Page Up, or the arrows at the end of a page. Ctrl+Home / Ctrl+End: the whole document. A page turn says only
  "Page 2"; the title has "Page 2 of 10". When a page gets full while writing, the text goes on to the next page by itself.
- Prints (Ctrl+P). Comments (Shift+F2) and pictures with a description (Ctrl+Shift+P).
- Footnotes, endnotes and charts: insert (Ctrl+Shift+F / E / C), read (F8), edit (Shift+F8), list (Ctrl+F8).
- Tables read by the app itself: Ctrl+Alt+arrows move from cell to cell and read only that cell.
- Rows and columns of tables: put in, delete (Table menu).
- Merge table cells across or down, and split them again (Ctrl+Shift+J); a merged cell is spoken as
  "Row 1, columns 1 to 2".
- Whole letters in Indian scripts: Left and Right move over ಕಾ, ರ್ಯ, क्ष as one letter, and Backspace says
  the sign it removed.
- Ctrl+A asks: this page only, or all pages. Copy, delete, formats and sort then act on what was chosen.
- NVDA reads headings, links, list points, bold, italic, font, color and the like in Doc, Slide and PDF as its own Document Formatting
  settings say, as in Word. For other screen readers the program says headings, links, bold and italic itself. Says what a format key did
  ("Selected text is bold", "Font size 14").
- A table of contents that leads to its headings and can be renewed. Selecting, undo and redo go over all pages.
- Sort paragraphs in alphabetical order for dictionaries and word lists (F9), in the order of the script's
  alphabet.
- Jump by headings, notes, charts, tables and pictures; elements list (F7); find and replace in all pages.
- No shortcut uses Ctrl+Alt (NVDA's keys), except the table arrows.
- F1 lists every shortcut. The full guide (in Kannada) is [Instruction.txt](Instruction.txt).

## Sheet
F1 lists its keys.
- Says the heading of a column or row when you come to it. A row as a form (Ctrl+Shift+F) to read or fill a list quickly.
- Totals for each group, repeated rows, one column into several, and a check for errors.
- The arrows read the cell and then its name: "₹ 625.00  D2, formula". Comments, links, lists and merged cells are told.
- Shift+F3 chooses a formula: find it by its name or by what it does, in English or Kannada, and fill it in box by box.
- Sort rows (F9) in the order of the script's alphabet, and show only some rows (Ctrl+Shift+L).
- While a formula is written, the arrow keys choose its cells and say what is in them.
- Sheets, rows and columns (also hidden ones), copy, fill down, right or in order, number formats, colors and borders, links, lists of allowed
  values, find and replace, undo.
- Comments (Shift+F2), charts from cells (Ctrl+Shift+C) and read as text (Alt+Shift+C), printing (Ctrl+P), .csv files.
- Pictures, pivot tables, macros and everything else it does not show stay in the file.

## Slide
F1 lists its keys.
- Three parts: the slides, the objects of the slide in reading order, and the text of the object. F6, Enter and Escape
  go between them. Each is an ordinary list or text box, so the screen reader reads it by itself.
- Type a presentation without leaving the keys: Ctrl+M a new slide, Ctrl+Enter the next box or slide, Tab a lower level.
  Slides From Text makes many slides at once.
- Pictures with a description, tables, charts, shapes, text boxes, links, speaker notes, layouts, colors, transitions, slide numbers and footers.
- Check Slides (F7) tells what a sighted person would notice: text that does not fit, small letters, weak colors.
- Slide show (F5) that reads each slide, line by line if you like, with your notes. Points can appear one after another (Ctrl+Shift+A).
- Record what you say to each slide (Ctrl+F5) and make a video of it (Ctrl+Shift+F5). The title and the notes are read to you sentence by
  sentence; Space records, Space ends, and the next one is read. The screen reader is silent while you record. A sentence can be heard again and
  recorded again, and what you recorded stays when the program is closed. With a braille display the whole slide can be read in one go, and Backspace
  takes back a mistake while you go on. A voice of the computer can read what you do not want to say yourself.
  The video is an .mp4 file for any player, phone or website.
- Comments (Shift+F2), the data of charts (Ctrl+Shift+F8), printing of slides, notes, handouts or the text alone (Ctrl+P).
- Other animations, SmartArt, videos, macros and everything else it does not change stay in the file.

## Steady through Windows updates
- The parts most likely to change with Windows have a stand-in inside the program: the page editor, the letters of Indian
  scripts, the alphabetical order. The page editor of Windows, which shows fonts and bold on the screen, can be chosen in Preferences; it is tried at the start.
- Unsaved work is copied every minute and when Windows restarts, and is offered at the next start.
- Help > Check Accessible Office on This Computer tells what works.
- The same self-test runs on several versions of Windows, also once a week.

## PDF
F1 lists its keys.
- The whole file is one text, so the screen reader reads on from page to page. Lines are joined to paragraphs, columns are
  read one after the other, and headers and footers are left out until you ask for them.
- H, 1 to 6, K, T, G and F go to the next heading, link, table, picture and form field; Shift goes back. Ctrl+Page Down the next page.
- Bookmarks, headings, links and tables in one list (F7); find; the cells of a table with Ctrl+Alt+arrows.
- Files with a password open too. The text can be saved as a Word document or text file, or edited in Doc.
- File > Save As PDF in Doc, Sheet and Slide makes a PDF with its fonts, headings, lists, tables,
  picture descriptions, notes, links and bookmarks, so that screen readers read it well. Indian scripts included.
- Pages that are only a picture (scans) need a program with OCR. Forms can be read, not filled in.

## Install
Download `AccessibleOffice-Setup-<version>.exe` from the [releases](../../releases) and run it.
Windows 10 or 11, 64-bit.

## Build from the source
- Install [MSYS2](https://www.msys2.org) and its GCC: `pacman -S mingw-w64-x86_64-gcc`.
- `build.cmd` builds the four programs in `build`. They have the same code and other resources (`src/apps.cpp`).
- `test.cmd` builds and runs the self-test; the results are in `test_output.txt`.
- `installer.cmd` builds the installer with [NSIS](https://nsis.sourceforge.io).
- `sign.cmd` signs the build with your own certificate (optional, see [docs/SIGNING.md](docs/SIGNING.md)).

## A new release
The version is in `src/resource.h` (`APP_VERSION_STR`, `APP_VERSION_W`, `APP_VERSION_NUM`) and in
`installer.nsi` / `installer.cmd`. Change all of them, add a section to [CHANGELOG.md](CHANGELOG.md), push,
then publish a release with the tag `v<version>` (for example `v3.1.0`). GitHub builds the installer and
attaches it to the release, with that version's changelog section as the release notes.

## Code signing policy
Free code signing provided by [SignPath.io](https://signpath.io), certificate by
[SignPath Foundation](https://signpath.org) (once the project is accepted, see [docs/SIGNING.md](docs/SIGNING.md)).
Committers and reviewers: members of the [Computer-access](https://github.com/Computer-access) organization.
Approvers: owners of the organization.

## Microsoft Store
`python store/make_msix.py` makes the package for the Microsoft Store from the four programs; GitHub does it too (`.github/workflows/store.yml`),
installs it on Windows and uses it. The steps in Partner Center are in [docs/STORE.md](docs/STORE.md) (Kannada).

## Privacy
The full text is in [PRIVACY.md](PRIVACY.md). Accessible Office sends nothing over the network. It keeps its settings and the last read page of each document in
`%APPDATA%\Accessible Office` (`settings.ini` of Doc, `sheet.ini`, `slide.ini`, `pdf.ini`) on your computer, and copies of unsaved work in `%APPDATA%\Accessible Office\Recovery` until you save.

## Licence
GNU General Public License 3.0, see [LICENSE](LICENSE).
`lib/nvdaControllerClient64.dll` is NVDA's controller client from [NV Access](https://www.nvaccess.org),
under the GNU Lesser General Public License 2.1.
