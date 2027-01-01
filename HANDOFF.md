# Accessible Office 3.7.0 – handoff

Accessible Office is the name of the program; its four programs are Doc (documents), Sheet (workbooks), Slide (presentations) and PDF (a reader).
Up to 3.0.0 `AccessWord.exe`, the install folder, registry keys, settings folder, window classes and ProductName had the first name, AccessWord.
Since 3.1.0 only these keep it: the GitHub repository (its address is in PRIVACY.md and store/STORE_LISTING.md), and what takes an old version over:
`OLD_NAME` in installer.nsi (old files, keys and shortcuts; `Applications\AccessWord.exe` leads to Doc, for somebody who chose that file
in Windows) and `TakeOverFolder` in apps.cpp (`%APPDATA%\AccessWord` is renamed at the first start; in a Store package it is copied).
Do not use "Access" as a name in the program: it is a trademark of Microsoft. (`AccessOffice.*` in the registry are internal ids of file kinds.)
In messages the program calls itself Accessible Office where a bare "Sheet" or "Slide" could be taken for a sheet or a slide.

Screen-reader friendly Word editor for very large books (1000–2000 pages). Pure Win32 C++17, built with
MinGW-w64 GCC (MSYS2, `C:\msys64\mingw64\bin`); no external libraries. Version 1.0.0 was a plain RTF editor
(fully replaced).

## Four programs (3.1.0)
- `AccessibleDoc.exe` (Doc), `AccessibleSheet.exe`, `AccessibleSlide.exe` and `AccessiblePDF.exe` are linked from the same objects. Only their
  resources differ (`APP_KIND` in `app.rc`): name, icon and `IDR_APPKIND`, which `ThisApp()` (`apps.cpp`) reads. A change is built into all four.
- `OpenPath` begins with `OpenElsewhere`: a file of another kind is given to its own program (`StartApp`), started from the same folder, or by
  Windows when they are parts of a Store package. Text for Doc from PDF goes as a temporary .docx with `--new-from`.
- In Sheet, Slide and PDF the Word window exists but is never shown; closing the visible window ends the program (`WindowClosed`).
- Settings: Doc `settings.ini`, the others `sheet.ini`, `slide.ini`, `pdf.ini`, at the first start copied from `settings.ini`. Each program offers
  only the unsaved work of its own kind (`Ours` in `guard.cpp`).
- In the self-test the program behaves as all four in one, except in `TestApart`.
- The installer keeps the type names `AccessOffice.xlsx` ... of 3.0.0, so choices made in Windows go on working.

## Reading (3.1.0)
- NVDA must follow the user's own Document Formatting settings, so it has to know how the text looks: `textacc.*` is a UI Automation text
  provider (letters, words, lines, format runs, heading styles, link elements ...) for the text boxes of Doc, Slide and PDF. Each has a small
  `TextSource` (`DocText` in main.cpp, `SlideWords`, `PdfText`). NVDA uses UI Automation only for window classes it does not know as edit
  boxes, so `TextClass` registers a copy of the Rich Edit or edit class under the name `AccessibleOfficeText`, only while NVDA runs; a box
  made before NVDA was started is made again when the window is activated (`WantsTextClass`). Other screen readers get the usual classes.
- `ReadsLooks` (NVDA reads the box in this way): `ReadAfterKey` and `TellMove` then leave everything to NVDA. For what the program reads
  itself, `LooksWanted` says what NVDA asked for in its last reading: with bold switched off it does not ask for the weight of letters.
- Without `ReadsLooks`, `ReadAfterKey` (main.cpp) reads a line, paragraph, word or letter itself when it has a heading, link, list sign or
  format to tell. `looks.*` has the words; `LookAt` finds the look (TOM for Rich Edit, `OwnLook` for the own editor).
- `DocText` is the text of all pages (3.5.0): the page in the editor from the editor, the others from the document (`PageText`, which must give the
  same letters as the editor would: `TestTexts` in edgetest.cpp). So NVDA finds the next paragraph and reads on past the end of a page; `Select` turns the
  page when NVDA puts the cursor there. `Selection` gives the whole selection over pages, so NVDA says what is selected by itself. Over 4 million letters (`kMost`) it gives none, because UI Automation fails to pass so long a text on and NVDA would try again with every key; then Doc says "selected" itself (`TellsSelected`). Otherwise the program never says "selected" where NVDA reads the box (`ReadsLooks`): the user's add-on AutoLang says how much is selected. `tests/make_long.py` makes a document of 6661 pages; the NVDA test opens it. `TurnPage` is for keys.
- Slide: `Deck::LookRuns`, letters that stand out from their paragraph. PDF: headings and links.
- `Document::styleLook`: bold, italic ... from the styles, resolved when a file is opened. An unchanged paragraph is still saved byte for byte; a
  changed one writes `w:val="0"` where it differs from its style (`LookOfPara`).
- The keys at the edges of a page are at the top of the key handling in `EditMessage`.
- Pages while writing (3.2.0): `FillCheck` in main.cpp looks after a space or Enter, and 600 ms after the last key, whether the page has more lines
  than it may (`g_fill`, first quickly with `LinesOf`, then with `PageLines`). `FlowPages` in model.cpp moves the rest on, page by page up to one with
  room or a hard break. If the cursor is not in that part, nothing is shown again (the editor's undo would end) until a key leaves the line (`SettlePage`).
- A paragraph on two pages: `Para::cont` on the first block of the page. Everything that works on the whole document and not on pages must take
  whole paragraphs (`Whole` in main.cpp, `JoinParts`); `SaveDocx` joins them itself. Its parts are always dirty, so no original XML can be written for
  half a paragraph; only paragraphs that are written again anyway are divided (`CutOf`, `DivideOwn`). `flowtest.cpp` compares with plain text.

## Work over pages (3.5.0)
- Undo in Doc: the editor's own undo first (this visit of the page), then `g_docUndo`. `CommitPage` keeps the paragraphs of the page as they were
  (`KeepWhileTyping`, `DocState::from/count/session`), commands keep the whole list (`KeepForUndo`). `soft` steps (text that flowed to another
  page) are undone together with the one before. `PartOfStep` while a command takes the page over as part of its own step.
- Selecting over pages: `g_all.part` with `g_all.from` as the other end; the screen shows the part on this page. `Picked`, `PickedBlocks`,
  `ClearPicked` and `PastePart` do the work on the document; formats go through `RunChange` like Select All.
- What an edited paragraph of a Word file keeps: `RunMore` (run properties that are not shown), `Para::marks` (bookmarks, ends of fields, deleted
  text), `ind/spacing/jc`. `BalanceMarks` takes away halves of fields and bookmarks at saving, since Word does not open a file with them.
- `contents.*`: the table of contents is a real TOC field; `Find` knows one of Word (nested PAGEREF fields) and, in .txt and .rtf, lines under the
  word Contents. `Put` replaces it, `Number` writes the pages after `FlowPages`.
- Sheet: `PointKey` and `FixReference` (sheetui.cpp) while a formula is written in the line box; `g_tabs` for Enter after Tab. `bookmore.cpp` has the
  parts of styles, links, lists of values, hiding, sheets and `Series`. A number read from .csv keeps its writing in `Cell::str` (`CsvText`).
- Sheet, data validation (3.7.0): `Validation` in `Sheet::checks` is read from `dataValidations` and from Excel's extension list (a list on another sheet).
  `SetRule`, `CutRules`, `AddRule`, `RulesOf` (bookmore.cpp) write the XML at once; a formula is kept for the first cell of its range and moved for the others.
  `RuleBroken` decides, `KeepBroken` (sheetui.cpp) asks or stops, `RuleDialog` (sheetdlg.cpp) is the dialog; the self-test gives it one line of text.
- Sheet, keys: `Target` says where a moving key goes, for the cells, the selection and the line box; `g_first` is the cell where a selection began.
- Slide: `Deck::SetFeet`, `Renumber` after every change of the order of slides, `SetFill`.

## Build and test
- `build.cmd` – finds GCC (PATH or MSYS2 folders), compiles `src\*.cpp` and links the four programs in `build`,
  copies `lib\nvdaControllerClient64.dll`.
- `test.cmd` – build, make `build\test\word_sample.docx` (`tests\make_word_like.py`, Word-style XML),
  run `AccessibleDoc.exe --selftest <log> <folder>`, then open the saved files read-only in Word
  (`tests\word_check.ps1`). All output in `test_output.txt`. Takes about a minute.
- Word automation **cannot save** on this PC (SaveAs2 hangs), so samples are generated by Python.
- `installer.cmd` / `installer.nsi` – NSIS installer (user builds it).

## Source map (`src`)
- `zip.*` own inflate/deflate and ZIP reader/writer. `xml.*` pull tokenizer with byte offsets.
- `model.*` Document: blocks (paragraph/table) → pages (`pageStart`, printed `wordPage`), notes, objects,
  page setup; numbering of notes/objects; estimated pagination.
- `docx.*` load/save .docx. Untouched blocks keep their raw XML (`raw`, `dirty=false`) and are written back
  byte for byte, except Word's `lastRenderedPageBreak` marks, which are re-placed at our page starts.
- `chart.*` DrawingML chart read/write (strLit/numLit, no workbook), text form of data, spoken summary.
- `render.*` one page → RTF for the Rich Edit; read back via a hidden Rich Edit. Headings are encoded as
  paragraph space-before 241–249; markers `[1]`, `[E1]`, `[Chart 1: …]` are protected text mapped by `RenderMap`.
- `workbook.*`, `formula.*`, `numfmt.*`, `sheetui.*`, `gridacc.*`, `fnlist.*`, `sheetdlg.*` Excel workbooks (Sheet), see the end of this file.
- `slides.*`, `slidetext.cpp`, `slidetpl.cpp`, `slidedraw.*`, `slideui.*`, `slidepic.cpp`, `xdom.*` PowerPoint presentations (Slide), see the end of this file.
- `print.*`, `wordprint.cpp`, `sheetprint.cpp`, `slideprint.cpp`, `ownedit.*`, `scripts.*`, `files.*`, `check.*`, `guard.*`, `recover.*`: see the end of this file.
- `main.cpp` UI: window, menus, dialogs, commands, page merge (`MergePage`: unchanged prefix/suffix blocks kept),
  find/replace across pages, navigation, NVDA speech. `selftest.cpp` self-test (dialog answers via `g_testInputs`).
- Settings: `%APPDATA%\Accessible Office\settings.ini` (not read/written in self-test except defaults).

## Not done / ideas
- Tracked changes: listed and settled for the whole file (`wordmore.*`); editing a paragraph accepts the ones in it. One page size for the whole print.
- Equations and text boxes are read-only.

## Shortcuts and tables (2.2.0)
- No Ctrl+Alt shortcuts except the table arrows (Ctrl+Alt+arrows, the screen reader standard; the user asked to
  keep them). Ctrl+Alt+N would start NVDA. The self-test fails if another Ctrl+Alt key comes back.
- Insert: Ctrl+Shift+F/E/C/T (footnote, endnote, chart, table). Jump: Alt+Shift+F/C/P/T/H/1-3; Alt+Down/Up
  repeat the last jump kind (`g_navKind`, `g_navBack`). Table cells: Ctrl+Alt+arrows, also Alt+Shift+arrows.
- A table row is ONE line in the Rich Edit (self-test logs it), so NVDA reads the whole row on Up/Down.
  `TableArrow`/`TableUpDown` (EditSubclass) and `TableMove` move cell by cell and `Speak` the cell (interrupting),
  which replaces NVDA's row reading (see Speech below).
  Speech says only what changed: "Row 2, 11", "Column 2, Head 2". Right at the end of a cell's text, and Left at
  its start, stop once on the cell end mark: "blank".
- `ReportTableMove` (EN_SELCHANGE) speaks going into a table, another cell (mouse, Tab) and "Out of table";
  `CellAt`/`TableCells` read the U+FFF9/U+0007/U+FFFB marks. Not yet heard with real NVDA.

## Speech, page speed and whole letters (2.3.0)
- `Speak` only queues; `SpeechThread` calls the NVDA controller (test, cancel, speak), so the UI thread never
  waits for NVDA (the three calls took 35-50 ms together; once a page speech reached NVDA 360 ms after the key,
  while NVDA was still running its own script for that key). An interrupting
  message drops the queued ones before it. NVDA queues controller calls after the running key script, so our
  interrupting message always comes after NVDA's own reading of that key and replaces it (NVDA log: 7-30 ms
  later). This is why tables and letters need no timer.
- Measured with NVDA's log (`%TEMP%\nvda.log`, debug level shows "Speaking" and "Input" with times): page
  turns themselves take 20-130 ms; the felt delay was NVDA reading the line, then our page speech cutting in.
  The self-test now times page turns with the window on screen (drawing counted).
- Status bar and title are only set when their text changes (each change is an event for the screen reader).
- `LetterArrow` (Left/Right, no modifiers, after `TableArrow`): `LetterStops` uses Uniscribe
  (`ScriptItemize`/`ScriptBreak`, `fCharStop`, link `-lusp10`) on 40 characters around the caret. The caret moves
  by whole letters (ಕಾ, ರ್ಯ, ष्टा); a letter of more than one code point is spoken whole. One-code-point
  letters, line ends and table marks are left to the editor and NVDA.

## NVDA reads whole letters itself (2.4.3)
- With TOM, NVDA moved one code point at a time and said ಕ of ಕಾ 6 to 30 ms before the app said ಕಾ; the
  user heard "ಕ್ಕಾ". `EditSubclass` now refuses `WM_GETOBJECT` / `OBJID_NATIVEOM` when NVDA's window
  (wxWindowClassNR "NVDA") exists, not in the self-test. NVDA then uses its EditTextInfo (window messages
  plus Uniscribe) and says whole letters itself; `g_tomHidden` is set and `LetterArrow` only moves the caret.
  The app's own `Tom()` uses EM_GETOLEINTERFACE and is not affected.
- Backspace inside a letter with `g_tomHidden`: NVDA would say the whole letter as removed, so the sign is
  removed only after NVDA's caret timeout (`caretMoveTimeoutMs` in nvda.ini, 100 ms, plus 40 ms); NVDA then
  says nothing and the app says the sign. `FlushBackspace` runs first on any key, click, focus loss, undo,
  cut, paste or replace. Checked with the real NVDA log on 2026-12-23: one reading per key.

## Backspace, page words, look (2.4.0)
- `BackspaceLetter` (Backspace, no Ctrl/Alt, no selection, after the marker check): inside a letter of several
  code points the editor removes the last code point (as Word does); the app then speaks only the removed sign:
  "ಆ" for ಕಾ (2.4.1 said "ಆ removed, ಕ"; 2.4.2, 2026-12-23: the user wants only the sign, as in LaTeX Builder). `SignWord` says a vowel sign
  as its vowel (same offset rule in every Indian block, U+0900-0DFF), ಂ/ಃ after ಅ, virama as "halant". `LetterArrow` and `BackspaceLetter` read only 40 characters around the caret
  (`TextAround`, EM_GETTEXTRANGE), not the whole page.
- Typing measured in the self-test with the window on screen: about 1.6 ms a key (slowest 4-5 ms), so the
  "hair of delay" the user felt is not the app's own work; most likely NVDA's half letter being cut and replaced.
- `PageWord` = "Page 2" (page turns, jumps, find); `PageOf` = "Page 2 of 10" (status bar, title, Where am I,
  opening, repaginate). The title now carries `PageOf`.
- Look: `LayoutWindow` puts the editor as a sheet (max 860 px, scaled for DPI) on a desk colour (`kDesk`),
  `EM_SETRECT` gives inner margins, `PaintDesk` (WM_ERASEBKGND) draws desk, shadow and edge; title bar colour,
  border and round corners via DwmSetWindowAttribute (loaded at run time). High contrast: full-width editor in
  system colours. WM_DPICHANGED handled. Text colour stays automatic (never set: ReadBack would save it).
- Icon: `src/app.ico` from `tools/make_icon.py` (no libraries), resource IDI_APP.

## Sorting paragraphs (2.5.0)
- `src/sort.cpp`: `SortParagraphs(doc, b0, b1, descending)` sorts paragraphs as whole `Block`s (format, notes and
  raw XML move with them). Headings and tables stay and split the range into parts sorted on their own; empty
  paragraphs stay in place. Page/section breaks (`brBefore`, `brAfter`, `sectPr`, `sectNewPage`, `rbAtStart`,
  `rbInside`) belong to the place: a moved paragraph takes its new place's breaks and is marked dirty if they differ.
- Order: `CompareStringEx` with the locale of the script (`SortLocale`: kn-IN, hi-IN, ta-IN ...), case ignored,
  digits as numbers. Checked: Kannada gives ಕ, ಕಂಬ, ಕಃ, ಕಟ್ಟು, ಕಾಲ ... ಕೈ, ಕ್ಷಮೆ, ಖಡ್ಗ ... ಹುಲಿ, ಳ (code-point order
  would put ಳ before ಹ).
- main.cpp: `SortCommand` (F9, Tools > Sort Paragraphs, dialog IDD_SORT: what = selection / this page / whole
  document, order). Undo: see `g_docUndo` below. Self-test: `TestSort` (input "what,order").

## Select all pages (unreleased)
- Ctrl+A > `SelectAllCommand` (IDD_SELALL: this page / all pages; no question for one page). "All pages" cannot be a
  selection in the editor (it holds one page), so it is the state `g_all`: the page on screen is selected and
  `AllPagesMessage` (first in `EditSubclass`) takes copy, cut, delete, paste and typing; the format commands go to
  `All...` functions, which change the model. It ends on another selection or page (EN_SELCHANGE, `ShowPage`).
  Commands not in `KeepsAllPages` go back to the caret before Ctrl+A first, so inserting never deletes the pages.
- `ChangeAllPages` = undo state, change, show the page, select again. The model functions give the same result as the
  editor on each page; the self-test compares both for every format (`TestSelectAll`).
- Saving: a clean block keeps its raw XML and gets `runChanges` / `paraChanged`; `ChangedXml` (docx.cpp) puts them into
  w:rPr / w:pPr. So merged cells, bookmarks, highlights stay.
- `g_docUndo`: whole documents kept before a change to all pages or a sort. Ctrl+Z uses them when the editor has no undo
  of its own. `g_docUndoStale` (an edit was committed since) drops them at the next `ShowPage`; commands that change
  blocks directly call `DropDocUndo`.
- Clipboard: RTF from `RenderRtf` with `exportMode` and `onlyHardBreaks` (Word gets real footnotes), and plain text.
  In this window `PasteCopied` puts in the paragraphs themselves (`g_copied`, notes and charts included, split into
  pages); through the editor 2000 pages took over 3 minutes. Another Doc window gets `OwnFormat`: RTF with marks
  like [1] and the notes at the end, because the Rich Edit drops RTF footnotes silently.
- Paragraph formats on all pages also go to table cells, as in Word. With one page selected the Rich Edit does not
  give them to the cells.

## Merged cells (unreleased)
- `src/table.h`: every row of the model has all the columns of the grid. A cell that spans columns is followed by covered
  cells (`RowProps::covered`), empty and not saved; cells merged down are cells with w:vMerge. `NormalizeGrid` (after
  reading a file) adds the covered cells and drops grid columns where no cell starts, and edges less than 2 mm apart.
  `RegionAt` / `AllRegions` give the merged cell of a place, `MergeRegion` / `SplitRegion` change it.
- `Table::props` keeps each row's w:trPr and each cell's w:tcPr as XML. `KeepTableDetails` (from `MergePage`) matches
  the edited rows with the old ones and gives the properties back; `TableXml` writes them. Text that gets into a hidden
  cell anyway gives it its own cell (`ShowHiddenCell`): Word would not show it otherwise.
- The Rich Edit knows nothing of merged cells: it has a cell for each place. `CellAt`/`TableCells` add the region from the
  model (`TableOf`; none while a row was added and the page is not read back, see `KnowTable`), and the caret passes the
  hidden cells (`ReportTableMove`, `TableMove`, `TableArrow`, `TableUpDown`, `TableTab`).
- `MergeCells` (Ctrl+Shift+J, IDD_MERGE) works on the document and shows the page again; undo is `KeepForUndo`.
- A table inside a table is still shown as plain paragraphs of its cell, and is written so when the table is edited.

## What the format keys and headings say (unreleased)
- `ToggleEffect`: "Selected text is bold." (no selection: "Bold on"). Partly bold text becomes bold, as in Word.
- `ChangeFontSize` / `StepSize`: each part of the selection keeps its own size; "Font size 14" or "Font size 14 to 18".
- `EditSubclass` compares the paragraph before and after an arrow key and adds "Heading level N" without interrupting,
  so NVDA's own reading of the line is not cut. Page turns say it before the line.
- `SpeakAfterDialog` waits 350 ms: NVDA stops its speech when a dialog closes. Not yet heard with real NVDA.
- The GitHub build runs the self-test (without the Word check).

## Excel workbooks (unreleased)
- A window of its own (`AccessibleOfficeBook`, `sheetui.cpp`) in the same program; the Word window stays the main one and is only
  hidden when it is closed while a workbook is open. `OpenPath` sends .xlsx/.xlsm to `OpenWorkbook`. One workbook at a time.
- `workbook.*` keeps the file: every part is copied as it was, and only changed cells, rows, styles and strings are written
  into the sheet's XML. Moving rows, columns, cells and sheet names is followed in formulas, names, charts, tables, conditional
  formats, checks, comments and links. A change that cannot be followed is refused with a reason, never done halfway.
- `formula.*` own formula engine (more than 220 functions). What it cannot calculate (array formulas that give
  several cells, links to other files ...) keeps its last value and is `stale`; saving then sets `fullCalcOnLoad` for Excel.
- `fnlist.*` the list of Choose a Formula: each function with its group, what it does (English, Kannada) and its boxes;
  `FnWords` other words to find it by. The self-test fails when a function of the engine is not in the list. `sheetdlg.*`
  the dialogs; `FormulaPart` turns what is typed in a box into a part of a formula (Ravi -> "Ravi", 25-12-2026 -> DATE).
- Filter: `Workbook::Filter` hides the rows and writes `<autoFilter>` in the sheet or the table, with `_FilterDatabase`.
  A filter that came with the file can be taken off (Show All Rows), not changed. Sort refuses rows with comments.
  Copy, clear, fill and delete pass over hidden rows; cutting them or pasting into them is refused.
- `numfmt.*` number formats and what a typed text means (12,34,567 / 25-12-2026 / 15% / 00123 stays a text). The short date and
  the grouping of digits come from Windows.
- `gridacc.*` MSAA for the cells: each cursor move is a new child id with the text as its name, role cell, and a focus event,
  so NVDA reads it as its own focus and stops at the next key. Texts are kept a while because NVDA asks later. When the cells
  do not have the focus yet (a dialog is closing), the text waits in `g_onFocus`. Messages go through `SendSpeech`.
- Undo: cell steps keep the old cells; steps that move things (`Begin(what, true)`) keep the whole workbook state.
- `Work` (sheetui.cpp) is around every command: when a dialog or the edit line closes, the cells get the focus only at the end
  of the command, with the whole text, so the cell is read once. A command from the menu says its message half a second later,
  because a closing menu stops the speech. Checked with the real NVDA (its log, 2026-12-25, synthesizer "silence"). Once in a
  while NVDA says "pane" before a cell: the system's own focus event of the window reached it first.
- `sheettest.cpp` self-test with `tests/make_excel_like.py`. The saved files were also checked with the Open XML SDK and
  LibreOffice, not with Excel itself.
- Not done: .xls, .xlsb, formulas that fill several cells, answers in the newer kind of comments.

## PowerPoint presentations (unreleased)
- A window of its own (`AccessibleOfficeSlides`, `slideui.cpp`). `OpenPath` sends .pptx/.pptm/.ppsx/.potx to `OpenDeck`. One presentation
  at a time. `WindowClosed` in `main.cpp` ends the program with it.
- `slides.*` keeps the file as its parts (`Deck`). A part nobody changed is copied from the old zip as it was. A changed part is an XML
  tree (`xdom.*`) that keeps everything it does not know. `Edit(part)` copies the tree once per undo step, and a step keeps the old
  trees, so undo gives back exactly what was there. The self-test types in one title and compares all other parts byte for byte.
- Parts that nothing uses any more are left out when saving, but only when this program took them out of use.
- `slidetext.cpp`: a text body as paragraphs and runs. In the program a paragraph ends with \n, a line break inside it is \v, an
  equation or another unknown thing is U+FFFC and cannot be typed over by accident. Looks come from the shape, layout, master and theme.
- Effects (animation) are kept. Deleting an object or paragraph takes its effects out, moving a paragraph takes them with it.
- `slidetpl.cpp` the new presentation (8 layouts, 16:9). `slidedraw.*` draws a slide with GDI and GDI+: preview, slide show, and the
  measuring behind "the text does not fit". It is close to PowerPoint, not the same (no shadows, effects, 3D, chart details).
- The three parts of the window are a LISTBOX, a LISTBOX and a plain EDIT, each with a STATIC before it for its name, so NVDA reads them
  itself. `Sync` touches only the lines that changed. The app adds only what NVDA cannot know: level, bullet, what a command did.
- A list box that gets the focus sends two focus events, the window's and its line's; when 20 ms lie between them NVDA reads the line
  twice. `ListProc` keeps WM_SETFOCUS from the list box until the next key or change of line (`g_asleep`, `Awake`). `Own` marks the
  words of the chosen line in a message, and `Say` leaves them out when the list reads that line itself (`g_listReads`).
- `MoveInText` does the keys an ordinary edit box leaves out: Ctrl+Shift+Up/Down, Shift+Up/Down at the first and last line, Page Up/Down in a short text.
- Backspace inside a letter works as in the Word window (`BackspaceSign`). The slide show has the role "graphic", or NVDA would read
  the drawn letters as well. All of this was checked with the real NVDA (its log, 2026-12-26, synthesizer "silence").
- The box shows \r\n; `TakeTyping` (EN_CHANGE) finds what is different and changes only that in the presentation.
- Charts made here get a small workbook (`ChartBook`), so PowerPoint can edit their data.
- `slidetest.cpp` self-test with `tests/make_powerpoint_like.py`. Saved files were also checked with the Open XML SDK, python-pptx and
  LibreOffice, not with PowerPoint itself.
- Not done: other animations than appearing, changing SmartArt, the slide master, grouping, .ppt.

## Less of Windows, no hanging, nothing lost (unreleased)
What the program takes from Windows, and what happens when it is missing or changed:
- Rich Edit (Msftedit.dll), the page of Doc: the greatest risk, because the program depends on how it counts lines and
  characters, its RTF and its TOM. `check.*` tries it out at each start (`EditorWorks`) in a window of 900x600 (without a width it counts
  lines in another way). Since 3.7.0 this happens only when the user chose it (ini PageEditor=windows).
  Otherwise, and if a trial fails, `ownedit.*` is used: an editor of our own that answers the same EM_ messages, reads and
  writes our RTF, and is read by NVDA like a plain EDIT. Preferences or `--editor own|windows` choose one. `IsOwnEditor` tells which one it is.
- NVDA (through window messages, since 2.4.3) selects a letter for a moment to ask for its format, after every typed word, and then
  selects the old place again. A letter typed in between replaced the selected one. `LookMessage` (main.cpp) answers about that letter
  without touching the selection; `TestLooking` in the self-test. Found with 240 letters typed at 4 to 30 ms each beside the real NVDA.
- Uniscribe and the sort order of Windows: gone. `scripts.*` divides Indian scripts into letters and compares by the script's
  alphabet. Windows' tables change between versions, and an index sorted today must stay sorted.
- NVDA's DLL: when it is missing or does not answer, `Notify` (main.cpp) raises a UIA notification from our own provider
  (`MessageSource`), which NVDA, Narrator and JAWS read.
- File dialogs: when they cannot be opened, a plain box asks for the path (`files.*`). `files.*` also has the one safe way to write a file
  (new file next to it, flush, replace).
- Speed with a screen reader (3.7.0): NVDA asks dozens of questions for a key. `RawText(g_edit)` is kept until a message came that can change the text
  (`OnlyAsks` in main.cpp lists those that cannot; `TextMayChange`), `DocText` keeps lines and looks with the same number (`TextVersion`). Whoever changes the
  editor without a message (TOM) must send one afterwards, as EM_SETMODIFY. Measured with the real NVDA and its log, key to first word.
- After the focus is set the program must be back in its message loop at once: NVDA's watchdog breaks off a question after 0.5 s, gets a broken object and
  reads the whole window from the screen instead. So `ComeForward` (apps.cpp) shows and draws a window before it gets the focus, and Doc reads the file first.
  To see such things, NVDA, the program and three busy processes were put on one processor (SetProcessAffinityMask).
- Left to Windows on purpose: menus, dialogs, EDIT, LISTBOX (screen readers know them), fonts and drawing, the print dialog and drivers.
- `recover.*` copies of unsaved work in `%APPDATA%\Accessible Office\Recovery` (one .ini and one file for each window). `guard.*` keeps them every
  minute and at WM_QUERYENDSESSION, registers the restart (`--restarted`), tells with a voice when the window does not answer (`Watch`, a thread of its own), and has the Check command.
- `print.*` the print dialog and the job, each on a thread of its own with a copy of the document. `wordprint.cpp`, `sheetprint.cpp` and
  `slideprint.cpp` lay out the pages. `PrintWords` gives the words of each page for the self-test, `PrintTo` prints without a dialog.
- Comments of a document are objects like notes (`OK_COMMENT`, marker `[Comment 1: ...]`). `bookextra.cpp` comments, charts and .csv of
  workbooks; `deckextra.cpp` comments, chart data and appearing (`Steps`) of presentations. A formula with OFFSET or INDIRECT is
  `dynamic`: `Recalculate` goes round until nothing changes.
- `extratest.cpp` tests all of this. The build runs the self-test with both page editors, and once a week on several versions of Windows.
- No program can promise: that Smart App Control or a virus scanner lets an unsigned program start (see docs/SIGNING.md), or that
  a future NVDA reads as today.

## PDF files (unreleased)
- No library: `pdffile.*` (objects, damaged files, filters, passwords), `pdffont.*` (what the codes of a font mean), `pdftext.*` (letters
  to words, lines, columns, paragraphs, tables, headings). They use nothing of Windows, so they can be tested on any computer:
  `tests/pdf_dump.cpp` prints a file as the program reads it. They were compared with pdfium and fuzzed with damaged files.
- `Reader::Read(page)` follows the tags of a tagged file (`FromTags`); without tags the order comes from the places on the page. Indian
  scripts are often stored in the order they are drawn: `InOrder` puts vowel signs and repha back. /ActualText wins over all of it.
- `pdftables.cpp` is made by `tools/make_pdf_tables.py` (names of glyphs, encodings).
- `pdfui.cpp`, the window `AccessibleOfficePdf`: one read-only Rich Edit with the text of all pages, or an ordinary edit box when Windows has no
  Rich Edit (`g_pdfPlainBox`). `ReadPdf` is a thread with a `Job` that both sides hold; the window takes its pages
  (`TakePages`) and never waits longer than a moment. A page is shown when the two after it are known, for the headers and footers.
- `pdfwrite.*` makes files: shaping by Uniscribe (loaded when it is needed), a TrueType font with only its used glyphs, a code for each
  glyph and text (so that copying gives the right letters), /ActualText for the words of Indian scripts, the structure tree, bookmarks.
  Fonts whose maker forbids it are not put in; `Pick` chooses another one of Windows.
- `pdfexport.cpp` lays out a Word document (sections, styles, lists, tables, notes, headers and footers), `pdfsheet.cpp` a workbook,
  `pdfslides.cpp` a presentation: there the slide is drawn as a picture without its texts (`pp::g_textSink`), and the texts lie over it.
  `LongWork` keeps the windows answering, says how far it is, and Escape stops it. Pages do not break exactly where Word breaks them.
- `pdftest.cpp` self-test with `tests/make_pdf_like.py`: also writes documents and reads them again, letter by letter. The files made here
  were also checked with qpdf, pdfium and Poppler, not with Adobe's own checker.
- Not done: OCR, filling in forms, changing a PDF itself, a picture of the page, the letters of old Nudi and Baraha fonts, Japanese and Chinese
  fonts without a table of their letters, conditional formats and comments of a workbook in the PDF.

## Narration and video (3.6.0)
- `sound.*`: .wav files, the microphone (waveIn), playing (waveOut), the voices of Windows (SAPI, with the newer ones under `Speech_OneCore`). Always one channel,
  48000 Hz, 16 bits. Each device has a thread that owns what it uses (`Shared`), so one that does not answer is left behind. `Cleaned` cuts silence and key clicks at
  both ends, makes pauses of more than 1.5 seconds shorter and the loudness even; the files themselves stay as they were recorded. `Gone` is what it took out, so
  that a moment in the one can be found in the other (points that appear, Backspace while listening).
- Backspace while recording (`Recorder::Back`): the file is cut at the pause before the last words (`WordsBefore`: 300 ms without sound), its last 3 seconds are played,
  and it goes on after the tone. The microphone stays open meanwhile and is not listened to. `Start` with `before` does the same with a recording from before.
- `narration.*`: `PartsOf` divides the title and the notes (without notes the texts of the slide) into what is said in one go. `Store` is the folder
  "Talk - narration" with one .wav for each part and `narration.txt`, which holds the words of each. A recording belongs to a part when the words are the same, so
  a change in the notes opens only the changed sentences. A slide is known by its number in presentation.xml, which stays when it moves; `Deck::keepIds` keeps new
  slides from getting the number of a deleted one. A recording is written down as `going` before it begins, and found again after a crash.
- The microphone is opened first; when it delivers, the screen reader is stopped (`HushSpeech`), the tone is played, and only then is anything kept. During a recording the
  window changes nothing that a screen reader would read, takes no other keys and has no menu (`kAskMenu`); in another window it pauses.
- `narrui.*`: the window for recording (Ctrl+F5), its settings, the questions before a video (Ctrl+Shift+F5), and `RunWork`: work on a thread with a window that
  tells how far it is. When Escape is pressed and the work does not end in 8 seconds, it is left behind.
- The whole slide in one go (B, `WHOLE_SLIDE`): a read-only text box in place of the list, so that a braille display can go on in it line by line; NVDA moves the cursor
  then and says nothing. The cursor is written down with its time (`lines_at`), so that Backspace brings the display back to the line of the mistake. Up and Down
  are let through while recording, and hushed (`HushSoon`).
- `TellAndGo`: the message first and the next line of the list 150 ms later, so that NVDA reads them in this order.
- `video.*`: pictures (NV12, BT.709) and sound go to the Sink Writer of Media Foundation, H.264 Main and AAC, 10 pictures a second. It is loaded at run time:
  editions of Windows with N in their name have none, and the program must start there. `Look` reads the finished file by itself. The video is made as `x.mp4.part.mp4`
  and gets its name at the end. `DrawSlide` runs on that thread with a copy of the presentation, letters without colored edges (`g_smoothText`).
- `--test-microphone file.wav` takes the place of the microphone, for the self-test (`narrtest.cpp`) and for tries with NVDA on a computer without one.
- Not done: the narration inside the .pptx (PowerPoint's own recordings are not read or written), transitions, sound and video objects of the slides.

## Old files, passwords and quick work (3.0.0)
- `oldopen.*` `OpenOffice` is the one way a file is opened: a ZIP as it is, a locked file (`oldlock.cpp`: agile, standard, RC4, CryptoAPI) after asking for
  its password, an old binary file turned into the parts of a new one in memory (`docfile.cpp`, `xlsfile.cpp`, `pptfile.cpp`; `webfile.cpp` for tables that
  only call themselves .xls). The usual loaders read those parts. `Origin` in the document says where it came from; `Origin.lost` is shown in a message.
- These converters use no Windows headers and UTF-8 `std::string`, so they can be built on Linux with the sanitizers and fed with damaged files.
- `tests/old` has one small file of each kind, made by `tests/make_old_files.py` (needs LibreOffice).
- Not converted: XOR-locked files, PowerPoint 95 and before, Excel 4 and before; Word 6/95 gives only its text.
- `context.*`: the menu of the Applications key, Shift+F10 and the right mouse button (ids from 45101). `AsksMenu` tells a window that it is asked for;
  `ContextMenu` is filled by the window for what is at the cursor (`WordMenu`, `GridMenu`, `SlidesMenu`, `ObjectMenu`, `SlideTextMenu`, `PdfMenu`), takes the
  words, shortcuts and check marks from the menu bar and sends the same commands. A command that is only in such a menu would be out of reach of Alt+Q, so
  every item is in the menu bar too, except spellings and what an edit box does itself. `ListMenus` gives the lists in our dialogs a menu of the dialog's
  buttons. A new kind of thing under the cursor needs its items there and a line in `menutest.cpp`.
- `quick.*`, `quick.rc`, `quickres.h`: commands that are the same in all windows (ids from 45001). `QuickKeys` is asked first in the message loop, `QuickCommand`
  first in each window's command switch. The words that find a command are in `kAlso`; add the English word of a new menu item and its Kannada there.
- `wordmore.*` works on the XML of the whole file: `Rework` in main.cpp saves to memory, changes the parts, loads them again and keeps the document for undo.
- Spelling uses ISpellChecker; `g_spellTest` replaces it in the self-test.

## Microsoft Store package
- One package with four applications (`APPS` in `make_msix.py`). `App` is Doc, the id of the one program of 3.0.0.
- `store/make_msix.py` packs the four programs, the NVDA DLL and the guide with `store/AppxManifest.xml.in`. The identity comes from
  `store/identity.txt` or variables on GitHub; without it a test package is made. `.github/workflows/store.yml` builds, installs and uses it.
- `store/filetypes.txt`: what File Explorer offers the program for. Add an ending there when the program can open a new kind of file, and
  change `store/STORE_LISTING.md`, which says what opens and what does not.
- Changes in the program for it: Help > User Guide (`ShowGuide`), because nobody can open the folder of a package, and `FromStore`, which
  makes Open with Another Program in PDF ask which one: the program itself may be the one Windows uses for PDF files.
- In a package Windows puts new files of `%APPDATA%` into the package's own folder. The self-test, saving, recovery copies, settings and NVDA's
  speech were checked inside the package (`store/test_package.py`), and the Windows App Certification Kit passes.
