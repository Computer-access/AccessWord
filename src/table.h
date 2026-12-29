// Merged cells of a table. The model keeps every row as a full row of the table's grid: a cell
// that spans three columns is followed by two "covered" cells, which are empty and not saved.
// So a column number means the same in every row, in the editor too. A cell merged with the one
// above it is a cell of its own in the file (w:vMerge) and is empty as well.
#pragma once
#include <string>
#include <vector>

#include "model.h"

struct CellRegion {
    int r1 = 0, c1 = 0, r2 = 0, c2 = 0;  // from 0, the ends included
    bool Merged() const { return r2 > r1 || c2 > c1; }
    bool Has(int r, int c) const { return r >= r1 && r <= r2 && c >= c1 && c <= c2; }
    bool operator==(const CellRegion& o) const { return r1 == o.r1 && c1 == o.c1 && r2 == o.r2 && c2 == o.c2; }
};

// After reading a file: rows get their covered cells, and columns of the grid where no cell of
// any row starts (Word keeps many of them) go away.
void NormalizeGrid(Table& t);
bool RowHasProps(const Table& t, int r);
CellRegion RegionAt(const Table& t, int r, int c);  // the merged cell that r, c is part of, or the cell alone
std::vector<std::vector<CellRegion>> AllRegions(const Table& t);  // the same for every cell of the model
// The region with all of every merged cell it touches.
CellRegion WholeRegion(const Table& t, CellRegion g);
// One cell of the region; its text is the text of all the cells. False when it cannot be done.
bool MergeRegion(Table& t, CellRegion g, int textWidth);
// Cells again in place of a merged cell; the text stays in the first one.
bool SplitRegion(Table& t, int r, int c, int textWidth);
// A new row before row `at` (at the end: at = number of rows), with the look of row `like`.
void InsertTableRow(Table& t, int at, int like, int textWidth);
void InsertTableColumn(Table& t, int at, int like, int textWidth);
// Rows and columns from .. to, both included. A merged cell that goes on past them stays, with its text.
void DeleteTableRows(Table& t, int from, int to);
void DeleteTableColumns(Table& t, int from, int to, int textWidth);
// Text was typed in a cell that is not shown (covered, or merged with the one above): it
// becomes a cell of its own, so nothing typed is lost.
void ShowHiddenCell(Table& t, int r, int c, int textWidth);
