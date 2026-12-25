# Changelog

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
