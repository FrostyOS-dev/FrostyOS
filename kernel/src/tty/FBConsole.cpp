/*
Copyright (©) 2026  Frosty515

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "FBConsole.hpp"
#include "GraphicalTTY.hpp"
#include "TTY.hpp"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <util.h>

#include <Graphics/Colour.hpp>
#include <Graphics/Framebuffer.hpp>
#include <Graphics/VGAFont.hpp>

#include <HAL/drivers/Video/FBVideo/FBDisplay.hpp>
#include <HAL/drivers/Video/FBVideo/FBVideoDevice.hpp>

FBConsole::FBConsole() : m_display(nullptr), m_frameBuffer(nullptr), m_view(), m_bg(), m_fg(), m_cursorX(0), m_cursorY(0), m_numberOfRows(0), m_numberOfColumns(0), m_buffer(nullptr), m_wrapPending(false), m_scrollTop(0), m_scrollBottom(0), m_cursorVisible(true), m_cursorStyle(FBCursorStyle::Block), m_cursorDrawn(false), m_cursorDrawnRow(0), m_cursorDrawnCol(0), m_ownsBuffer(false), m_suspendDepth(1), m_tty(nullptr) {

}

FBConsole::FBConsole(Video::FBDisplay* display, Colour bg, Colour fg) : m_display(display), m_frameBuffer(nullptr), m_view(), m_bg(bg), m_fg(fg), m_cursorX(0), m_cursorY(0), m_numberOfRows(0), m_numberOfColumns(0), m_buffer(nullptr), m_wrapPending(false), m_scrollTop(0), m_scrollBottom(0), m_cursorVisible(true), m_cursorStyle(FBCursorStyle::Block), m_cursorDrawn(false), m_cursorDrawnRow(0), m_cursorDrawnCol(0), m_ownsBuffer(false), m_suspendDepth(1), m_tty(nullptr) {

}

FBConsole::~FBConsole() {
    if (m_display != nullptr)
        m_display->RemoveScanoutListener(this);
    if (m_ownsBuffer)
        delete[] m_buffer;
}

int FBConsole::Init() {
    if (m_display == nullptr)
        return -ENODEV;

    m_display->GetScanoutView(&m_view);
    m_frameBuffer = &m_view.fb;
    if (m_frameBuffer->baseAddr == nullptr)
        return -ENODEV;

    m_numberOfRows = m_frameBuffer->height / CHAR_HEIGHT;
    m_numberOfColumns = m_frameBuffer->width / CHAR_WIDTH;

    ResetScrollRegion();

    m_cursorX = 0;
    m_cursorY = 0;

    m_suspendDepth = 0;
    ClearScreen(m_bg);
    return 0;
}

int FBConsole::Init(Video::FBDisplay* display, Colour bg, Colour fg) {
    m_display = display;
    m_bg = bg;
    m_fg = fg;

    return Init();
}

void FBConsole::ClearScreen() {
    ClearScreen(m_bg);
}

void FBConsole::ClearScreen(Colour colour) {
    const bool draw = CanDraw();
    if (draw)
        ClearFrameBuffer(m_frameBuffer, colour);
    if (m_buffer == nullptr)
        return;
    for (size_t i = 0; i < m_numberOfRows * m_numberOfColumns; i++) {
        FBConsoleCell& c = m_buffer[i];
        c.ch = ' ';
        c.fgR = m_fg.GetR();
        c.fgG = m_fg.GetG();
        c.fgB = m_fg.GetB();
        c.bgR = colour.GetR();
        c.bgG = colour.GetG();
        c.bgB = colour.GetB();
        c.dirty = !draw;
    }
}

void FBConsole::PlotPixel(uint64_t x, uint64_t y, Colour colour) {
    if (!CanDraw())
        return;
    WriteToFrameBuffer(m_frameBuffer, x, y, colour);
}

void FBConsole::DrawRectangle(uint64_t x, uint64_t y, uint64_t width, uint64_t height, Colour colour) {
    // Draw the top and bottom lines
    for (uint64_t i = x; i < x + width; i++) {
        PlotPixel(i, y, colour);
        PlotPixel(i, y + height - 1, colour);
    }

    // Draw the left and right lines
    for (uint64_t i = y; i < y + height; i++) {
        PlotPixel(x, i, colour);
        PlotPixel(x + width - 1, i, colour);
    }
}

void FBConsole::DrawFilledRectangle(uint64_t x, uint64_t y, uint64_t width, uint64_t height, Colour colour) {
    for (uint64_t i = x; i < x + width; i++) {
        for (uint64_t j = y; j < y + height; j++) {
            PlotPixel(i, j, colour);
        }
    }
}

void FBConsole::SetBackgroundColour(Colour& colour) {
    m_bg = colour;
}

void FBConsole::SetForegroundColour(Colour& colour) {
    m_fg = colour;
}

Colour FBConsole::GetBackgroundColour() const {
    return m_bg;
}

Colour FBConsole::GetForegroundColour() const {
    return m_fg;
}

void FBConsole::PrintChar(char c) {
    switch (c) {
    case '\n':
    case '\v':
        NewLine();
        break;
    case '\b':
        Backspace();
        break;
    case '\a':
        break;
    case '\r':
        m_cursorX = 0;
        m_wrapPending = false;
        break;
    case '\t': {
        if (m_numberOfColumns == 0)
            break;
        uint64_t next = (CursorCol() + 8) & ~UINT64_C(7);
        if (next >= m_numberOfColumns)
            next = m_numberOfColumns - 1;
        m_cursorX = next * CHAR_WIDTH;
        m_wrapPending = false;
        break;
    }
    case '\f':
        BlankCells(0, m_numberOfColumns * m_numberOfRows);
        m_cursorX = 0;
        m_cursorY = 0;
        m_wrapPending = false;
        break;
    default:
        if (c >= ' ' && c < 0x7F && m_numberOfColumns > 0 && m_numberOfRows > 0) {
            if (m_wrapPending)
                NewLine();

            SetCell(CursorRow() * m_numberOfColumns + CursorCol(), c);

            if (CursorCol() + 1 >= m_numberOfColumns) // Deferred wrap
                m_wrapPending = true;
            else
                m_cursorX += CHAR_WIDTH;
        }
        break;
    }
}

void FBConsole::Backspace() {
    m_wrapPending = false;
    if (m_cursorX > 0)
        m_cursorX -= CHAR_WIDTH;
    else if (m_cursorY > 0) {
        m_cursorY -= CHAR_HEIGHT;
        m_cursorX = (m_numberOfColumns - 1) * CHAR_WIDTH;
    }
}

void FBConsole::NewLine() {
    m_cursorX = 0;
    LineFeed();
}

void FBConsole::LineFeed() {
    m_wrapPending = false;
    uint64_t row = CursorRow();
    if (row == m_scrollBottom)
        ScrollRows(m_scrollTop, m_scrollBottom, 1, true);
    else if (row + 1 < m_numberOfRows)
        m_cursorY = (row + 1) * CHAR_HEIGHT;
}

void FBConsole::ReverseLineFeed() {
    m_wrapPending = false;
    uint64_t row = CursorRow();
    if (row == m_scrollTop)
        ScrollRows(m_scrollTop, m_scrollBottom, 1, false);
    else if (row > 0)
        m_cursorY = (row - 1) * CHAR_HEIGHT;
}

void FBConsole::Scroll(uint64_t n) {
    ScrollRows(m_scrollTop, m_scrollBottom, n, true);
}

void FBConsole::ScrollDown(uint64_t n) {
    ScrollRows(m_scrollTop, m_scrollBottom, n, false);
}

bool FBConsole::SetScrollRegion(uint64_t top, uint64_t bottom) {
    if (m_numberOfRows == 0)
        return false;
    if (bottom >= m_numberOfRows)
        bottom = m_numberOfRows - 1;
    if (top >= bottom)
        return false; // must be at least 2 rows
    m_scrollTop = top;
    m_scrollBottom = bottom;
    return true;
}

uint64_t FBConsole::GetScrollTop() const {
    return m_scrollTop;
}

uint64_t FBConsole::GetScrollBottom() const {
    return m_scrollBottom;
}

void FBConsole::InsertLines(uint64_t n) {
    uint64_t row = CursorRow();
    if (row < m_scrollTop || row > m_scrollBottom)
        return;
    ScrollRows(row, m_scrollBottom, n, false);
    m_cursorX = 0;
    m_wrapPending = false;
}

void FBConsole::DeleteLines(uint64_t n) {
    uint64_t row = CursorRow();
    if (row < m_scrollTop || row > m_scrollBottom)
        return;
    ScrollRows(row, m_scrollBottom, n, true);
    m_cursorX = 0;
    m_wrapPending = false;
}

void FBConsole::InsertChars(uint64_t n) {
    if (m_buffer == nullptr || m_numberOfColumns == 0 || m_numberOfRows == 0)
        return;
    m_wrapPending = false;

    uint64_t cols = m_numberOfColumns;
    uint64_t col = CursorCol();
    uint64_t row = CursorRow();
    FBConsoleCell* line = m_buffer + row * cols;

    n = MIN(n, cols - col);
    memmove(line + col + n, line + col, (cols - col - n) * sizeof(FBConsoleCell));
    for (uint64_t i = col + n; i < cols; i++)
        line[i].dirty = true;
    BlankCells(row * cols + col, n);
}

void FBConsole::DeleteChars(uint64_t n) {
    if (m_buffer == nullptr || m_numberOfColumns == 0 || m_numberOfRows == 0)
        return;
    m_wrapPending = false;

    uint64_t cols = m_numberOfColumns;
    uint64_t col = CursorCol();
    uint64_t row = CursorRow();
    FBConsoleCell* line = m_buffer + row * cols;

    n = MIN(n, cols - col);
    uint64_t moved = cols - col - n;
    memmove(line + col, line + col + n, moved * sizeof(FBConsoleCell));
    for (uint64_t i = col; i < col + moved; i++)
        line[i].dirty = true;
    BlankCells(row * cols + cols - n, n);
}

void FBConsole::EraseChars(uint64_t n) {
    if (m_buffer == nullptr || m_numberOfColumns == 0 || m_numberOfRows == 0)
        return;
    m_wrapPending = false;

    uint64_t col = CursorCol();
    n = MIN(n, m_numberOfColumns - col);
    BlankCells(CursorRow() * m_numberOfColumns + col, n);
}

void FBConsole::SetCursor(uint64_t x, uint64_t y) {
    if (m_numberOfColumns > 0 && m_numberOfRows > 0) {
        x = MIN(x, (m_numberOfColumns - 1) * CHAR_WIDTH);
        y = MIN(y, (m_numberOfRows - 1) * CHAR_HEIGHT);
    }

    m_cursorX = x;
    m_cursorY = y;
    m_wrapPending = false;
}

void FBConsole::GetCursor(uint64_t& x, uint64_t& y) {
    x = m_cursorX;
    y = m_cursorY;
}

uint64_t FBConsole::GetNumberOfRows() {
    return m_numberOfRows;
}

uint64_t FBConsole::GetNumberOfColumns() {
    return m_numberOfColumns;
}

uint64_t FBConsole::GetWidth() {
    return m_frameBuffer->width;
}

uint64_t FBConsole::GetHeight() {
    return m_frameBuffer->height;
}

FrameBuffer* FBConsole::GetFrameBuffer() {
    return m_frameBuffer;
}

void FBConsole::CopyFrom(FBConsole* other) {
    SetCursor(other->m_cursorX, other->m_cursorY);

    size_t rows = MIN(other->m_numberOfRows, m_numberOfRows);
    size_t cols = MIN(other->m_numberOfColumns, m_numberOfColumns);

    BlankCells(0, m_numberOfRows * m_numberOfColumns);
    for (size_t r = 0; r < rows; r++) {
        for (size_t c = 0; c < cols; c++) {
            m_buffer[r * m_numberOfColumns + c] = other->m_buffer[r * other->m_numberOfColumns + c];
            m_buffer[r * m_numberOfColumns + c].dirty = true;
        }
    }

    m_cursorVisible = other->m_cursorVisible;
    m_cursorStyle = other->m_cursorStyle;
}

void FBConsole::Flush() {
    if (m_buffer == nullptr || !CanDraw())
        return;

    if (m_cursorDrawn) {
        if (m_cursorDrawnRow < m_numberOfRows && m_cursorDrawnCol < m_numberOfColumns)
            m_buffer[m_cursorDrawnRow * m_numberOfColumns + m_cursorDrawnCol].dirty = true;
        m_cursorDrawn = false;
    }

    for (uint64_t y = 0; y < m_numberOfRows; y++) {
        for (uint64_t x = 0; x < m_numberOfColumns; x++) {
            FBConsoleCell& c = m_buffer[y * m_numberOfColumns + x];
            if (!c.dirty)
                continue;
            Colour fg(c.fgR, c.fgG, c.fgB);
            Colour bg(c.bgR, c.bgG, c.bgB);
            WriteCharToFrameBuffer(m_frameBuffer, x * CHAR_WIDTH, y * CHAR_HEIGHT, fg, bg, c.ch);
            c.dirty = false;
        }
    }

    if (m_cursorVisible && m_numberOfRows > 0 && m_numberOfColumns > 0)
        DrawCursor();
}

void FBConsole::SetBuffer(FBConsoleCell* buf, size_t rows, size_t columns) {
    if (m_ownsBuffer)
        delete[] m_buffer;
    m_buffer = buf;
    m_numberOfRows = MIN(rows, m_numberOfRows);
    m_numberOfColumns = MIN(columns, m_numberOfColumns);
    BlankCells(0, m_numberOfRows * m_numberOfColumns);
    ResetScrollRegion();
}

void FBConsole::CreateBuffer() {
    if (m_ownsBuffer)
        delete[] m_buffer;
    m_numberOfRows = m_frameBuffer->height / CHAR_HEIGHT;
    m_numberOfColumns = m_frameBuffer->width / CHAR_WIDTH;

    m_buffer = new FBConsoleCell[m_numberOfRows * m_numberOfColumns];
    m_ownsBuffer = m_buffer != nullptr;
    BlankCells(0, m_numberOfRows * m_numberOfColumns);
    ResetScrollRegion();
}

void FBConsole::EraseInLine(int mode) {
    if (m_buffer == nullptr || m_numberOfRows == 0 || m_numberOfColumns == 0)
        return;

    size_t row = MIN(m_cursorY / CHAR_HEIGHT, m_numberOfRows - 1);
    size_t col = MIN(m_cursorX / CHAR_WIDTH, m_numberOfColumns - 1);
    size_t start = row * m_numberOfColumns;
    switch (mode) {
    case 0:
        BlankCells(start + col, m_numberOfColumns - col);
        break;
    case 1:
        BlankCells(start, col + 1);
        break;
    case 2:
        BlankCells(start, m_numberOfColumns);
        break;
    }
}

void FBConsole::EraseInDisplay(int mode) {
    if (m_buffer == nullptr || m_numberOfRows == 0 || m_numberOfColumns == 0)
        return;

    size_t row = MIN(m_cursorY / CHAR_HEIGHT, m_numberOfRows - 1);
    size_t col = MIN(m_cursorX / CHAR_WIDTH, m_numberOfColumns - 1);
    size_t cur = row * m_numberOfColumns + col;
    size_t total = m_numberOfRows * m_numberOfColumns;
    switch (mode) {
    case 0:
        BlankCells(cur, total - cur);
        break;
    case 1:
        BlankCells(0, cur + 1);
        break;
    case 2:
    case 3:
        BlankCells(0, total);
        break;
    }
}

void FBConsole::SetCursorVisible(bool visible) {
    m_cursorVisible = visible;
}

bool FBConsole::IsCursorVisible() const {
    return m_cursorVisible;
}

void FBConsole::SetCursorStyle(FBCursorStyle style) {
    m_cursorStyle = style;
}

FBCursorStyle FBConsole::GetCursorStyle() const {
    return m_cursorStyle;
}

bool FBConsole::IsWrapPending() const {
    return m_wrapPending;
}

void FBConsole::SetTTY(TTY* tty) {
    __atomic_store_n(&m_tty, tty, __ATOMIC_RELEASE);
}

Video::FBDisplay* FBConsole::GetDisplay() const {
    return m_display;
}

void FBConsole::Suspend() {
    TTY* tty = LockOwner();
    m_suspendDepth++;
    UnlockOwner(tty);
}

int FBConsole::Resume(const Video::ScanoutView& view) {
    const bool usable = view.fb.baseAddr != nullptr;
    const uint64_t rows = usable ? view.fb.height / CHAR_HEIGHT : 0;
    const uint64_t cols = usable ? view.fb.width / CHAR_WIDTH : 0;

    FBConsoleCell* fresh = (rows > 0 && cols > 0) ? new FBConsoleCell[rows * cols] : nullptr;
    FBConsoleCell* toFree = nullptr;

    TTY* tty = LockOwner();

    if (m_suspendDepth > 0)
        m_suspendDepth--;

    if (!usable) {
        UnlockOwner(tty);
        return -ENODEV;
    }

    const uint64_t oldRows = m_numberOfRows;
    const uint64_t oldCols = m_numberOfColumns;

    m_view = view;
    m_frameBuffer = &m_view.fb;

    if (rows == 0 || cols == 0) {
        m_numberOfRows = 0;
        m_numberOfColumns = 0;
        m_cursorX = 0;
        m_cursorY = 0;
        m_wrapPending = false;
        m_cursorDrawn = false;
        ResetScrollRegion();
        toFree = fresh;
    } else if (m_buffer != nullptr && rows == oldRows && cols == oldCols) {
        for (uint64_t i = 0; i < rows * cols; i++)
            m_buffer[i].dirty = true;
        m_cursorDrawn = false;
        toFree = fresh;
    } else if (fresh != nullptr) {
        FBConsoleCell* old = m_buffer;
        const bool ownedOld = m_ownsBuffer;
        Reflow(fresh, rows, cols);
        m_ownsBuffer = true;
        if (ownedOld)
            toFree = old;
    } else if (m_buffer != nullptr)
        Reflow(m_buffer, MIN(rows, oldRows), MIN(cols, oldCols));

    const bool resized = m_numberOfRows != oldRows || m_numberOfColumns != oldCols;

    if (CanDraw()) {
        ClearMargins();
        Flush();
    }

    UnlockOwner(tty);

    delete[] toFree;
    if (tty != nullptr && resized)
        tty->NotifySizeChanged();
    return ESUCCESS;
}

bool FBConsole::IsAttached() const {
    return m_frameBuffer != nullptr && m_frameBuffer->baseAddr != nullptr;
}

void FBConsole::PanicTakeover() {
    m_suspendDepth = 0;
    if (m_buffer == nullptr || !CanDraw())
        return;
    for (uint64_t i = 0; i < m_numberOfRows * m_numberOfColumns; i++)
        m_buffer[i].dirty = true;
    m_cursorDrawn = false;
    ClearMargins();
    Flush();
}

void FBConsole::ScanoutSuspend(Video::FBDisplay*) {
    Suspend();
}

void FBConsole::ScanoutResume(Video::FBDisplay*, const Video::ScanoutView& view) {
    Resume(view);
}

void FBConsole::SetCell(size_t i, char c) {
    if (m_buffer == nullptr || i >= m_numberOfRows * m_numberOfColumns)
        return;

    FBConsoleCell& cell = m_buffer[i];
    cell.ch = c;
    cell.fgR = m_fg.GetR();
    cell.fgG = m_fg.GetG();
    cell.fgB = m_fg.GetB();
    cell.bgR = m_bg.GetR();
    cell.bgG = m_bg.GetG();
    cell.bgB = m_bg.GetB();
    cell.dirty = true;
}

void FBConsole::BlankCells(size_t start, size_t count) {
    for (size_t i = 0; i < count; i++)
        SetCell(start + i, ' ');
}

void FBConsole::MakeBlank(FBConsoleCell& cell) const {
    cell.ch = ' ';
    cell.fgR = m_fg.GetR();
    cell.fgG = m_fg.GetG();
    cell.fgB = m_fg.GetB();
    cell.bgR = m_bg.GetR();
    cell.bgG = m_bg.GetG();
    cell.bgB = m_bg.GetB();
    cell.dirty = true;
}

void FBConsole::Reflow(FBConsoleCell* dst, uint64_t dstRows, uint64_t dstCols) {
    const uint64_t srcRows = m_numberOfRows;
    const uint64_t srcCols = m_numberOfColumns;
    const uint64_t curRow = CursorRow();
    const uint64_t curCol = CursorCol();

    const uint64_t skip = curRow >= dstRows ? curRow - dstRows + 1 : 0;
    const uint64_t copyRows = (m_buffer != nullptr && srcRows > skip) ? MIN(dstRows, srcRows - skip) : 0;
    const uint64_t copyCols = MIN(dstCols, srcCols);

    for (uint64_t r = 0; r < copyRows; r++) {
        FBConsoleCell* d = dst + r * dstCols;
        const FBConsoleCell* s = m_buffer + (r + skip) * srcCols;
        memmove(d, s, copyCols * sizeof(FBConsoleCell));
        for (uint64_t c = 0; c < copyCols; c++)
            d[c].dirty = true;
        for (uint64_t c = copyCols; c < dstCols; c++)
            MakeBlank(d[c]);
    }
    for (uint64_t i = copyRows * dstCols; i < dstRows * dstCols; i++)
        MakeBlank(dst[i]);

    m_buffer = dst;
    m_numberOfRows = dstRows;
    m_numberOfColumns = dstCols;

    m_cursorY = MIN(curRow - skip, dstRows - 1) * CHAR_HEIGHT;
    m_cursorX = MIN(curCol, dstCols - 1) * CHAR_WIDTH;
    m_wrapPending = false;
    m_cursorDrawn = false;
    ResetScrollRegion();
}

bool FBConsole::CanDraw() const {
    return m_suspendDepth == 0 && m_frameBuffer != nullptr && m_frameBuffer->baseAddr != nullptr;
}

void FBConsole::ClearMargins() {
    const uint64_t w = m_frameBuffer->width;
    const uint64_t h = m_frameBuffer->height;
    const uint64_t gridW = MIN(m_numberOfColumns * CHAR_WIDTH, w);
    const uint64_t gridH = MIN(m_numberOfRows * CHAR_HEIGHT, h);
    DrawFilledRectangle(gridW, 0, w - gridW, h, m_bg); // right strip
    DrawFilledRectangle(0, gridH, gridW, h - gridH, m_bg); // bottom strip
}

TTY* FBConsole::LockOwner() {
    TTY* tty = __atomic_load_n(&m_tty, __ATOMIC_ACQUIRE);
    if (tty != nullptr)
        tty->Lock(TTYStream::OUT);
    return tty;
}

void FBConsole::UnlockOwner(TTY* tty) {
    if (tty != nullptr)
        tty->Unlock(TTYStream::OUT);
}

void FBConsole::ScrollRows(uint64_t top, uint64_t bottom, uint64_t n, bool up) {
    if (m_buffer == nullptr || n == 0 || m_numberOfColumns == 0 || bottom >= m_numberOfRows || top > bottom)
        return;

    uint64_t cols = m_numberOfColumns;
    uint64_t height = bottom - top + 1;
    if (n > height)
        n = height;
    uint64_t moved = height - n;
    FBConsoleCell* base = m_buffer + top * cols;

    if (up) {
        memmove(base, base + n * cols, moved * cols * sizeof(FBConsoleCell));
        for (uint64_t i = 0; i < moved * cols; i++)
            base[i].dirty = true;
        BlankCells((top + moved) * cols, n * cols);
    } else {
        memmove(base + n * cols, base, moved * cols * sizeof(FBConsoleCell));
        for (uint64_t i = n * cols; i < height * cols; i++)
            base[i].dirty = true;
        BlankCells(top * cols, n * cols);
    }
}

void FBConsole::ResetScrollRegion() {
    m_scrollTop = 0;
    m_scrollBottom = m_numberOfRows > 0 ? m_numberOfRows - 1 : 0;
}

uint64_t FBConsole::CursorRow() const {
    return m_numberOfRows > 0 ? MIN(m_cursorY / CHAR_HEIGHT, m_numberOfRows - 1) : 0;
}

uint64_t FBConsole::CursorCol() const {
    return m_numberOfColumns > 0 ? MIN(m_cursorX / CHAR_WIDTH, m_numberOfColumns - 1) : 0;
}

void FBConsole::DrawCursor() {
    uint64_t row = CursorRow();
    uint64_t col = CursorCol();
    FBConsoleCell& cell = m_buffer[row * m_numberOfColumns + col];
    Colour fg(cell.fgR, cell.fgG, cell.fgB);
    Colour bg(cell.bgR, cell.bgG, cell.bgB);
    const uint64_t px = col * CHAR_WIDTH;
    const uint64_t py = row * CHAR_HEIGHT;

    if (m_cursorStyle == FBCursorStyle::Block) {
        bool same = cell.fgR == cell.bgR && cell.fgG == cell.bgG && cell.fgB == cell.bgB;
        Colour cursorBg = same ? Colour(0xAA, 0xAA, 0xAA) : fg; // black-on-black would be invisible
        WriteCharToFrameBuffer(m_frameBuffer, px, py, bg, cursorBg, cell.ch);
    } else {
        WriteCharToFrameBuffer(m_frameBuffer, px, py, fg, bg, cell.ch);
        if (m_cursorStyle == FBCursorStyle::Underline) {
            for (uint64_t y = CHAR_HEIGHT - 2; y < CHAR_HEIGHT; y++)
                for (uint64_t x = 0; x < CHAR_WIDTH; x++)
                    PlotPixel(px + x, py + y, fg);
        } else {
            for (uint64_t y = 0; y < CHAR_HEIGHT; y++)
                for (uint64_t x = 0; x < 2; x++)
                    PlotPixel(px + x, py + y, fg);
        }
    }

    m_cursorDrawn = true;
    m_cursorDrawnRow = row;
    m_cursorDrawnCol = col;
}


FBConsole* g_KFBConsole = nullptr;

FBConsole KEarlyFBConsole;
Video::FBDisplay KEarlyFBDisplay(UINT64_MAX);
Video::FBVideoDevice KEarlyFBDevice;

#define EARLY_MAX_WIDTH 1024
#define EARLY_MAX_HEIGHT 768

FBConsoleCell KEarlyFBBuffer[(EARLY_MAX_WIDTH / CHAR_WIDTH) * (EARLY_MAX_HEIGHT / CHAR_HEIGHT)];

extern Colour g_KBackgroundColour;
extern Colour g_KForegroundColour;

int FBConsole_EarlyInit(FrameBuffer* fb) {
    int rc = KEarlyFBDisplay.SetFrameBuffer(fb);
    if (rc < 0)
        return rc;
    KEarlyFBDevice.SetDisplay(&KEarlyFBDisplay);
    rc = KEarlyFBDevice.Init();
    if (rc < 0)
        return rc;

    rc = KEarlyFBConsole.Init(&KEarlyFBDisplay, g_KBackgroundColour, g_KForegroundColour);
    if (rc < 0)
        return rc;
    
    KEarlyFBConsole.SetBuffer(KEarlyFBBuffer, (EARLY_MAX_HEIGHT / CHAR_HEIGHT), (EARLY_MAX_WIDTH / CHAR_WIDTH));
    
    g_KFBConsole = &KEarlyFBConsole;

    return 0;
}

int FBConsole_FullInit(Video::FBDisplay* display) {
    if (display == nullptr)
        return -EINVAL;

    Video::ScanoutView view;
    display->GetScanoutView(&view);
    if (view.fb.baseAddr == nullptr)
        return -ENODEV;

    FBConsole* console = new FBConsole(display, g_KBackgroundColour, g_KForegroundColour);
    if (console == nullptr)
        return -ENOMEM;

    int rc = display->AddScanoutListener(console);
    if (rc < 0) {
        delete console;
        return rc;
    }

    if (!console->IsAttached()) {
        delete console;
        return -ENODEV;
    }

    GraphicalTTY* tty = (g_KTTY != nullptr && g_KTTY->GetType() == TTYType::Graphical) ? static_cast<GraphicalTTY*>(g_KTTY) : nullptr;
    if (tty == nullptr) {
        g_KFBConsole = console;
        return 0;
    }

    console->SetTTY(tty);

    tty->Lock(TTYStream::OUT);
    FBConsole* old = tty->GetConsole();
    if (old != nullptr)
        console->CopyFrom(old);
    console->Flush();
    tty->SetConsoleLocked(console);
    g_KFBConsole = console;
    tty->Unlock(TTYStream::OUT);

    if (old != nullptr && old != console)
        old->SetTTY(nullptr);
    return 0;
}

Video::FBDisplay* FBConsole_GetEarlyDisplay() {
    return KEarlyFBDisplay.GetFrameBuffer() != nullptr ? &KEarlyFBDisplay : nullptr;
}
