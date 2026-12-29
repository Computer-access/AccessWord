// The table of contents of a Word document, and places in a document that links lead to.
#pragma once
#include <string>

#include "model.h"

namespace toc {

struct Range { int from = -1, to = -1; };        // paragraphs of the table, without its title; to is the one after it
Range Find(const Document& d);
int Headings(const Document& d, const Range& but);  // how many headings of level 1 to 3 it would have
// Puts a table before the block, on this page, or in place of the one that is there, and gives the headings the marks its links lead to.
// Pages behind it move along with their paragraphs. The numbers of the pages are written by Number.
Range Put(Document& d, int block, int page, bool title);
int Number(Document& d, const Range& at);        // how many numbers were not right
int BlockOfMark(const Document& d, const std::wstring& name);  // the paragraph or table with this bookmark, -1

}  // namespace toc
