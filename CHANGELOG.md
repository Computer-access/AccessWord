# Changelog

## 3.7.0
- Doc, faster with a screen reader
  - The program's own page editor is now the usual one. On a slow computer the one in Windows needed a quarter of a second and more for a key in a
    document with a long table, and some keys were not read at all; the own one needs 15 milliseconds. An update of Windows does not change it. It shows the text without fonts, colors and bold on the screen; they stay in the file, are told by NVDA and
    printed. Preferences, Use the page editor of Windows, brings the other one back.
  - The text of the page, its lines and its looks are kept until something changes, instead of being collected again for each question of the screen reader.
  - In the page editor of Windows Ctrl+Down and Ctrl+Up stayed in the same row of a table. They go to the next row.
- Doc, very long documents: tried with one of 19 million letters and 6661 pages. It opens in less than a second, and each key is read at once.
- Text that is selected: the screen reader says "selected". Doc, Slide and PDF do not say it once more after Ctrl+A and Ctrl+Shift+End. Of more than 4
  million letters Doc says it instead, because Windows does not pass on so long a text.
- All four programs, just after a file is opened: the window comes when the file is in it and drawn. Before, NVDA asked about the window while the file
  was still being read, waited, gave up after half a second, and the first keys were late or not read.
- Sheet, faster: the cell is given to the screen reader first and the screen follows, and only what changed is drawn. In the list of Slide the
  name of the slide comes first, too.
- Sheet, keys as in Excel
  - After a value was typed, Ctrl+Home, Ctrl+End, Home, Page Down, Page Up and Ctrl+arrows take it into the cell and go there. Before, they moved only
    inside the typed text, so the first and the last cell were not reached.
  - Selected cells: Enter and Tab go round in them, Ctrl+. to the next corner, Shift+Backspace keeps only this cell, Ctrl+A, Ctrl+Space and Shift+Space keep
    the place. New: Ctrl+Shift+8 the filled cells around, Ctrl+Shift+Space the whole sheet, Ctrl+Backspace says the cell again, Alt+Page Down and Alt+Page Up 10 columns.
  - Moving passes over hidden rows and columns.
- Sheet, new: Data Validation (Data menu, and the menu of the Applications key) in place of the list of allowed values.
  - Whole numbers, numbers, a list, dates, times, the length of a text or a formula; a hint that is said when the cursor comes to the cell; a message of your
    own, which stops, warns or only informs.
  - A list can depend on another cell (INDIRECT, OFFSET, IF). Rules go along when cells are copied, filled or cut. Rules made in Excel work too and are kept.

## 3.6.0
- Slide, new: a video of the presentation with your own voice.
  - Record Narration (Ctrl+F5): the title and the speaker notes of each slide are read to you sentence by sentence. Space records after a short tone, Space
    ends, and the next sentence is read, slide after slide. The screen reader is silent meanwhile, so it does not get into the recording.
  - P plays a part, S the whole slide, Space on a recorded part records it again, Escape throws a try away. It tells how long a recording is, and when it
    is too quiet, too loud or without sound. F1 there tells all keys, the Applications key has them as a menu.
  - For a braille display: B there puts the whole slide into one box, each sentence on a line of its own. Press Space once and read the title and the notes with
    your fingers; the keys of the display go on without any speech. Page Down goes on with the next slide without stopping.
  - A mistake in the middle: Backspace takes back the last words, plays what is before them, and goes on after the tone. The braille display goes back to that
    line too. Also later: P plays, Backspace at the mistake records again from there. Long pauses get shorter in the video by themselves.
  - Recordings are kept in a folder beside the presentation while you speak. After a change in the notes only the changed sentences are open again.
  - A voice of the computer can read all of it, or only what you did not record.
  - Make a Video (Ctrl+Shift+F5): an .mp4 file, each slide as long as its sound. It says first which slides have no recording, tells how far it is, can be
    stopped, and checks picture, sound and length at the end. Points that appear one after another do so in the video too.

## 3.5.0
Every feature of the four programs was tried by keyboard; what did not work is put right, and what was missing for everyday work is new.
- Doc, new
  - Table of Contents: every line leads to its heading (Alt+Enter), in Word too. The same command later renews the table with the pages as they are now,
    also one that Word made. Check the Document says when it is out of date.
  - A Table menu: rows above and below, columns to the left and right, delete a row, a column or the table. Merged cells are kept in order.
  - Selecting with Shift goes on over the edge of a page. Copy, cut, delete, paste, typing and formats then work on all the pages that are selected.
  - Undo and Redo go back step by step through all pages, and go to the page of the change. Before, Ctrl+Z knew only the page on the screen.
- Doc, put right
  - A text file with another ending (.md, .log, .csv ...) was saved as a Word document under the old name. It stays a text file.
  - A long text file got an empty line between its pages when it was saved.
  - A letter typed in a paragraph took away what the page does not show in it: highlight, small capitals, tracked changes, bookmarks, exact spacing.
  - A link to a place in the document, as in every table of contents of Word, was refused. It goes there.
  - Find finds words that go over the edge of a page, and says when it begins again; Replace All can be undone.
  - At the end of a page the keys go on into the next one, in both directions:
    - Ctrl+Down and Ctrl+Up when NVDA moves by paragraph itself (its setting "Paragraph style"). It said "No next paragraph" at the end of each page.
    - Reading on with NVDA+Down goes through the whole document. It stopped at the end of the page.
    - Selecting with Shift: NVDA says the line that was selected. It read out other lines as "unselected" when the page was turned.
    - A page that begins with a table or ends with an empty line, and a paragraph that goes over two pages.
  - After a key that turns the page NVDA says "Page 2" and the line once; it was read twice.
  - In the program's own page editor too, Ctrl+Shift+Down and Ctrl+Shift+Up select by paragraph and Shift+Down on the last line selects it. Page Down
    works on a page that is shown whole.
  - Enter after a heading gives normal text, and Enter in an empty item ends a list, in both page editors.
- Sheet, new
  - While a formula is written, the arrow keys choose the cells: =SUM( then Up, and Shift+Up for more. What stands in the cell is said. F4 makes a cell
    stay the same when the formula is copied. Closing brackets at the end may be left out.
  - Fill in Order (Ctrl+Shift+D): 1, 2, 3 or 5, 10, 15, dates, days and months in English and Kannada, "Item 1".
  - Font size, color of the text and of the cells, borders. F8 tells how a cell looks.
  - Links (Ctrl+K), a list of allowed values for cells, hiding and showing rows, columns and sheets, copying and moving a sheet.
- Sheet, put right
  - After a row typed with Tab, Enter goes to the beginning of the next row. It went down under the last cell.
  - A .csv file keeps the cells that were not changed as they were written: +91 numbers, 1.50, 2026-12-01. Before, they were written in another form.
  - Replace All did nothing at all when one formula would have been broken by it. That formula stays and is named, the rest is replaced.
- Slide, new: slide numbers, the date and a footer on all slides; the color of a shape. Tab goes from the title to the text.
- Slide, put right: in a text, Ctrl+Shift+Down and Ctrl+Shift+Up select by paragraph, Shift+Down on the last line and Shift+Up on the first select it, and
  Page Down works in a text that is shown whole. Up and Down in a table: a cell was read twice.
- The Replace window (Ctrl+H) always begins in the box for what to find.

## 3.2.0
- A menu of what can be done at the cursor, in Doc, Sheet, Slide and PDF: the Applications key, Shift+F10 or the right mouse button. Up to 3.1.0 there
  was none; everything was only in the menu bar and in shortcuts. Each item says its shortcut.
  - Doc: on a word that is not in the dictionary the right spellings come first, and it can be added to the dictionary. Then cut, copy, paste, look,
    paragraph and comment; on a link, a note, a chart or in a table also what belongs to it.
  - Sheet: other items for one cell, several cells, whole rows and whole columns, a cell with a link, a comment or a list to choose from, and in the
    box where a cell is written.
  - Slide: for a slide, for each kind of object, and for the text and its tables. PDF: copy, find, go to, follow a link and more.
  - In the lists of the program's own windows (comments, sheets, headings ...) the menu has what the buttons do, and Copy This Line.
  - New in the menu bar too: Open the Link, Copy the Address of the Link, Delete Note or Object (Doc), Open the Link of This Cell (Sheet), Copy the
    Address of the Link (PDF).
- Doc: when a page is full, writing goes on by itself on the next one. Before, the page only got longer while one wrote, in both page editors; the text
  was divided into pages when the file was opened or with Repaginate.
  - The cursor goes along and "Page 2" is said. A short paragraph goes to the next page whole; one longer than half a page is divided between two words
    and stays one paragraph in the file, on paper and in a copy.
  - Text that is pasted, and lines put in further up, move what is below to the next pages too. A page break made with Ctrl+Enter stays where it is.
  - Backspace at the top of such a page joins it with the page before, and Delete at its end brings the next line. Before, it only said "Top of Page 2".
  - A text file with paragraphs longer than a page opens in pages too. Letters larger than 12 points count as larger.
- Doc: a page break (Ctrl+Enter) in the middle or at the beginning of a line took away the text after it. It stays now.
- Doc: with the program's own page editor, the up arrow at the top of a page went to the end of the page before and the next one then left out some
  lines. It goes line by line.
- Doc: an empty line at the end of a page is no longer lost with the program's own page editor.

## 3.1.0
- Doc, Sheet, Slide and PDF are four programs of their own, each with its own window, its own place on the taskbar and in the Start
  menu ("Accessible Office Doc" and so on), its own icon and its own settings and recent files. Before, one program opened everything.
  - Each opens only its own files. A file of another kind goes to the program that is made for it, which says so, and never into the
    window that is open. In File Explorer each program is offered for its own files only.
  - One installer puts all four on the computer. It takes the place of an earlier version: settings are kept, and Sheet, Slide and PDF
    begin with a copy of them. A choice of Accessible Office in Windows Settings, Default apps stays, with the right program behind it.
  - Edit the Text in Doc (Ctrl+E in PDF) opens the text in Doc.
- The name Accessible Office is everywhere now. Up to 3.0.0 some places still had the first name, AccessWord.
  - The program file of Doc is AccessibleDoc.exe, the programs are in the folder Accessible Office, and Windows shows Accessible Office as
    the product.
  - The title of each window ends with the whole name, "Accessible Office Doc" and so on, and so do messages.
  - An update takes the old files, folder and Start menu entries away. The settings, recent files, last places and copies of unsaved
    work move to the new folder when a program is started for the first time.
  - A shortcut that you made yourself to the old program file has to be made again.
- Doc: the keys go through the whole document, not only the page that is in the editor.
  - Ctrl+Home and Ctrl+End go to the beginning and the end of the document. Before, they stayed on the page.
  - Ctrl+Page Down and Ctrl+Page Up go to the next and previous page as before; on the last page now to its end, on the first to its beginning.
  - Page Down, Page Up, Left, Right and Ctrl with an arrow go on to the next or previous page at the edge of a page. Preferences can turn it off,
    together with the same for the up and down arrows.
  - Ctrl+Down and Ctrl+Up go by paragraphs also with the program's own page editor.
- Reading with NVDA: headings, links, bold, italic, underlined, struck through, superscript and subscript text, font, size, color and alignment
  are read by NVDA itself in Doc, Slide and PDF, as its own settings say (NVDA menu, Preferences, Settings, Document Formatting). What is on is
  said, what is off is not, and a change there works at once. As NVDA is installed, headings and links are on and bold and the like are off.
  List points are read with their sign or number. NVDA+Down in the page reads them all too.
  - What the program reads itself (a cell of a table with Tab or Ctrl+Alt with an arrow, a new page) follows the same settings.
  - In a table NVDA reads the cell and no longer the whole row.
- Reading with another screen reader: the program says where headings, links, list points, bold and italic text begin and end, by line,
  paragraph, word and letter. Preferences can leave out bold and the like.
- Slide says "has a link" in the list of objects. The whole text (F11) has the level of each heading and marks links.
- PDF: Ctrl+Page Down on the last page goes to its end and Ctrl+Page Up on the first to its beginning. A page turn says the level of a heading.
  A large heading at the top of each page ("Chapter 2") is no longer taken for a header and left out.
- Doc shows and reads the bold and italic text that a Word file has from its styles (Strong, Emphasis, Quote ...), the headings whose style is
  based on another heading style, and links written as fields. An edited paragraph keeps them.

## 3.0.0
- Old Office files: .doc, .xls and .ppt (also .dot, .xlt, .pot, .pps) open in Doc, Sheet and Slide. The old file is never
  changed; Save makes a new one (.docx, .xlsx, .pptx). When something of the old file cannot come along, such as macros, animations or
  the inside of an embedded object, a message says what, before anything is saved.
  - Word 97 to 2003 completely, of Word 6 and 95 the text; Excel 95 to 2003; PowerPoint 97 to 2003. "Excel" files that are web pages or tables with tabs open too.
- Files with a password open, old and new ones. File, Lock with a Password sets one, changes it or takes it away (AES, as in Office).
- Quick work in every window:
  - Find a Command (Alt+Q): type what you want to do, in English or Kannada, and press Enter. The first command that fits is read.
  - Recent files (Ctrl+Shift+O): the last 30 files of all kinds, found by a part of the name. Ctrl+O opens every kind of file.
  - The whole text (F11): the document, the sheet or all slides as one text for reading on; Enter goes to the place. In a sheet each value
    has its heading before it.
  - Spelling (Alt+F7) in documents, sheets and slides, with the dictionaries of Windows, by the script of each word. It says when Windows has none.
  - F12 is Save As.
- Sheet: headings are read when the cursor comes to another column or row (Ctrl+Shift+H turns it off); a row as a form
  (Ctrl+Shift+F), also to add rows; totals for each group as formulas on a new sheet; repeated rows removed; one column split into
  several; a check of the workbook that lists errors and numbers written as text.
- Doc: the texts of headers and footers, with page numbers; tracked changes listed, accepted or rejected, one or all; letters
  from an Excel list, with «Name» as the place for a column; a check of the document for headings, pictures and tables.
- The installer puts Accessible Office in "Open with" and in the menu of the Applications key for Word, Excel, PowerPoint and PDF files. What opens
  them with Enter does not change; Windows Settings, Default apps can choose Accessible Office.
- The program is called Accessible Office now (AccessWord before), with three editors and a reader: Doc for documents, Sheet for Excel
  workbooks, Slide for PowerPoint presentations and PDF. The program file, its folder and its settings keep their old name, so an update
  takes the place of the old version and keeps everything. The installer is AccessibleOffice-Setup-3.0.0.exe.
- Less of the program depends on parts of Windows that can change with an update:
  - The page of Doc has an editor of its own, next to the one of Windows. At the start the one of Windows is tried out, and if it
    is missing or works in another way, the program's own takes its place by itself. Tools, Preferences can choose it always.
  - The letters of Indian scripts, the alphabetical order and the reading and writing of files are the program's own work now. A
    later Windows gives the same order as today.
  - Help, Check Accessible Office on This Computer tells which parts work and which stand-in is in use.
- User Guide in the Help menu: the guide in Kannada, inside the program.
- A package for the Microsoft Store (MSIX), see docs/STORE.md. The Store signs it, which Smart App Control trusts.
- Fast typing with NVDA no longer loses or moves a letter in Doc ("typed here" could become "typer hee"; also in 2.5.0).
- Work is not lost and the program does not hang:
  - A copy of unsaved work is kept every minute, also when Windows restarts for an update. The next start offers it.
  - After a restart by Windows the program comes back by itself when there is something to bring back.
  - A file is written next to the old one first and then takes its place, so a failure in the middle leaves the old file whole.
  - Slow files and printers no longer stop the window. If it ever does not answer, a voice says so, and it is written down in problems.txt.
  - Messages reach other screen readers too, and NVDA when its own file is missing.
- Printing (Ctrl+P) in all three editors, on pages the program lays out itself: documents with footnotes, tables, pictures and
  charts; a sheet or the chosen cells with the headings on every page; slides, notes, 2 or 6 slides on a page, or only the text.
- Doc: comments (Shift+F2 writes or changes one, F8 reads it, Alt+Shift+M goes to the next) and new pictures with a
  description (Ctrl+Shift+P).
- Sheet: comments (Shift+F2, Alt+Shift+M for the list), charts from the chosen cells (Ctrl+Shift+C) that follow the cells,
  the list of charts read as text (Alt+Shift+C), .csv files opened and saved, and the functions OFFSET and INDIRECT.
- Slide: points and objects that appear one after another in the slide show (Ctrl+Shift+A), the data of charts
  (Ctrl+Shift+F8), and comments (Shift+F2, Alt+Shift+M for the list).
- Excel workbooks (.xlsx, .xlsm): Sheet opens, changes and saves them in a window of their own. File menu: New
  Excel Workbook, Open Excel Workbook (Ctrl+Shift+O); Ctrl+F6 goes to the next window.
  - The arrows read a cell first and then its name: "₹ 625.00  D2, formula". Merged cells, comments, links and lists of
    values are told. Ctrl+Shift+W says where you are, with the headings of the column and row; F8 tells all about a cell.
  - Typing, undo and redo, formulas with more than 220 functions, copy, cut and paste, fill down and right, find and
    replace, rows, columns and sheets, merged cells, number formats, bold and alignment.
  - Choose a Formula (Shift+F3): find it by its name or by what it does, in English or Kannada, fill it in box by box and
    hear the result before it is put in. Selected cells are filled in, and the result goes under them. Also while typing.
  - Sort Rows (F9) by a column, in the order of the script's alphabet. Filter Rows (Ctrl+Shift+L) shows only the rows whose
    column is, contains, or is more or less than a value; Show All Rows brings the others back. Hidden rows are not
    copied, cleared or deleted.
  - What it does not show (pictures, pivot tables, macros) stays in the file. A formula it cannot
    calculate keeps its value, is told as "value not up to date", and Excel calculates it when it opens the file.
- PowerPoint presentations (.pptx, .pptm): Slide makes, opens, changes, saves and shows them in a window of their
  own. File menu: New PowerPoint Presentation, Open PowerPoint Presentation.
  - The window has the list of slides, the list of objects on the slide in reading order, and the text of the object.
    Enter goes in, Escape goes back, F6 to the next part. Ctrl+Page Down and Ctrl+Page Up change the slide from anywhere.
  - Ctrl+M makes a slide and puts you in its title; Ctrl+Enter goes to the next box, and after the last one to a new slide.
    Tab and Shift+Tab change the level of a point and say it. Slides From Text makes many slides from a typed text.
  - Text boxes, pictures with a description, tables, charts, shapes, links, speaker notes (F4), layouts, colors, background,
    transitions, bullets, numbers, font, size, color, alignment, place and size, find and replace, undo and redo.
  - F8 tells all about a slide, an object or the text; Ctrl+Shift+R reads the slide. F7 checks the slides: missing titles and
    descriptions, text that does not fit its place, letters that are too small or hard to see.
  - Slide show (F5, Shift+F5 from this slide): each slide is read, Down and Up read it line by line, N reads the notes.
  - What it does not change (other animations, SmartArt, videos, macros) stays in the file. A digital signature does not
    survive a change, and it says so.
- PDF files open in a window of their own, PDF, and are read there. File menu: Open PDF File.
  - The whole file is one text for the screen reader: say all goes on from page to page. A large file can be read while the
    rest of it is still being opened.
  - One key goes to the next heading (H, 1 to 6), link (K), table (T), picture (G), form field or comment (F), with Shift to the one
    before. Enter follows a link and Backspace comes back. F7 lists bookmarks, headings, links, tables and pictures.
  - Go to a page by its printed number or its number in the file, find, where am I, about this file. Headers and footers are left
    out, Ctrl+Shift+H shows them. Files with a password, and many damaged files, open too.
  - The text can be saved as a Word document or a text file, or edited in Doc as a new document.
- Save As PDF in the File menu of Doc, Sheet and Slide. The file has its fonts in it, so it looks the same
  everywhere, and what screen readers need: headings, lists, tables with their heading cells, descriptions of pictures, the numbers
  of charts, links, notes, bookmarks and the language. Text in Kannada, Hindi and other Indian scripts comes out letter by letter.
- Select All (Ctrl+A) asks which text to select: this page only, or all pages. With all pages selected, copy, cut,
  delete, paste, typing, bold and the other formats, font, headings, alignment, lists and sort act on every page.
  Ctrl+Z brings the document back, one step for each command.
- All pages copied in Doc can be pasted in another document with their footnotes, charts and pages.
- A format given to all pages keeps what the program does not show in a Word file: merged cells, bookmarks, links.
- Merge Table Cells (Ctrl+Shift+J, Format menu): merge the cell at the cursor with the ones to its right, the ones
  below, or both. The dialog lists the columns and the rows. The text of all the cells stays in the merged cell.
  Split Merged Cell makes cells of it again, and Ctrl+Z undoes both.
- A merged cell is one stop for the arrows, Tab and Ctrl+Alt+arrows, and is spoken as such: "Row 1, columns 1 to 2".
  Word files with merged cells are read the same way, so a column has the same number in every row.
- Editing a table of a Word file keeps its merged cells, column widths, shading and heading rows. Before, the whole
  table was written again with plain cells.
- Bold, italic, underline and the others say the result: "Selected text is bold."
- Font size keys: Ctrl+Shift+> and Ctrl+Shift+< for the next larger or smaller size, Ctrl+] and Ctrl+[ for one point.
  The new size is spoken: "Font size 14".
- The arrow keys say the level of a heading: "Heading level 1", after the screen reader has read the line.
- Ctrl+Z after a sort can no longer bring the old order into another document, or undo later edits on other pages.

## 2.5.0
- Sort Paragraphs (F9, Tools menu): puts paragraphs in alphabetical order, for dictionaries and word lists.
  Sort the selected paragraphs, this page or the whole document, A to Z or Z to A.
- The order follows the alphabet of the script (Kannada, Devanagari, Tamil, Telugu, Malayalam, Bengali,
  Gujarati, Gurmukhi, Odia, English): for Kannada ಕ, ಕಂ, ಕಃ, ಕಟ್ಟು, ಕಾಲ ... ಕೈ, ಕ್ಷಮೆ, ಖಡ್ಗ ... ಹುಲಿ, ಳ.
- Headings and tables stay where they are, and the entries under each heading are sorted on their own.
  Empty lines and page breaks stay in place; formatting and footnotes move with their entry.
- Ctrl+Z right after sorting brings the old order back.

## 2.4.3
- NVDA now reads whole letters of Indian scripts itself when moving with Left and Right (ಕಾ, not ಕ and then ಕಾ),
  so a letter is no longer heard as "ಕ್ಕಾ".
- Backspace inside a letter is spoken once, by the app, with only the removed sign.

## 2.4.2
- Backspace inside a letter says only the removed sign, as its vowel: "ಆ" for ಕಾ.

## 2.4.1
- Backspace inside a letter says the removed sign as its vowel, so it can be heard.

## 2.4.0
- Backspace inside a letter of several signs removes only the last sign, as Word does.
- Page turns say only "Page 2"; "Page 2 of 10" is in the title, the status bar and Where am I.
- New look: the page is a white sheet on a soft blue-grey background, with room around the text; title bar
  in the same colour on Windows 11; own icon. With high contrast on, the editor fills the window in the system
  colours.
- The arrows and Backspace read only a few letters around the cursor, not the whole page.

## 2.3.0
- Left and Right move by whole letters in Indian scripts (ಕಾ, ರ್ಯ, क्ष).
- Speech goes through its own thread: the editor never waits for the screen reader, so page turns have no
  delay (20-130 ms).
- Table cells are spoken at once (no timer).

## 2.2.0
- Ctrl+Alt+arrows move between table cells; only the focused cell is read; "blank" between cells with Left
  and Right.

## 2.1.0
- Shortcuts that do not clash with NVDA (no Ctrl+Alt keys except the table arrows).
- Tables are spoken by the app: entering, cell, leaving.

## 2.0.0
- New editor: a Word (.docx) book of 1000-2000 pages opens at once, because one page at a time is in the
  editor. Footnotes, endnotes and charts stay real Word objects; parts not changed are saved unchanged.
- Page setup in centimetres, find and replace in all pages, elements list, navigation by headings, notes,
  charts, tables and pictures.
