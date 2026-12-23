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

#ifndef _TTY_FBCONSOLE_HPP
#define _TTY_FBCONSOLE_HPP

#include <stdint.h>

#include <Graphics/Colour.hpp>
#include <Graphics/Framebuffer.hpp>

#include <HAL/drivers/Video/FBVideo/FBDisplay.hpp>

struct FBConsoleCell {
    char ch;
    uint8_t fgR, fgG, fgB;
    uint8_t bgR, bgG, bgB;
    bool dirty;
};

enum class FBCursorStyle : uint8_t {
    Block,
    Underline,
    Bar
};

class TTY;

class FBConsole final : public Video::ScanoutListener {
public:
    FBConsole();
    FBConsole(Video::FBDisplay* display, Colour bg, Colour fg);
    ~FBConsole();

    int Init();
    int Init(Video::FBDisplay* display, Colour bg, Colour fg);

    void ClearScreen();
    void ClearScreen(Colour colour);

    void PlotPixel(uint64_t x, uint64_t y, Colour colour);
    void DrawRectangle(uint64_t x, uint64_t y, uint64_t width, uint64_t height, Colour colour);
    void DrawFilledRectangle(uint64_t x, uint64_t y, uint64_t width, uint64_t height, Colour colour);

    void SetBackgroundColour(Colour& colour);
    void SetForegroundColour(Colour& colour);

    Colour GetBackgroundColour() const;
    Colour GetForegroundColour() const;

    void PrintChar(char c);
    
    void Backspace();
    void NewLine();

    void LineFeed();
    void ReverseLineFeed();
    void Scroll(uint64_t n);
    void ScrollDown(uint64_t n);
    bool SetScrollRegion(uint64_t top, uint64_t bottom);
    uint64_t GetScrollTop() const;
    uint64_t GetScrollBottom() const;

    void InsertLines(uint64_t n);
    void DeleteLines(uint64_t n);
    void InsertChars(uint64_t n);
    void DeleteChars(uint64_t n);
    void EraseChars(uint64_t n);

    void SetCursor(uint64_t x, uint64_t y);
    void GetCursor(uint64_t& x, uint64_t& y);

    uint64_t GetNumberOfRows();
    uint64_t GetNumberOfColumns();

    uint64_t GetWidth();
    uint64_t GetHeight();

    FrameBuffer* GetFrameBuffer();

    void CopyFrom(FBConsole* other); // copy cursor position and buffer contents

    void Flush();

    void SetBuffer(FBConsoleCell* buf, size_t rows, size_t columns); // set the buffer, and set the screen size to the requested
    void CreateBuffer(); // Create a buffer that is the appropriate size for the display dimensions

    void EraseInLine(int mode); // 0 = cursor to end, 1 = start to cursor, 2 = whole line
    void EraseInDisplay(int mode); // 0 = cursor to end, 1 = start to cursor, 2/3 = whole screen

    void SetCursorVisible(bool visible);
    bool IsCursorVisible() const;
    void SetCursorStyle(FBCursorStyle style);
    FBCursorStyle GetCursorStyle() const;

    bool IsWrapPending() const;

    void SetTTY(TTY* tty);
    Video::FBDisplay* GetDisplay() const;

    void Suspend();
    int Resume(const Video::ScanoutView& view);
    bool IsAttached() const;

    void PanicTakeover();

    void ScanoutSuspend(Video::FBDisplay* display) override;
    void ScanoutResume(Video::FBDisplay* display, const Video::ScanoutView& view) override;

private:
    void SetCell(size_t index, char c);
    void BlankCells(size_t start, size_t count);
    void MakeBlank(FBConsoleCell& cell) const;
    void Reflow(FBConsoleCell* dst, uint64_t dstRows, uint64_t dstCols);

    bool CanDraw() const;
    void ClearMargins();
    TTY* LockOwner();
    void UnlockOwner(TTY* tty);

    void ScrollRows(uint64_t top, uint64_t bottom, uint64_t n, bool up);
    void ResetScrollRegion();
    uint64_t CursorRow() const;
    uint64_t CursorCol() const;

    void DrawCursor();

    Video::FBDisplay* m_display;
    FrameBuffer* m_frameBuffer;
    Video::ScanoutView m_view;
    Colour m_bg;
    Colour m_fg;

    uint64_t m_cursorX;
    uint64_t m_cursorY;
    uint64_t m_numberOfRows;
    uint64_t m_numberOfColumns;

    FBConsoleCell* m_buffer;
    bool m_wrapPending;
    uint64_t m_scrollTop;
    uint64_t m_scrollBottom;

    bool m_cursorVisible;
    FBCursorStyle m_cursorStyle;
    bool m_cursorDrawn;
    uint64_t m_cursorDrawnRow;
    uint64_t m_cursorDrawnCol;

    bool m_ownsBuffer;
    uint32_t m_suspendDepth;
    TTY* m_tty;
};

extern FBConsole* g_KFBConsole;

int FBConsole_EarlyInit(FrameBuffer* fb);
int FBConsole_FullInit(Video::FBDisplay* display);
Video::FBDisplay* FBConsole_GetEarlyDisplay();

#endif /* _TTY_FBCONSOLE_HPP */