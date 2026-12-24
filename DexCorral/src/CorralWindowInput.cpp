/**
 * DexCorral - a free and open source Windows desktop icon organizer
 * Copyright (C) 2026 Gunter Heiss
 *
 * For more information see: https://dexcorral.com
 * The DexCorral project is hosted on GitHub: https://github.com/guHe330/DexCorral
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * CorralWindowInput.cpp - Mouse/keyboard handling, resize, drag-drop, and file operations
 *
 * Implements mouse event handling (clicks, drag-drop, hover effects), keyboard navigation,
 * window resizing and snapping, file operations (copy, cut, paste, delete), and scrollbar
 * management. Integrates with the Explorer hook for proper interaction with hidden desktop icons.
 */

#include "CorralWindow.h"
#include "App.h"
#include "DesktopIcons.h"
#include "IconUtils.h"
#include "LayoutMath.h"
#include "ExtensionList.h"
#include "Strings.h"
#include <windowsx.h>
#include <shellapi.h>
#include <ShlObj.h>
#include <shobjidl.h>
#include <algorithm>
#include <Shlwapi.h>
#include <commctrl.h>
#include <cmath>
#include <stdio.h>

// ============================================================================
// Drag-drop logging (writes to %APPDATA%/DexCorral/CorralDrop.log)
// Gated by the DebugLogging config flag like every other log file.
// ============================================================================

static void LogCorralDrop(const wchar_t *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    HookBridge::WriteDebugLog(L"CorralDrop.log", fmt, args);
    va_end(args);
}

// ============================================================================
// Scrollbar support
// ============================================================================

bool CorralWindow::NeedsScrollbar() const
{
    return contentHeight > GetVisibleHeight();
}

int CorralWindow::GetVisibleHeight() const
{
    RECT rect;
    GetClientRect(hwnd, &rect);
    return rect.bottom;
}

RECT CorralWindow::GetScrollbarTrackRect() const
{
    RECT rect;
    GetClientRect(hwnd, &rect);
    return {
        rect.right - Dpi(SCROLLBAR_WIDTH) - Dpi(SCROLLBAR_MARGIN),
        GetIconAreaTop() + Dpi(SCROLLBAR_MARGIN),
        rect.right - Dpi(SCROLLBAR_MARGIN),
        rect.bottom - Dpi(SCROLLBAR_MARGIN)};
}

RECT CorralWindow::GetScrollbarThumbRect() const
{
    if (!NeedsScrollbar())
        return {0, 0, 0, 0};

    RECT track = GetScrollbarTrackRect();
    int trackHeight = track.bottom - track.top;
    int visibleHeight = GetVisibleHeight();

    // When hovered, adjust for arrow buttons
    int arrowSize = isScrollbarHovered ? Dpi(SCROLLBAR_ARROW_SIZE) : 0;
    int effectiveTrackTop = track.top + arrowSize;
    int effectiveTrackHeight = trackHeight - 2 * arrowSize;

    // Thumb size proportional to visible/content ratio
    int thumbHeight = (std::max)(Dpi(SCROLLBAR_MIN_THUMB),
                                 (int)((float)visibleHeight / contentHeight * effectiveTrackHeight));

    // Thumb position based on scroll position
    int scrollRange = contentHeight - visibleHeight;
    int thumbRange = effectiveTrackHeight - thumbHeight;
    int thumbTop = effectiveTrackTop;
    if (scrollRange > 0)
    {
        thumbTop = effectiveTrackTop + (int)((float)scrollPosition / scrollRange * thumbRange);
    }

    return {
        track.left,
        thumbTop,
        track.right,
        thumbTop + thumbHeight};
}

bool CorralWindow::HitTestScrollbar(int x, int y) const
{
    if (!NeedsScrollbar())
        return false;
    RECT track = GetScrollbarTrackRect();
    POINT pt = {x, y};
    return PtInRect(&track, pt) != FALSE;
}

bool CorralWindow::HitTestScrollbarThumb(int x, int y) const
{
    if (!NeedsScrollbar())
        return false;
    RECT thumb = GetScrollbarThumbRect();
    POINT pt = {x, y};
    return PtInRect(&thumb, pt) != FALSE;
}

void CorralWindow::OnMouseWheel(int delta)
{
    // Only scroll if content exceeds visible area, and not content a rolled-up
    // Corral does not show
    if (!NeedsScrollbar() || (config.IsRolledUp && !isHoverExpanded))
        return;

    // Scroll proportionally - multiply first to avoid integer truncation for small deltas
    // (precision touchpads send small incremental deltas like 6, 20, etc. instead of 120)
    int scrollAmount = delta * iconSpacingY / WHEEL_DELTA;
    scrollPosition -= scrollAmount;
    ClampScrollPosition();
    UpdateLayeredContent();
    RepositionHiddenIconsSoon();
}

void CorralWindow::StartScrollbarDrag(int y)
{
    isDraggingScrollbar = true;
    scrollbarDragStartY = y;
    scrollbarDragStartPos = scrollPosition;
    SetCapture(hwnd);
}

void CorralWindow::DoScrollbarDrag(int y)
{
    if (!isDraggingScrollbar)
        return;

    RECT track = GetScrollbarTrackRect();
    int trackHeight = track.bottom - track.top;
    int visibleHeight = GetVisibleHeight();

    // Adjust for arrow buttons when hovered
    int arrowSize = isScrollbarHovered ? Dpi(SCROLLBAR_ARROW_SIZE) : 0;
    int effectiveTrackHeight = trackHeight - 2 * arrowSize;

    int thumbHeight = (std::max)(Dpi(SCROLLBAR_MIN_THUMB),
                                 (int)((float)visibleHeight / contentHeight * effectiveTrackHeight));
    int thumbRange = effectiveTrackHeight - thumbHeight;
    int scrollRange = contentHeight - visibleHeight;

    if (thumbRange > 0 && scrollRange > 0)
    {
        int deltaY = y - scrollbarDragStartY;
        int newScrollPos = scrollbarDragStartPos + (int)((float)deltaY / thumbRange * scrollRange);
        scrollPosition = newScrollPos;
        ClampScrollPosition();
        UpdateLayeredContent();
    }
}

void CorralWindow::EndScrollbarDrag()
{
    if (isDraggingScrollbar)
    {
        isDraggingScrollbar = false;
        ReleaseCapture();
        RepositionHiddenIconsSoon();
    }
}

void CorralWindow::RepositionHiddenIconsSoon()
{
    KillTimer(hwnd, SCROLL_REPOSITION_TIMER_ID);
    SetTimer(hwnd, SCROLL_REPOSITION_TIMER_ID, SCROLL_REPOSITION_DEBOUNCE_MS, nullptr);
}

void CorralWindow::ClampScrollPosition()
{
    int maxScroll = contentHeight - GetVisibleHeight();
    if (maxScroll < 0)
        maxScroll = 0;
    if (scrollPosition < 0)
        scrollPosition = 0;
    if (scrollPosition > maxScroll)
        scrollPosition = maxScroll;
}

// ============================================================================
// Resize support
// ============================================================================

int CorralWindow::HitTestResize(int x, int y)
{
    RECT rect;
    GetClientRect(hwnd, &rect);

    bool nearLeft = (x <= Dpi(RESIZE_BORDER));
    bool nearRight = (x >= rect.right - Dpi(RESIZE_BORDER));
    bool nearTop = (y <= Dpi(RESIZE_BORDER) && y > 0); // Don't conflict with title bar at y=0
    bool nearBottom = (y >= rect.bottom - Dpi(RESIZE_BORDER));

    // Wider band for corners: intersecting two RESIZE_BORDER strips leaves a 6x6
    // target. Bottom corners grow both ways to match the drawn grip; top corners
    // grow horizontally only, or they'd eat into the tab strip.
    bool cornerLeft = (x <= Dpi(RESIZE_CORNER));
    bool cornerRight = (x >= rect.right - Dpi(RESIZE_CORNER));
    bool cornerTop = nearTop;
    bool cornerBottom = (y >= rect.bottom - Dpi(RESIZE_CORNER));

    // When rolled up (minimized), disable resizing completely
    if (config.IsRolledUp)
    {
        return 0;
    }

    // Corners first (they take priority)
    if (cornerLeft && cornerTop)
        return HTTOPLEFT;
    if (cornerRight && cornerTop)
        return HTTOPRIGHT;
    if (cornerLeft && cornerBottom)
        return HTBOTTOMLEFT;
    if (cornerRight && cornerBottom)
        return HTBOTTOMRIGHT;

    // Then edges
    if (nearLeft)
        return HTLEFT;
    if (nearRight)
        return HTRIGHT;
    if (nearTop)
        return HTTOP;
    if (nearBottom)
        return HTBOTTOM;

    return 0;
}

int CorralWindow::HitTestResizeAllowingTabs(int x, int y)
{
    int hit = HitTestResize(x, y);
    if (hit == HTTOP && HitTestTab(x, y) >= 0)
        return 0; // The tab owns these pixels
    if (hit && HitTestTabGrip(x, y) >= 0)
        return 0; // The first tab's reorder grip reaches the left edge; the cursor shows a move there
    return hit;
}

bool CorralWindow::PastDragThreshold(POINT start, int screenX, int screenY)
{
    // Latches: once the drag has begun, the pointer may come back to the start
    if (!dragMoved)
        dragMoved = abs(screenX - start.x) > GetSystemMetrics(SM_CXDRAG) ||
                    abs(screenY - start.y) > GetSystemMetrics(SM_CYDRAG);
    return dragMoved;
}

void CorralWindow::StartResize(int hitTest, int x, int y)
{
    isResizing = true;
    dragMoved = false;
    resizeMode = hitTest;
    GetCursorPos(&resizeStart);
    GetWindowRect(hwnd, &resizeStartRect);
    if (App::GetInstance())
    {
        App::GetInstance()->CacheDesktopIconPositions();
        App::GetInstance()->BeginMoveUndo(this);
    }
    SetCapture(hwnd);
    StartCursorTracking();
}

void CorralWindow::DoResize(int screenX, int screenY)
{
    if (!isResizing || !PastDragThreshold(resizeStart, screenX, screenY))
        return;

    int dx = screenX - resizeStart.x;
    int dy = screenY - resizeStart.y;

    int newLeft = resizeStartRect.left;
    int newTop = resizeStartRect.top;
    int newWidth = resizeStartRect.right - resizeStartRect.left;
    int newHeight = resizeStartRect.bottom - resizeStartRect.top;

    // Handle horizontal resizing
    if (resizeMode == HTLEFT || resizeMode == HTTOPLEFT || resizeMode == HTBOTTOMLEFT)
    {
        newLeft += dx;
        newWidth -= dx;
    }
    if (resizeMode == HTRIGHT || resizeMode == HTTOPRIGHT || resizeMode == HTBOTTOMRIGHT)
    {
        newWidth += dx;
    }

    // Handle vertical resizing
    if (resizeMode == HTTOP || resizeMode == HTTOPLEFT || resizeMode == HTTOPRIGHT)
    {
        newTop += dy;
        newHeight -= dy;
    }
    if (resizeMode == HTBOTTOM || resizeMode == HTBOTTOMLEFT || resizeMode == HTBOTTOMRIGHT)
    {
        newHeight += dy;
    }

    // Minimum size constraints (logical, so the header still fits at high DPI;
    // never below a tall Details column header)
    const int minWidth = Dpi(100), minHeight = (std::max)(Dpi(80), GetIconAreaTop() + Dpi(8));
    if (newWidth < minWidth)
    {
        if (resizeMode == HTLEFT || resizeMode == HTTOPLEFT || resizeMode == HTBOTTOMLEFT)
        {
            newLeft = resizeStartRect.right - minWidth;
        }
        newWidth = minWidth;
    }
    if (newHeight < minHeight)
    {
        if (resizeMode == HTTOP || resizeMode == HTTOPLEFT || resizeMode == HTTOPRIGHT)
        {
            newTop = resizeStartRect.bottom - minHeight;
        }
        newHeight = minHeight;
    }

    // Apply snap to resize unless Shift is held
    const bool snap = !(GetKeyState(VK_SHIFT) & 0x8000);
    if (snap)
    {
        ApplyResizeSnap(newLeft, newTop, newWidth, newHeight, resizeMode);
    }

    SetWindowPos(hwnd, nullptr, newLeft, newTop, newWidth, newHeight,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateSnapGuides(!snap);
}

void CorralWindow::EndResize()
{
    if (isResizing)
    {
        isResizing = false;
        UpdateSnapGuides(true);
        StopCursorTracking();
        ReleaseCapture();
        SyncConfigFromWindow(dragMoved);
        CalculateIconLayout();
        UpdateLayeredContent();
        if (App::GetInstance())
        {
            // Push desktop icons that may now be under the resized corral
            App::GetInstance()->CacheDesktopIconPositions();
            App::GetInstance()->PushDesktopIconsFromCorrals();
            App::GetInstance()->CommitMoveUndo(this, dragMoved);
            App::GetInstance()->InvalidateDesktopIconCache();
            App::GetInstance()->SaveConfig();
        }
    }
}

void CorralWindow::DoWindowDrag(int screenX, int screenY)
{
    if (!isDragging || !PastDragThreshold(dragStart, screenX, screenY))
        return;

    // Crossing to a monitor with another DPI resizes the window mid-drag (OnDpiChanged),
    // so snap with the current size and scale the grab offset along with it.
    RECT current;
    GetWindowRect(hwnd, &current);
    int width = current.right - current.left;
    int height = current.bottom - current.top;
    // Width is the scale: a roll-up animation changes only the height.
    int startWidth = dragStartRect.right - dragStartRect.left;
    int grabX = dragStart.x - dragStartRect.left;
    int grabY = dragStart.y - dragStartRect.top;
    if (startWidth > 0)
    {
        grabX = MulDiv(grabX, width, startWidth);
        grabY = MulDiv(grabY, width, startWidth);
    }
    int newLeft = screenX - grabX;
    int newTop = screenY - grabY;

    // Apply snap unless Shift is held
    const bool snap = !(GetKeyState(VK_SHIFT) & 0x8000);
    if (snap)
    {
        ApplySnap(newLeft, newTop, width, height);
    }

    SetWindowPos(hwnd, nullptr, newLeft, newTop, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateSnapGuides(!snap);

    // Push desktop icons out of the way
    if (App::GetInstance())
    {
        App::GetInstance()->PushDesktopIconsFromCorrals();
    }
}

// ============================================================================
// Cursor tracking
// ============================================================================

void CorralWindow::StartCursorTracking()
{
    if (isTrackingCursor)
        return;
    GetCursorPos(&lastTrackedCursor);
    if (SetTimer(hwnd, CURSOR_TRACK_TIMER_ID, CURSOR_TRACK_INTERVAL, nullptr))
        isTrackingCursor = true;
}

void CorralWindow::StopCursorTracking()
{
    if (!isTrackingCursor)
        return;
    KillTimer(hwnd, CURSOR_TRACK_TIMER_ID);
    isTrackingCursor = false;
}

void CorralWindow::OnCursorTrackTimer()
{
    // Geometry operations only — icon and tab drags need a pointer that is over the
    // corral, so polling one that has left the frame tells them nothing.
    if (!isResizing && !isResizingColumn && !isDragging)
    {
        StopCursorTracking();
        return;
    }

    // GetAsyncKeyState, not GetKeyState: the latter reflects the last message pulled
    // from the queue, and the point of this timer is that they stopped arriving.
    if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000))
    {
        EndCapturedOperationWithoutDrop(); // Released off-window; no WM_LBUTTONUP coming
        return;
    }

    POINT pt;
    if (!GetCursorPos(&pt))
        return;
    if (pt.x == lastTrackedCursor.x && pt.y == lastTrackedCursor.y)
        return; // Idle — don't re-run snapping and icon pushing for nothing
    lastTrackedCursor = pt;

    if (isResizing)
    {
        DoResize(pt.x, pt.y);
    }
    else if (isResizingColumn)
    {
        POINT client = pt;
        ScreenToClient(hwnd, &client);
        DoColumnResize(client.x);
    }
    else if (isDragging)
    {
        DoWindowDrag(pt.x, pt.y);
    }
}

// ============================================================================
// Details-view column resize
// ============================================================================

void CorralWindow::StartColumnResize(int columnIndex, int x)
{
    auto cols = GetDetailsColumns();
    if (columnIndex < 0 || columnIndex >= (int)cols.size())
        return;
    isResizingColumn = true;
    resizeColumnIndex = columnIndex;
    resizeColStartX = x;
    resizeColStartWidth = cols[columnIndex].right - cols[columnIndex].left; // device px
    StartCursorTracking();
    SetCapture(hwnd);
}

void CorralWindow::DoColumnResize(int x)
{
    if (!isResizingColumn)
        return;

    CorralTabConfig &tab = GetActiveTab();

    int dpi = hwnd ? (int)GetDpiForWindow(hwnd) : 96;
    if (dpi <= 0)
        dpi = 96;

    // Seed all four widths (logical px) from current geometry on first adjustment.
    if ((int)tab.DetailsColumnWidths.size() < 4)
    {
        auto cols = GetDetailsColumns();
        tab.DetailsColumnWidths.assign(4, DETAILS_MIN_COL_WIDTH);
        for (int i = 0; i < 4 && i < (int)cols.size(); i++)
            tab.DetailsColumnWidths[i] = MulDiv(cols[i].right - cols[i].left, 96, dpi);
    }

    int newDevWidth = resizeColStartWidth + (x - resizeColStartX);
    int newLogical = MulDiv(newDevWidth, 96, dpi);
    if (newLogical < DETAILS_MIN_COL_WIDTH)
        newLogical = DETAILS_MIN_COL_WIDTH;

    tab.DetailsColumnWidths[resizeColumnIndex] = newLogical;
    CalculateIconLayout();
    UpdateLayeredContent();
}

void CorralWindow::EndColumnResize()
{
    if (!isResizingColumn)
        return;
    isResizingColumn = false;
    resizeColumnIndex = -1;
    StopCursorTracking();
    ReleaseCapture();
    SyncConfigFromWindow();
    if (App::GetInstance())
        App::GetInstance()->SaveConfig();
}

// ============================================================================
// Snap support
// ============================================================================

void CorralWindow::ApplySnap(int &newLeft, int &newTop, int width, int height)
{
    App *app = App::GetInstance();
    if (!app)
        return;

    int newRight = newLeft + width;
    int newBottom = newTop + height;

    // Snap to work area edges of the monitor the corral is on
    RECT corralRect = {newLeft, newTop, newRight, newBottom};
    HMONITOR hMon = MonitorFromRect(&corralRect, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);
    RECT wa = mi.rcWork; // Work area (excludes taskbar)

    // Left edge
    if (std::abs(newLeft - wa.left) < Dpi(SNAP_DISTANCE))
    {
        newLeft = wa.left + Dpi(SNAP_GAP);
    }
    // Right edge
    if (std::abs(newRight - wa.right) < Dpi(SNAP_DISTANCE))
    {
        newLeft = wa.right - width - Dpi(SNAP_GAP);
    }
    // Top edge
    if (std::abs(newTop - wa.top) < Dpi(SNAP_DISTANCE))
    {
        newTop = wa.top + Dpi(SNAP_GAP);
    }
    // Bottom edge
    if (std::abs(newBottom - wa.bottom) < Dpi(SNAP_DISTANCE))
    {
        newTop = wa.bottom - height - Dpi(SNAP_GAP);
    }

    // Snap to other corrals
    const auto &corrals = app->GetCorrals();
    for (const auto &other : corrals)
    {
        if (other->GetHWND() == hwnd)
            continue; // Skip self

        RECT otherRect;
        GetWindowRect(other->GetHWND(), &otherRect);

        int otherLeft = otherRect.left;
        int otherTop = otherRect.top;
        int otherRight = otherRect.right;
        int otherBottom = otherRect.bottom;

        // Adjacent snapping (with gap) - only when corrals are nearby
        bool verticalOverlap = (newTop < otherBottom + Dpi(SNAP_DISTANCE)) && (newBottom > otherTop - Dpi(SNAP_DISTANCE));
        bool horizontalOverlap = (newLeft < otherRight + Dpi(SNAP_DISTANCE)) && (newRight > otherLeft - Dpi(SNAP_DISTANCE));

        if (verticalOverlap)
        {
            // Snap our right edge to their left edge (with gap)
            if (std::abs(newRight - otherLeft + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
            {
                newLeft = otherLeft - width - Dpi(SNAP_GAP);
            }
            // Snap our left edge to their right edge (with gap)
            if (std::abs(newLeft - otherRight - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
            {
                newLeft = otherRight + Dpi(SNAP_GAP);
            }
        }

        if (horizontalOverlap)
        {
            // Snap our bottom edge to their top edge (with gap)
            if (std::abs(newBottom - otherTop + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
            {
                newTop = otherTop - height - Dpi(SNAP_GAP);
            }
            // Snap our top edge to their bottom edge (with gap)
            if (std::abs(newTop - otherBottom - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
            {
                newTop = otherBottom + Dpi(SNAP_GAP);
            }
        }

        // Alignment snapping - works across the whole screen
        // Align top edges
        if (std::abs(newTop - otherTop) < Dpi(SNAP_DISTANCE))
        {
            newTop = otherTop;
        }
        // Align bottom edges
        if (std::abs(newTop + height - otherBottom) < Dpi(SNAP_DISTANCE))
        {
            newTop = otherBottom - height;
        }
        // Align our top to their bottom (with gap)
        if (std::abs(newTop - otherBottom - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
        {
            newTop = otherBottom + Dpi(SNAP_GAP);
        }
        // Align our bottom to their top (with gap)
        if (std::abs(newTop + height - otherTop + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
        {
            newTop = otherTop - height - Dpi(SNAP_GAP);
        }
        // Align left edges
        if (std::abs(newLeft - otherLeft) < Dpi(SNAP_DISTANCE))
        {
            newLeft = otherLeft;
        }
        // Align right edges
        if (std::abs(newLeft + width - otherRight) < Dpi(SNAP_DISTANCE))
        {
            newLeft = otherRight - width;
        }
        // Align our left to their right (with gap)
        if (std::abs(newLeft - otherRight - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
        {
            newLeft = otherRight + Dpi(SNAP_GAP);
        }
        // Align our right to their left (with gap)
        if (std::abs(newLeft + width - otherLeft + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
        {
            newLeft = otherLeft - width - Dpi(SNAP_GAP);
        }
    }

    // Equal gaps: keep the distance two other Corrals on this monitor already keep
    std::vector<RECT> others;
    for (const auto &other : corrals)
    {
        RECT r;
        if (other->GetHWND() != hwnd && GetWindowRect(other->GetHWND(), &r) &&
            MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST) == hMon)
            others.push_back(r);
    }
    RECT moved = {newLeft, newTop, newLeft + width, newTop + height};
    if (LayoutMath::SnapToEqualGap(moved, others, Dpi(SNAP_DISTANCE)))
    {
        newLeft = moved.left;
        newTop = moved.top;
    }
}

void CorralWindow::UpdateSnapGuides(bool clear)
{
    App *app = App::GetInstance();
    if (!app)
        return;
    RECT mine;
    GetWindowRect(hwnd, &mine);
    unsigned myEdges = 0;
    for (const auto &other : app->GetCorrals())
    {
        CorralWindow *o = other.get();
        if (o == this)
            continue;
        unsigned theirs = 0;
        RECT r;
        if (!clear && IsWindowVisible(o->GetHWND()) && GetWindowRect(o->GetHWND(), &r))
            myEdges |= LayoutMath::SharedEdges(mine, r, Dpi(SNAP_GAP), theirs);
        if (o->snapGuides != theirs)
        {
            o->snapGuides = theirs;
            o->UpdateLayeredContent();
        }
    }
    if (snapGuides != myEdges)
    {
        snapGuides = myEdges;
        UpdateLayeredContent();
    }
}

void CorralWindow::ApplyResizeSnap(int &newLeft, int &newTop, int &newWidth, int &newHeight, int resizeMode)
{
    App *app = App::GetInstance();
    if (!app)
        return;

    // Determine which edges are being resized
    bool resizingLeft = (resizeMode == HTLEFT || resizeMode == HTTOPLEFT || resizeMode == HTBOTTOMLEFT);
    bool resizingRight = (resizeMode == HTRIGHT || resizeMode == HTTOPRIGHT || resizeMode == HTBOTTOMRIGHT);
    bool resizingTop = (resizeMode == HTTOP || resizeMode == HTTOPLEFT || resizeMode == HTTOPRIGHT);
    bool resizingBottom = (resizeMode == HTBOTTOM || resizeMode == HTBOTTOMLEFT || resizeMode == HTBOTTOMRIGHT);

    int newRight = newLeft + newWidth;
    int newBottom = newTop + newHeight;

    // Snap to work area edges of the monitor the corral is on
    RECT corralRect = {newLeft, newTop, newRight, newBottom};
    HMONITOR hMon = MonitorFromRect(&corralRect, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);
    RECT wa = mi.rcWork;

    // Left edge
    if (resizingLeft && std::abs(newLeft - wa.left - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
    {
        int oldRight = newRight;
        newLeft = wa.left + Dpi(SNAP_GAP);
        newWidth = oldRight - newLeft;
    }
    // Right edge
    if (resizingRight && std::abs(newRight - wa.right + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
    {
        newWidth = wa.right - newLeft - Dpi(SNAP_GAP);
    }
    // Top edge
    if (resizingTop && std::abs(newTop - wa.top - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
    {
        int oldBottom = newBottom;
        newTop = wa.top + Dpi(SNAP_GAP);
        newHeight = oldBottom - newTop;
    }
    // Bottom edge
    if (resizingBottom && std::abs(newBottom - wa.bottom + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
    {
        newHeight = wa.bottom - newTop - Dpi(SNAP_GAP);
    }

    // Recalculate edges after screen snap
    newRight = newLeft + newWidth;
    newBottom = newTop + newHeight;

    // Snap to other corrals on the same monitor
    const auto &corrals = app->GetCorrals();
    for (const auto &other : corrals)
    {
        if (other->GetHWND() == hwnd)
            continue;

        RECT otherRect;
        GetWindowRect(other->GetHWND(), &otherRect);

        // Only snap to corrals on the same monitor
        if (MonitorFromRect(&otherRect, MONITOR_DEFAULTTONEAREST) != hMon)
            continue;

        // Check overlap for adjacent snapping (with gap)
        bool verticalOverlap = (newTop < otherRect.bottom + Dpi(SNAP_DISTANCE)) && (newBottom > otherRect.top - Dpi(SNAP_DISTANCE));
        bool horizontalOverlap = (newLeft < otherRect.right + Dpi(SNAP_DISTANCE)) && (newRight > otherRect.left - Dpi(SNAP_DISTANCE));

        // Adjacent snapping (with gap) - requires overlap in the perpendicular dimension
        if (verticalOverlap)
        {
            if (resizingLeft)
            {
                if (std::abs(newLeft - otherRect.right - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
                {
                    int oldRight = newRight;
                    newLeft = otherRect.right + Dpi(SNAP_GAP);
                    newWidth = oldRight - newLeft;
                }
            }
            if (resizingRight)
            {
                if (std::abs(newRight - otherRect.left + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
                {
                    newWidth = otherRect.left - newLeft - Dpi(SNAP_GAP);
                }
            }
        }
        if (horizontalOverlap)
        {
            if (resizingTop)
            {
                if (std::abs(newTop - otherRect.bottom - Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
                {
                    int oldBottom = newBottom;
                    newTop = otherRect.bottom + Dpi(SNAP_GAP);
                    newHeight = oldBottom - newTop;
                }
            }
            if (resizingBottom)
            {
                if (std::abs(newBottom - otherRect.top + Dpi(SNAP_GAP)) < Dpi(SNAP_DISTANCE))
                {
                    newHeight = otherRect.top - newTop - Dpi(SNAP_GAP);
                }
            }
        }

        // Alignment snapping - align edges with any corral on the same monitor
        if (resizingLeft)
        {
            if (std::abs(newLeft - otherRect.left) < Dpi(SNAP_DISTANCE))
            {
                int oldRight = newRight;
                newLeft = otherRect.left;
                newWidth = oldRight - newLeft;
            }
            if (std::abs(newLeft - otherRect.right) < Dpi(SNAP_DISTANCE))
            {
                int oldRight = newRight;
                newLeft = otherRect.right;
                newWidth = oldRight - newLeft;
            }
        }
        if (resizingRight)
        {
            if (std::abs(newRight - otherRect.right) < Dpi(SNAP_DISTANCE))
            {
                newWidth = otherRect.right - newLeft;
            }
            if (std::abs(newRight - otherRect.left) < Dpi(SNAP_DISTANCE))
            {
                newWidth = otherRect.left - newLeft;
            }
        }
        if (resizingTop)
        {
            if (std::abs(newTop - otherRect.top) < Dpi(SNAP_DISTANCE))
            {
                int oldBottom = newBottom;
                newTop = otherRect.top;
                newHeight = oldBottom - newTop;
            }
            if (std::abs(newTop - otherRect.bottom) < Dpi(SNAP_DISTANCE))
            {
                int oldBottom = newBottom;
                newTop = otherRect.bottom;
                newHeight = oldBottom - newTop;
            }
        }
        if (resizingBottom)
        {
            if (std::abs(newBottom - otherRect.bottom) < Dpi(SNAP_DISTANCE))
            {
                newHeight = otherRect.bottom - newTop;
            }
            if (std::abs(newBottom - otherRect.top) < Dpi(SNAP_DISTANCE))
            {
                newHeight = otherRect.top - newTop;
            }
        }

        // Recalculate after each corral snap for next iteration
        newRight = newLeft + newWidth;
        newBottom = newTop + newHeight;
    }

    // Enforce minimum size (adjusting position for left/top edge resizing), as in DoResize
    const int minWidth = Dpi(100), minHeight = (std::max)(Dpi(80), GetIconAreaTop() + Dpi(8));
    if (newWidth < minWidth)
    {
        if (resizingLeft)
        {
            newLeft -= (minWidth - newWidth);
        }
        newWidth = minWidth;
    }
    if (newHeight < minHeight)
    {
        if (resizingTop)
        {
            newTop -= (minHeight - newHeight);
        }
        newHeight = minHeight;
    }
}

// ============================================================================
// Mouse event handlers
// ============================================================================

void CorralWindow::CancelPendingRename()
{
    if (pendingRenameIcon >= 0)
    {
        KillTimer(hwnd, RENAME_TIMER_ID);
        pendingRenameIcon = -1;
    }
}

bool CorralWindow::IsOnButton(int x, int y)
{
    RECT nb = IsNavBackVisible() ? GetNavBackButtonRect() : RECT{};
    POINT p = {x, y};
    return PtInRect(&nb, p) || HitTestScrollbar(x, y) || HitTestDetailsHeader(x, y) >= 0;
}

void CorralWindow::OnLeftButtonDown(int x, int y)
{
    // A fresh click cancels any pending (deferred) rename.
    CancelPendingRename();
    lastDownOnButton = IsOnButton(x, y);

    // Check resize area first (but not when rolled up, and not when locked) — except
    // where the top edge would steal a click meant for a tab; see HitTestResizeAllowingTabs.
    if (!config.IsRolledUp && !config.IsLocked)
    {
        int resizeHit = HitTestResizeAllowingTabs(x, y);
        if (resizeHit)
        {
            StartResize(resizeHit, x, y);
            return;
        }
    }

    // Nav "up" button (virtual corral navigated below root)
    if (IsNavBackVisible())
    {
        RECT nb = GetNavBackButtonRect();
        POINT p = {x, y};
        if (PtInRect(&nb, p))
        {
            NavigateUp();
            return;
        }
    }

    // Details header: column resize grip takes priority over a sort click
    int grip = HitTestColumnGrip(x, y);
    if (grip >= 0)
    {
        StartColumnResize(grip, x);
        return;
    }
    int sortCol = HitTestDetailsHeader(x, y);
    if (sortCol >= 0)
    {
        CorralTabConfig &tab = GetActiveTab();
        if (tab.DetailsSortColumn == sortCol)
            tab.DetailsSortAscending = !tab.DetailsSortAscending;
        else
        {
            tab.DetailsSortColumn = sortCol;
            tab.DetailsSortAscending = true;
        }
        SortVirtualIcons();
        CalculateIconLayout();
        UpdateLayeredContent();
        SyncConfigFromWindow();
        if (App::GetInstance())
            App::GetInstance()->SaveConfig();
        return;
    }

    // Check if clicked on scrollbar
    if (HitTestScrollbar(x, y))
    {
        // Check if clicked on arrow buttons (when hovered)
        if (isScrollbarHovered)
        {
            RECT track = GetScrollbarTrackRect();
            int arrowSize = Dpi(SCROLLBAR_ARROW_SIZE);

            // Top arrow button
            if (y >= track.top && y < track.top + arrowSize)
            {
                // Scroll up
                scrollPosition -= iconSpacingY;
                ClampScrollPosition();
                UpdateLayeredContent();
                RepositionHiddenIconsSoon();
                return;
            }

            // Bottom arrow button
            if (y >= track.bottom - arrowSize && y < track.bottom)
            {
                // Scroll down
                scrollPosition += iconSpacingY;
                ClampScrollPosition();
                UpdateLayeredContent();
                RepositionHiddenIconsSoon();
                return;
            }
        }

        if (HitTestScrollbarThumb(x, y))
        {
            // Clicked on thumb - start dragging
            StartScrollbarDrag(y);
        }
        else
        {
            // Clicked in track - jump to position
            RECT track = GetScrollbarTrackRect();
            RECT thumb = GetScrollbarThumbRect();
            int thumbHeight = thumb.bottom - thumb.top;
            int trackHeight = track.bottom - track.top;

            // Adjust for arrows when hovered
            int arrowSize = isScrollbarHovered ? Dpi(SCROLLBAR_ARROW_SIZE) : 0;
            int effectiveTrackHeight = trackHeight - 2 * arrowSize;
            int thumbRange = effectiveTrackHeight - thumbHeight;
            int scrollRange = contentHeight - GetVisibleHeight();

            // Calculate new scroll position - center thumb on click point
            int clickOffset = y - (track.top + arrowSize) - (thumbHeight / 2);
            if (clickOffset < 0)
                clickOffset = 0;
            if (clickOffset > thumbRange)
                clickOffset = thumbRange;

            if (thumbRange > 0)
            {
                scrollPosition = (int)((float)clickOffset / thumbRange * scrollRange);
                ClampScrollPosition();
                UpdateLayeredContent();
                RepositionHiddenIconsSoon();
            }
        }
        return;
    }

    // Check if pressed on a tab's "Griff" grip — start a reorder drag instead of
    // moving the window. Activate the tab so the drag operates on what you grabbed.
    int gripHit = HitTestTabGrip(x, y);
    if (gripHit >= 0)
    {
        if (gripHit != config.ActiveTabIndex)
            SetActiveTab(gripHit);
        isDraggingTab = true;
        draggedTabIndex = config.ActiveTabIndex;
        tabDragStart = {x, y};
        hoveredTab = draggedTabIndex;
        SetCapture(hwnd);
        return;
    }

    // Check if clicked on a tab in title bar
    int tabHit = HitTestTab(x, y);
    if (tabHit >= 0)
    {
        if (tabHit != config.ActiveTabIndex)
        {
            SetActiveTab(tabHit);
        }
        // Allow dragging window from tab — but a locked corral only switches tabs
        if (!config.IsLocked)
        {
            isDragging = true;
            dragMoved = false;
            GetCursorPos(&dragStart);
            GetWindowRect(hwnd, &dragStartRect);

            if (App::GetInstance())
            {
                App::GetInstance()->CacheDesktopIconPositions();
                App::GetInstance()->BeginMoveUndo(this);
            }
            SetCapture(hwnd);
            StartCursorTracking();
        }
        return;
    }

    bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

    // Check if clicked on an icon - select it (drag starts on mouse move)
    int hit = HitTestIcon(x, y);
    if (hit >= 0)
    {
        if (ctrlDown || shiftDown)
        {
            if (ctrlDown)
                ToggleSelection(hit);
            else
                SelectRangeTo(hit, false);
            ActivateInPlace();
            UpdateLayeredContent();
            return;
        }

        // Pressed on the label of the one selected icon: a rename candidate. It is
        // only armed when the button comes up again without a drag (OnLeftButtonUp),
        // as in Explorer. Arming it here, on the press, made the edit box open under
        // a held button and left the icon impossible to drag by its label.
        if (hit == selectedIcon && selection.size() == 1 && HitTestIconLabel(x, y, hit))
            pendingRenameIcon = hit;

        // Clicking inside an existing multi-selection keeps it (so a drag can carry
        // it); it collapses to this icon on button-up if no drag happened.
        if (IsSelected(hit))
            selectedIcon = hit;
        else
            SelectSingle(hit);
        draggedIconIndex = hit; // Potential drag candidate
        iconDragStart = {x, y}; // Store starting position
        dropTargetIndex = -1;
        // Take keyboard focus so F2 works. SetFocus activates the window, which
        // WM_MOUSEACTIVATE's MA_NOACTIVATE does not cover: it is not the click itself.
        ActivateInPlace();
        SetCapture(hwnd);
        UpdateLayeredContent(); // Show selection highlight
        return;
    }

    // Empty icon area: start a rubber-band selection (Ctrl adds to the selection)
    if (y >= GetIconAreaTop() && !config.IsRolledUp)
    {
        ActivateInPlace();
        StartRubberBand(x, y);
        UpdateLayeredContent();
        return;
    }

    // Deselect
    if (!selection.empty() || selectedIcon >= 0)
    {
        ClearSelection();
        UpdateLayeredContent();
    }

    // Title bar - start dragging window (empty area); locked corrals stay put
    if (y < GetTitleBarHeight() && !config.IsLocked)
    {
        isDragging = true;
        dragMoved = false;
        GetCursorPos(&dragStart);
        GetWindowRect(hwnd, &dragStartRect);

        if (App::GetInstance())
        {
            App::GetInstance()->CacheDesktopIconPositions();
            App::GetInstance()->BeginMoveUndo(this);
        }
        SetCapture(hwnd);
        StartCursorTracking();
    }
}

void CorralWindow::OnLeftButtonDblClick(int x, int y)
{
    // A double-click cancels any pending (deferred) rename — the user wants to open.
    CancelPendingRename();

    // On a button (nav up, scrollbar, column header) the second of two fast clicks
    // is just another click: going up two folders must not roll the Corral up.
    // The first click may have taken the button away (up to the root folder).
    if (lastDownOnButton || IsOnButton(x, y))
    {
        OnLeftButtonDown(x, y);
        return;
    }

    // Double-click on title bar toggles roll-up
    if (y < GetTitleBarHeight())
    {
        ToggleRollUp();
        return;
    }

    int hit = HitTestIcon(x, y);
    if (hit >= 0)
    {
        // A share whose last answer is not fresh is asked first, off this
        // thread: gone since, it would block here. The answer opens the icon.
        if (!ShareJustAnswered())
        {
            WhenShareAnswers([this, path = icons[hit].fullPath]()
                             {
                                 const int i = IconIndexByPath(path);
                                 if (i >= 0)
                                 {
                                     SelectSingle(i);
                                     OpenSelection();
                                 }
                             });
            return;
        }

        // Virtual corral: double-clicking a sub-folder navigates into it inline.
        if (GetActiveTab().IsVirtual && icons[hit].isFolder)
        {
            // Guard against a folder that was deleted/renamed since the last load.
            DWORD attrs = GetFileAttributesW(icons[hit].fullPath.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
            {
                LoadFiles();
                return;
            }
            NavigateToSubfolder(icons[hit].wFileName);
            return;
        }
        OpenFile(hit);
    }
}

bool CorralWindow::HasCapturedOperation() const
{
    return isDragging || isResizing || isResizingColumn || isDraggingScrollbar ||
           isDraggingIcon || isDraggingTab || isRubberBanding || draggedIconIndex >= 0;
}

void CorralWindow::EndCapturedOperationWithoutDrop()
{
    if (isEndingCapturedOperation || !HasCapturedOperation())
        return;

    isEndingCapturedOperation = true;
    StopCursorTracking();

    if (isDraggingTab)
    {
        // The reorder is applied live during the drag, so the order on screen is
        // what the user built — keep it.
        isDraggingTab = false;
        draggedTabIndex = -1;
        ReleaseCapture();
        if (App::GetInstance())
            App::GetInstance()->SaveConfig();
        UpdateLayeredContent();
    }
    else if (isResizingColumn)
    {
        EndColumnResize();
    }
    else if (isResizing)
    {
        EndResize();
    }
    else if (isDraggingScrollbar)
    {
        EndScrollbarDrag();
    }
    else if (isDraggingIcon)
    {
        // Abandon the drag rather than dropping: the release point is unknown, and
        // guessing one could move the icon to another corral or out to the desktop.
        isDraggingIcon = false;
        draggedIconIndex = -1;
        dropTargetIndex = -1;
        iconDragOutside = false;
        hoveredTab = -1;
        ReleaseCapture();
        UpdateLayeredContent();
    }
    else if (isRubberBanding)
    {
        // The band already selected what it covered; just stop tracking.
        EndRubberBand();
    }
    else if (draggedIconIndex >= 0)
    {
        // Selection click that never got its button-up
        draggedIconIndex = -1;
        ReleaseCapture();
    }
    else if (isDragging)
    {
        // Commit the position the corral is already sitting at, but skip the
        // merge-into-another-corral check — that needs the real release point.
        isDragging = false;
        UpdateSnapGuides(true);
        StopCursorTracking();
        ReleaseCapture();
        SyncConfigFromWindow(dragMoved);
        if (App::GetInstance())
        {
            App::GetInstance()->CacheDesktopIconPositions();
            App::GetInstance()->PushDesktopIconsFromCorrals();
            App::GetInstance()->CommitMoveUndo(this, dragMoved);
            App::GetInstance()->InvalidateDesktopIconCache();
            App::GetInstance()->SaveConfig();
        }
    }

    isEndingCapturedOperation = false;
}

void CorralWindow::OnLeftButtonUp(int x, int y)
{
    // Rename candidate from the press (see OnLeftButtonDown). Only the plain
    // click below re-arms it; a drag or any other operation drops it.
    int renameCandidate = pendingRenameIcon;
    pendingRenameIcon = -1;

    if (isDraggingTab)
    {
        isDraggingTab = false;
        draggedTabIndex = -1;
        ReleaseCapture();
        if (App::GetInstance())
            App::GetInstance()->SaveConfig();
        UpdateLayeredContent();
        return;
    }

    if (isResizingColumn)
    {
        EndColumnResize();
    }
    else if (isResizing)
    {
        EndResize();
    }
    else if (isDraggingScrollbar)
    {
        EndScrollbarDrag();
    }
    else if (isDraggingIcon)
    {
        OnIconDragEnd();
        ReleaseCapture();
    }
    else if (isRubberBanding)
    {
        EndRubberBand();
    }
    else if (draggedIconIndex >= 0)
    {
        // Mouse up without dragging - just a selection click. A plain click inside a
        // multi-selection collapses it to the clicked icon, like Explorer.
        bool modifier = (GetKeyState(VK_CONTROL) & 0x8000) || (GetKeyState(VK_SHIFT) & 0x8000);
        if (!modifier && selection.size() > 1 && IsSelected(draggedIconIndex))
        {
            SelectSingle(draggedIconIndex);
            UpdateLayeredContent();
        }
        // A click on the selected icon's label: rename after the double-click
        // time. A double-click (open) arriving first cancels it.
        if (renameCandidate >= 0 && renameCandidate == draggedIconIndex)
        {
            pendingRenameIcon = renameCandidate;
            SetTimer(hwnd, RENAME_TIMER_ID, GetDoubleClickTime(), nullptr);
        }
        draggedIconIndex = -1;
        ReleaseCapture();
    }
    else if (isDragging)
    {
        isDragging = false;
        UpdateSnapGuides(true);
        StopCursorTracking();
        ReleaseCapture();

        // Check for merge with another corral. Only a drag merges: a click on
        // a header that happens to lie over another Corral's header does not.
        POINT pt;
        GetCursorPos(&pt);
        App *app = App::GetInstance();
        // A Corral with a dialog open (rename, appearance, a question) is
        // disabled. Merging would delete it while that dialog's code runs.
        auto canMergeInto = [this, app](const CorralWindow *c)
        {
            for (const auto &other : app->GetCorrals())
                if (other.get() == c)
                    return c != this && IsWindowEnabled(c->GetHWND());
            return false;
        };
        CorralWindow *target = nullptr;
        if (app && dragMoved)
        {
            for (const auto &other : app->GetCorrals())
            {
                if (!canMergeInto(other.get()))
                    continue;

                RECT otherRect;
                GetWindowRect(other->GetHWND(), &otherRect);

                // If dropped on another window's title bar, merge
                if (PtInRect(&otherRect, pt) && (pt.y - otherRect.top < other->GetTitleBarHeight()))
                {
                    target = other.get();
                    break;
                }
            }
        }
        if (target)
        {
            // The drag becomes an undo step that either answer takes back: on No
            // this Corral returns to where it came from, on Yes the icons it
            // pushed on the way go back before it joins the target.
            const unsigned step = app->CommitMoveUndo(this, true);
            const bool merge = MessageBoxBehind(Tr(Str::Confirm_MergeCorralsBody), Tr(Str::Confirm_MergeCorralsTitle),
                                                MB_YESNO | MB_ICONQUESTION) == IDYES &&
                               canMergeInto(target); // The box ran a message loop: the target may be gone
            if (merge)
                Hide(); // Not seen jumping back first
            // Only this drag's step: the box ran a message loop, and Undo Last
            // Move from a menu may have taken it already
            const bool undone = step && app->UndoLastMove(this, step);
            if (merge)
            {
                app->InvalidateDesktopIconCache(); // When nothing was undone, Commit left it valid
                target->MergeWith(this);
                return; // This Corral is gone now; nothing more to do here
            }
            if (undone)
                return;
            // No step to take back (another drag came first): it stays where it was dropped
        }

        SyncConfigFromWindow(dragMoved);
        if (App::GetInstance())
        {
            // Final push at resting position: fast moves can coalesce WM_MOUSEMOVE
            // events, leaving icons under the corral. Re-read fresh positions and push
            // once more, matching what EndResize() does.
            App::GetInstance()->CacheDesktopIconPositions();
            App::GetInstance()->PushDesktopIconsFromCorrals();
            App::GetInstance()->CommitMoveUndo(this, dragMoved);
            App::GetInstance()->InvalidateDesktopIconCache();
            App::GetInstance()->SaveConfig();
        }
    }
}

void CorralWindow::OnRightButtonDown(int x, int y)
{
    CancelPendingRename();

    // Check title bar first - don't let scrolled icons consume clicks here
    if (y < GetTitleBarHeight())
    {
        ShowContextMenu(x, y);
        return;
    }

    int hit = HitTestIcon(x, y);
    if (hit >= 0)
    {
        // Right-clicking inside a multi-selection keeps it; otherwise it selects.
        if (!IsSelected(hit))
            SelectSingle(hit);
        else
            selectedIcon = hit;
        UpdateLayeredContent();

        POINT pt = {x, y};
        ClientToScreen(hwnd, &pt);
        ShowShellContextMenu(hit, pt.x, pt.y);
        return;
    }

    ShowContextMenu(x, y);
}

// ============================================================================
// File operations
// ============================================================================

void CorralWindow::OpenFile(int iconIndex)
{
    if (iconIndex < 0 || iconIndex >= (int)icons.size())
        return;

    const auto &icon = icons[iconIndex];

    if (icon.isSpecialIcon)
    {
        // Open special shell item via PIDL
        std::wstring parseName = L"::" + icon.clsid;
        LPITEMIDLIST pidl = nullptr;
        if (SUCCEEDED(SHParseDisplayName(parseName.c_str(), nullptr, &pidl, 0, nullptr)) && pidl)
        {
            SHELLEXECUTEINFOW sei = {sizeof(sei)};
            sei.lpIDList = pidl;
            sei.fMask = SEE_MASK_IDLIST;
            sei.nShow = SW_SHOWNORMAL;
            sei.hwnd = hwnd;
            ShellExecuteExW(&sei);
            CoTaskMemFree(pidl);
        }
        return;
    }

    // Virtual corral entries may have been deleted/renamed since the last load —
    // reload instead of shell-executing a stale path.
    if (GetActiveTab().IsVirtual && GetFileAttributesW(icon.fullPath.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        LoadFiles();
        return;
    }

    ShellExecuteW(hwnd, L"open", icon.fullPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

namespace
{
    /// The shell context menu that is open, for ShellMenuSubclass
    struct ShellMenuMessages
    {
        IContextMenu2 *menu2 = nullptr;
        IContextMenu3 *menu3 = nullptr;
    };
    const UINT_PTR SHELL_MENU_SUBCLASS_ID = 0x4443; // "DC"

    /// On the Corral only while its shell context menu is open: hands the menu
    /// messages to the shell, which builds submenus and owner-drawn items then.
    LRESULT CALLBACK ShellMenuSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref)
    {
        const ShellMenuMessages *shell = (const ShellMenuMessages *)ref;
        const bool menuMessage =
            msg == WM_INITMENUPOPUP || msg == WM_MENUCHAR ||
            ((msg == WM_DRAWITEM || msg == WM_MEASUREITEM) && wParam == 0); // 0: sent by a menu
        if (menuMessage && shell->menu3)
        {
            LRESULT result = 0;
            if (shell->menu3->HandleMenuMsg2(msg, wParam, lParam, &result) == S_OK)
                return result;
        }
        else if (menuMessage && shell->menu2 && msg != WM_MENUCHAR)
        {
            if (shell->menu2->HandleMenuMsg(msg, wParam, lParam) == S_OK)
                return msg == WM_INITMENUPOPUP ? 0 : TRUE;
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }
} // namespace

void CorralWindow::ShowShellContextMenu(int iconIndex, int screenX, int screenY)
{
    if (iconIndex < 0 || iconIndex >= (int)icons.size())
        return;

    if (!ShareJustAnswered()) // Building the menu reads the file: ask the share first
    {
        WhenShareAnswers([this, path = icons[iconIndex].fullPath, screenX, screenY]()
                         { ShowShellContextMenu(IconIndexByPath(path), screenX, screenY); });
        return;
    }

    const auto &icon = icons[iconIndex];

    // Resolve the shell's own context menu for this item. Any of these can legitimately
    // fail — most commonly because the backing file no longer exists (e.g. a stale/ghost
    // entry left behind by a desync between our tracked Files list and disk). That must
    // NOT stop "Remove from Corral" from being offered: it's the only way to clear an
    // entry that the shell can no longer resolve.
    LPITEMIDLIST pidlFull = nullptr;
    IShellFolder *pParentFolder = nullptr;
    LPCITEMIDLIST pidlChild = nullptr;
    IContextMenu *pContextMenu = nullptr;
    std::vector<LPITEMIDLIST> otherSelected; // Full PIDLs of the other selected icons, freed at the end

    auto parse = [](const CorralIcon &ci, LPITEMIDLIST *out)
    {
        return ci.isSpecialIcon ? SHParseDisplayName((L"::" + ci.clsid).c_str(), nullptr, out, 0, nullptr)
                                : SHParseDisplayName(ci.fullPath.c_str(), nullptr, out, 0, nullptr);
    };
    HRESULT hr = parse(icon, &pidlFull);

    if (SUCCEEDED(hr) && pidlFull)
    {
        hr = SHBindToParent(pidlFull, IID_IShellFolder, (void **)&pParentFolder, &pidlChild);
        if (FAILED(hr))
        {
            pParentFolder = nullptr;
        }
        else
        {
            // The menu is for the whole selection when the clicked icon is part
            // of one, as in Explorer: Cut, Copy, Delete then take all of them.
            // shortcut: one menu takes the items of one folder only, so selected
            // icons from another folder (public desktop next to the user's) are
            // left out; group them like InvokeVerbOnSelection if that matters.
            std::vector<LPCITEMIDLIST> children{pidlChild};
            if (selection.size() > 1 && IsSelected(iconIndex))
            {
                LPITEMIDLIST parent = ILClone(pidlFull);
                if (parent)
                    ILRemoveLastID(parent);
                for (int i : GetSelectedIndices())
                {
                    LPITEMIDLIST full = nullptr;
                    if (!parent || i == iconIndex || FAILED(parse(icons[i], &full)) || !full)
                        continue;
                    LPITEMIDLIST itsParent = ILClone(full);
                    if (itsParent)
                        ILRemoveLastID(itsParent);
                    if (itsParent && ILIsEqual(itsParent, parent))
                    {
                        otherSelected.push_back(full);
                        children.push_back(ILFindLastID(full));
                    }
                    else
                    {
                        CoTaskMemFree(full);
                    }
                    CoTaskMemFree(itsParent);
                }
                CoTaskMemFree(parent);
            }
            hr = pParentFolder->GetUIObjectOf(hwnd, (UINT)children.size(), children.data(), IID_IContextMenu,
                                              nullptr, (void **)&pContextMenu);
            if (FAILED(hr))
            {
                pContextMenu = nullptr;
            }
        }
    }

    const UINT removeCmdId = 0x7FFF + 1;
    const UINT moveCmdBase = removeCmdId + 1; // + tab index

    // DexCorral's own commands act on the whole selection when the icon is part
    // of one. Taken now: the icon list is rebuilt by the commands themselves.
    const bool isVirtualTab = GetActiveTab().IsVirtual;
    const std::vector<std::string> actionEntries = GetActionEntries(iconIndex);

    HMENU hMenu = CreatePopupMenu();
    if (hMenu)
    {
        bool haveShellItems = false;
        if (pContextMenu)
        {
            hr = pContextMenu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL | CMF_EXPLORE);
            haveShellItems = SUCCEEDED(hr);
        }

        // A virtual tab shows a folder: there is nothing to remove from the corral
        // or to move to another tab, the files simply live in that folder.
        if (!isVirtualTab)
        {
            if (haveShellItems)
            {
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            }

            HMENU moveMenu = CreatePopupMenu();
            int moveTargets = 0;
            for (int i = 0; moveMenu && i < (int)config.Tabs.size(); i++)
            {
                if (i == config.ActiveTabIndex || config.Tabs[i].IsVirtual)
                    continue;
                // A literal '&' in a tab title must not become a menu mnemonic
                std::wstring title = Utf8ToWide(config.Tabs[i].Title);
                for (size_t pos = 0; (pos = title.find(L'&', pos)) != std::wstring::npos; pos += 2)
                    title.insert(pos, 1, L'&');
                AppendMenuW(moveMenu, MF_STRING, moveCmdBase + i, title.c_str());
                moveTargets++;
            }
            if (moveTargets > 0)
                AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)moveMenu, Tr(Str::Menu_MoveToTab));
            else if (moveMenu)
                DestroyMenu(moveMenu);

            AppendMenuW(hMenu, MF_STRING, removeCmdId, Tr(Str::Menu_RemoveFromCorral));
        }

        // The shell fills submenus (Send to, Open with) and draws its own items
        // only when the menu's owner passes these messages on to it
        ShellMenuMessages forward;
        if (haveShellItems)
        {
            if (FAILED(pContextMenu->QueryInterface(IID_PPV_ARGS(&forward.menu3))))
                forward.menu3 = nullptr;
            if (!forward.menu3 && FAILED(pContextMenu->QueryInterface(IID_PPV_ARGS(&forward.menu2))))
                forward.menu2 = nullptr;
        }
        SetWindowSubclass(hwnd, ShellMenuSubclass, SHELL_MENU_SUBCLASS_ID, (DWORD_PTR)&forward);

        ActivateInPlace(true);
        int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                 screenX, screenY, 0, hwnd, nullptr);
        PostMessageW(hwnd, WM_NULL, 0, 0);
        PinToBandTop();

        RemoveWindowSubclass(hwnd, ShellMenuSubclass, SHELL_MENU_SUBCLASS_ID);
        if (forward.menu3)
            forward.menu3->Release();
        if (forward.menu2)
            forward.menu2->Release();

        if (cmd == (int)removeCmdId)
        {
            auto &files = GetActiveTab().Files;
            size_t before = files.size();
            for (const std::string &name : actionEntries)
                files.erase(std::remove(files.begin(), files.end(), name), files.end());
            if (files.size() != before)
            {
                ClearSelection();
                LoadFiles();
                if (App::GetInstance())
                {
                    App::GetInstance()->SaveConfig();
                }
            }
        }
        else if (cmd >= (int)moveCmdBase && cmd < (int)(moveCmdBase + config.Tabs.size()))
        {
            MoveEntriesToTab(actionEntries, cmd - (int)moveCmdBase);
        }
        else if (haveShellItems && cmd > 0)
        {
            CMINVOKECOMMANDINFO ci = {};
            ci.cbSize = sizeof(ci);
            ci.hwnd = hwnd;
            ci.lpVerb = MAKEINTRESOURCEA(cmd - 1);
            ci.nShow = SW_SHOWNORMAL;
            // Shell dialogs can raise their owner, just like MessageBoxBehind.
            blockRaise++;
            pContextMenu->InvokeCommand(&ci);
            blockRaise--;
            PinToBandTop();
        }
        DestroyMenu(hMenu);
    }

    if (pContextMenu)
        pContextMenu->Release();
    if (pParentFolder)
        pParentFolder->Release();
    if (pidlFull)
        CoTaskMemFree(pidlFull);
    for (LPITEMIDLIST full : otherSelected)
        CoTaskMemFree(full);
}

// ============================================================================
// CorralDropTarget - OLE IDropTarget implementation
// ============================================================================

namespace
{
    CLIPFORMAT ShellIdListFormat()
    {
        static const CLIPFORMAT cf = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_SHELLIDLIST);
        return cf;
    }

    std::wstring ParentOf(const std::wstring &path)
    {
        size_t slash = path.find_last_of(L"\\/");
        return (slash != std::wstring::npos) ? path.substr(0, slash) : L"";
    }

    std::wstring NameOf(const std::wstring &path)
    {
        size_t slash = path.find_last_of(L"\\/");
        return (slash != std::wstring::npos) ? path.substr(slash + 1) : path;
    }

    /// Volume serial + file index of a directory; false if it cannot be opened.
    bool DirectoryIdentity(const std::wstring &dir, BY_HANDLE_FILE_INFORMATION &info)
    {
        HANDLE h = CreateFileW(dir.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        bool ok = GetFileInformationByHandle(h, &info) != FALSE;
        CloseHandle(h);
        return ok;
    }

    /// Same folder, even when the two paths are spelled differently (8.3 names,
    /// a redirected desktop reached through a junction).
    bool IsSameDirectory(const std::wstring &a, const std::wstring &b)
    {
        if (a.empty() || b.empty())
            return false;
        if (lstrcmpiW(a.c_str(), b.c_str()) == 0)
            return true;
        BY_HANDLE_FILE_INFORMATION ia = {}, ib = {};
        return DirectoryIdentity(a, ia) && DirectoryIdentity(b, ib) &&
               ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber &&
               ia.nFileIndexHigh == ib.nFileIndexHigh && ia.nFileIndexLow == ib.nFileIndexLow;
    }

    /// The last parent folder asked about in one pass over dropped items. They
    /// mostly share one, and comparing folders opens them (maybe on a share).
    struct ParentMemo
    {
        std::wstring parent;
        bool onDesktop = false;
    };

    /// True if `path` names an item directly on the user or the public desktop.
    bool IsDesktopItem(const std::wstring &path, ParentMemo &memo)
    {
        std::wstring parent = ParentOf(path);
        if (!memo.parent.empty() && lstrcmpiW(parent.c_str(), memo.parent.c_str()) == 0)
            return memo.onDesktop;
        memo.onDesktop = IsSameDirectory(parent, CorralWindow::GetDesktopPath()) ||
                         IsSameDirectory(parent, CorralWindow::GetPublicDesktopPath());
        memo.parent = std::move(parent);
        return memo.onDesktop;
    }

    /// True if a CF_HDROP path names an existing item on the user or public desktop.
    /// Its folder counts, not just its name: a file elsewhere may share a desktop file's name.
    bool IsHdropDesktopFile(const wchar_t *filePath, ParentMemo &memo)
    {
        return IsDesktopItem(filePath, memo) && GetFileAttributesW(filePath) != INVALID_FILE_ATTRIBUTES;
    }

    /// True if at least one CF_HDROP file is a file on the desktop.
    bool HdropHasDesktopFile(IDataObject *data)
    {
        FORMATETC fmt = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM stg = {};
        if (FAILED(data->GetData(&fmt, &stg)))
            return false;

        bool found = false;
        ParentMemo memo;
        if (HDROP hDrop = (HDROP)GlobalLock(stg.hGlobal))
        {
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count && !found; i++)
            {
                wchar_t filePath[MAX_PATH];
                if (!DragQueryFileW(hDrop, i, filePath, MAX_PATH))
                    continue;
                found = IsHdropDesktopFile(filePath, memo);
            }
            GlobalUnlock(stg.hGlobal);
        }
        ReleaseStgMedium(&stg);
        return found;
    }

    /// "name.ext", then "name (2).ext" … — the first that is free on the desktop.
    std::wstring UniqueDesktopName(const std::wstring &desktop, const std::wstring &base, const std::wstring &ext)
    {
        for (int n = 1; n < 100; n++)
        {
            std::wstring name = (n == 1) ? base + ext : base + L" (" + std::to_wstring(n) + L")" + ext;
            if (GetFileAttributesW((desktop + L"\\" + name).c_str()) == INVALID_FILE_ATTRIBUTES)
                return name;
        }
        return L"";
    }

    /**
     * Puts a shortcut to `target` on the user desktop and returns its file name
     * (empty on failure). A shortcut file dragged from elsewhere is copied as it
     * is, so the result points at the real target rather than at another shortcut.
     */
    std::wstring CreateDesktopShortcut(const std::wstring &target, const std::wstring &displayName)
    {
        std::wstring desktop = CorralWindow::GetDesktopPath();
        if (desktop.empty() || target.empty())
            return L"";

        // A drive root has no file name; fall back to what the shell calls it.
        std::wstring base = NameOf(target);
        if (base.empty())
            base = displayName;
        for (wchar_t &c : base)
        {
            if (wcschr(L"\\/:*?\"<>|", c))
                c = L'_';
        }
        if (base.empty())
            return L"";

        const wchar_t *ext = PathFindExtensionW(base.c_str());
        if (lstrcmpiW(ext, L".lnk") == 0 || lstrcmpiW(ext, L".url") == 0)
        {
            std::wstring extension = ext;
            std::wstring name = UniqueDesktopName(desktop, base.substr(0, base.size() - extension.size()), extension);
            if (name.empty() || !CopyFileW(target.c_str(), (desktop + L"\\" + name).c_str(), TRUE))
                return L"";
            return name;
        }

        std::wstring name = UniqueDesktopName(desktop, base, L".lnk");
        if (name.empty())
            return L"";

        IShellLinkW *link = nullptr;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || !link)
            return L"";

        bool saved = false;
        if (SUCCEEDED(link->SetPath(target.c_str())))
        {
            std::wstring workDir = ParentOf(target);
            if (!workDir.empty())
                link->SetWorkingDirectory(workDir.c_str());

            IPersistFile *file = nullptr;
            if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && file)
            {
                saved = SUCCEEDED(file->Save((desktop + L"\\" + name).c_str(), TRUE));
                file->Release();
            }
        }
        link->Release();
        return saved ? name : L"";
    }

    /// The shell's own drop target for a folder: what Explorer uses for a drop
    /// into that folder's window (move/copy rules, modifier keys, right-drag menu).
    IDropTarget *BindFolderDropTarget(const std::wstring &folder)
    {
        if (folder.empty())
            return nullptr;
        IShellItem *item = nullptr;
        if (FAILED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&item))) || !item)
            return nullptr;
        IDropTarget *target = nullptr;
        if (FAILED(item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&target))))
            target = nullptr;
        item->Release();
        return target;
    }
} // namespace

CorralDropTarget::CorralDropTarget(CorralWindow *owner)
    : refCount(1), owner(owner), hasDropData(false) {}

HRESULT STDMETHODCALLTYPE CorralDropTarget::QueryInterface(REFIID riid, void **ppvObject)
{
    if (riid == IID_IUnknown || riid == IID_IDropTarget)
    {
        *ppvObject = static_cast<IDropTarget *>(this);
        AddRef();
        return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE CorralDropTarget::AddRef() { return InterlockedIncrement(&refCount); }
ULONG STDMETHODCALLTYPE CorralDropTarget::Release()
{
    LONG count = InterlockedDecrement(&refCount);
    if (count == 0)
        delete this;
    return count;
}

void CorralDropTarget::ReleaseFolderTarget(bool notifyLeave)
{
    if (folderTarget)
    {
        if (notifyLeave)
            folderTarget->DragLeave();
        folderTarget->Release();
        folderTarget = nullptr;
    }
    folderTargetPath.clear();
}

CorralDropTarget::~CorralDropTarget()
{
    if (dropHelper)
        dropHelper->Release();
}

namespace
{
/// The line Windows shows under the drag image. `message` may hold %1, which
/// shows `insert` set apart. DROPIMAGE_INVALID with no text: none from us.
void SetDropDescription(IDataObject *data, DROPIMAGETYPE type, const std::wstring &message = L"",
                        const std::wstring &insert = L"")
{
    static const CLIPFORMAT format = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_DROPDESCRIPTION);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPDESCRIPTION));
    if (!mem)
        return;
    if (auto *d = (DROPDESCRIPTION *)GlobalLock(mem))
    {
        d->type = type;
        wcsncpy_s(d->szMessage, message.c_str(), _TRUNCATE);
        wcsncpy_s(d->szInsert, insert.c_str(), _TRUNCATE);
        GlobalUnlock(mem);
    }
    FORMATETC fmt = {format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium = {};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = mem;
    if (FAILED(data->SetData(&fmt, &medium, TRUE)))
        GlobalFree(mem);
}
} // namespace

int CorralDropTarget::HiddenByFilter(int tab)
{
    // The dragged data does not change during a drag: counted once per tab
    if (tab == filterCountTab)
        return hiddenByFilter;
    filterCountTab = tab;
    hiddenByFilter = 0;
    const auto filter = ExtensionList::Parse(CorralWindow::Utf8ToWide(owner->config.Tabs[tab].Extensions));
    FORMATETC fmt = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium = {};
    if (filter.empty() || !dragData || FAILED(dragData->GetData(&fmt, &medium)))
        return 0;
    if (HDROP drop = (HDROP)GlobalLock(medium.hGlobal))
    {
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; i++)
        {
            wchar_t path[MAX_PATH] = {};
            if (!DragQueryFileW(drop, i, path, MAX_PATH))
                continue;
            const DWORD attributes = GetFileAttributesW(path);
            const bool folder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
            if (!ExtensionList::Shows(filter, PathFindFileNameW(path), folder))
                hiddenByFilter++;
        }
        GlobalUnlock(medium.hGlobal);
    }
    ReleaseStgMedium(&medium);
    return hiddenByFilter;
}

void CorralDropTarget::Describe(DWORD effect, POINTL pt)
{
    if (!dragData)
        return;
    POINT clientPt = {pt.x, pt.y};
    ScreenToClient(owner->hwnd, &clientPt);
    const int tabHit = owner->HitTestTab(clientPt.x, clientPt.y);
    const int tab = tabHit >= 0 ? tabHit : owner->config.ActiveTabIndex;
    if (tab < 0 || tab >= (int)owner->config.Tabs.size())
        return;
    if (tabHit < 0)
    {
        // An icon that takes the drop: its own target says what happens
        const int hit = owner->HitTestDropIcon(clientPt.x, clientPt.y);
        if (hit >= 0 && IconTakesDrops(hit))
            return;
    }

    const CorralTabConfig &t = owner->config.Tabs[tab];
    if (t.IsVirtual)
    {
        std::wstring folder = CorralWindow::Utf8ToWide(t.VirtualFolderPath);
        if (!t.CurrentSubPath.empty())
            folder += L"\\" + CorralWindow::Utf8ToWide(t.CurrentSubPath);
        while (!folder.empty() && (folder.back() == L'\\' || folder.back() == L'/'))
            folder.pop_back();
        const wchar_t *name = PathFindFileNameW(folder.c_str());
        Str text;
        DROPIMAGETYPE type;
        if (effect & DROPEFFECT_MOVE)
            text = Str::Drop_MoveTo, type = DROPIMAGE_MOVE;
        else if (effect & DROPEFFECT_COPY)
            text = Str::Drop_CopyTo, type = DROPIMAGE_COPY;
        else if (effect & DROPEFFECT_LINK)
            text = Str::Drop_LinkTo, type = DROPIMAGE_LINK;
        else
            return;
        std::wstring message = Tr(text);
        if (const int hidden = HiddenByFilter(tab))
            message += TrFmt(Str::Drop_HiddenByFilter, std::to_wstring(hidden));
        SetDropDescription(dragData, type, message, name);
    }
    else if (effect & DROPEFFECT_LINK)
    {
        // Desktop icons only change Corral: nothing moves on disk
        SetDropDescription(dragData, DROPIMAGE_LINK, Tr(Str::Drop_AssignTo), CorralWindow::Utf8ToWide(t.Title));
    }
}

void CorralDropTarget::EndDragSession()
{
    ReleaseFolderTarget(true);
    if (dragData)
    {
        dragData->Release();
        dragData = nullptr;
    }
    hasDropData = false;
    springTab = -1;
    rollSpringStart = 0;
    filterCountTab = -1;
    iconAsked.clear();
}

bool CorralDropTarget::IconTakesDrops(int iconIndex)
{
    // Binding an item is not free, and DragOver comes many times a second:
    // ask once per icon. The answer decides whether the cursor promises a drop
    // on the icon or shows what the tab would do, which is what Drop then does.
    const CorralIcon &icon = owner->icons[iconIndex];
    const std::wstring key = icon.isSpecialIcon ? icon.clsid : icon.fullPath;
    if (key != iconAsked)
    {
        iconAsked = key;
        iconAnswer = false;
        if (owner->FolderAnswers())
        {
            if (IDropTarget *target = owner->BindIconDropTarget(iconIndex))
            {
                target->Release();
                iconAnswer = true;
            }
        }
    }
    return iconAnswer;
}

void CorralDropTarget::SyncFolderTarget(DWORD grfKeyState, POINTL pt, bool forDrop, int iconIndex)
{
    // The target follows what is under the drag: the icon, or else the folder the
    // corral is showing right now (the active tab can change while a drag is in flight).
    std::wstring wanted;
    if (iconIndex >= 0)
    {
        const CorralIcon &icon = owner->icons[iconIndex];
        wanted = icon.isSpecialIcon ? L"::" + icon.clsid : icon.fullPath;
    }
    else if (owner->GetActiveTab().IsVirtual)
    {
        wanted = owner->GetVirtualCurrentPath();
    }
    if (folderTarget && lstrcmpiW(wanted.c_str(), folderTargetPath.c_str()) == 0)
        return;

    ReleaseFolderTarget(true);
    if (wanted.empty() || !dragData)
        return;
    // Binding to a share that does not answer blocks, and DragOver asks again
    // and again: only a share known to answer. The drop itself happens once and
    // may wait for a share nobody has asked yet (a tab that just came forward).
    if (forDrop ? owner->FolderKnownDead() : !owner->FolderAnswers())
        return;

    folderTarget = BindFolderDropTarget(wanted);
    if (!folderTarget)
        return; // Folder unavailable: nothing can be dropped here

    DWORD effect = allowedEffects;
    if (FAILED(folderTarget->DragEnter(dragData, grfKeyState, pt, &effect)))
    {
        ReleaseFolderTarget(false);
        return;
    }
    folderTargetPath = wanted;
}

DWORD CorralDropTarget::EffectAt(DWORD grfKeyState, POINTL pt)
{
    POINT clientPt = {pt.x, pt.y};
    ScreenToClient(owner->hwnd, &clientPt);

    // Spring-loaded Corral: a drag resting on a rolled-up one opens it. It
    // closes again when the drag leaves or is cancelled (DragLeave).
    if (owner->config.IsRolledUp && !owner->isHoverExpanded && !owner->isAnimating)
    {
        if (!rollSpringStart)
            rollSpringStart = GetTickCount() | 1; // Never 0, which means "not armed"
        else if (GetTickCount() - rollSpringStart >= (DWORD)CorralWindow::TAB_SPRING_DELAY)
        {
            owner->StartHoverExpand(true);
            springExpanded = owner->isHoverExpanded;
            rollSpringStart = 0;
        }
    }

    // Spring-loaded tabs: a drag resting on an inactive tab brings it forward, so
    // the drop can go to any tab and not only the one that happens to be showing.
    int tab = owner->HitTestTab(clientPt.x, clientPt.y);
    if (tab >= 0 && tab != owner->config.ActiveTabIndex)
    {
        if (tab != springTab)
        {
            springTab = tab;
            springStart = GetTickCount();
        }
        else if (GetTickCount() - springStart >= (DWORD)CorralWindow::TAB_SPRING_DELAY)
        {
            owner->SetActiveTab(tab);
            springTab = -1;
        }

        if (tab != owner->config.ActiveTabIndex)
        {
            // Not forward yet. A drop here still goes to this tab (see Drop), so
            // show what it will roughly do; the exact effect follows once it is active.
            if (owner->config.Tabs[tab].IsVirtual)
                return (allowedEffects & DROPEFFECT_COPY) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
            return hasDropData ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        }
    }
    else
    {
        springTab = -1;
    }

    // Over an icon the drop goes to that item (open with / move into folder),
    // whatever kind of tab this is. A virtual tab is its folder. Either way the
    // shell's own target decides, so the cursor shows move/copy/link exactly as
    // it would in Explorer: a folder on the same volume moves.
    const int hit = owner->HitTestDropIcon(clientPt.x, clientPt.y);
    const bool onIcon = hit >= 0 && IconTakesDrops(hit);
    if (onIcon || owner->GetActiveTab().IsVirtual)
    {
        SyncFolderTarget(grfKeyState, pt, false, onIcon ? hit : -1);
        if (!folderTarget)
            return DROPEFFECT_NONE;
        DWORD effect = allowedEffects;
        if (FAILED(folderTarget->DragOver(grfKeyState, pt, &effect)))
            return DROPEFFECT_NONE;
        return effect;
    }

    // Normal tab, empty space: the item joins the corral
    ReleaseFolderTarget(true); // The icon the drag was over, if any
    return hasDropData ? DROPEFFECT_LINK : DROPEFFECT_NONE;
}

HRESULT STDMETHODCALLTYPE CorralDropTarget::DragEnter(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    EndDragSession(); // A previous session that never got its DragLeave/Drop

    // A shell ID list can always be placed: desktop items join the corral, and
    // anything else gets a desktop shortcut. A bare CF_HDROP (no ID list) only
    // helps if it names something that is already on the desktop.
    FORMATETC fmtShellIdList = {ShellIdListFormat(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    hasDropData = (pDataObj->QueryGetData(&fmtShellIdList) == S_OK) || HdropHasDesktopFile(pDataObj);

    dragData = pDataObj;
    dragData->AddRef();
    allowedEffects = *pdwEffect;
    dragKeyState = grfKeyState;

    SetDropDescription(dragData, DROPIMAGE_INVALID); // A folder target below may give its own
    *pdwEffect = EffectAt(grfKeyState, pt);
    Describe(*pdwEffect, pt);
    if (!dropHelper)
        CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dropHelper));
    if (dropHelper)
    {
        POINT p = {pt.x, pt.y};
        dropHelper->DragEnter(owner->hwnd, pDataObj, &p, *pdwEffect);
    }
    LogCorralDrop(L"DragEnter: hasDropData=%d, effect=0x%X", hasDropData, *pdwEffect);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CorralDropTarget::DragOver(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    allowedEffects = *pdwEffect;
    dragKeyState = grfKeyState;
    if (dragData)
        SetDropDescription(dragData, DROPIMAGE_INVALID);
    *pdwEffect = dragData ? EffectAt(grfKeyState, pt) : DROPEFFECT_NONE;
    Describe(*pdwEffect, pt);
    if (dropHelper)
    {
        POINT p = {pt.x, pt.y};
        dropHelper->DragOver(&p, *pdwEffect);
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CorralDropTarget::DragLeave()
{
    LogCorralDrop(L"DragLeave");
    if (dragData)
        SetDropDescription(dragData, DROPIMAGE_INVALID); // Not ours outside the Corral
    if (dropHelper)
        dropHelper->DragLeave();
    if (springExpanded)
        owner->StartHoverCollapse(); // The drop went elsewhere or was cancelled
    springExpanded = false;
    EndDragSession();
    return S_OK;
}

void CorralDropTarget::NotifyHelperOfDrop(IDataObject *data, POINTL pt, DWORD effect)
{
    springExpanded = false; // Dropped here: it stays open until the mouse leaves
    if (dropHelper)
    {
        POINT p = {pt.x, pt.y};
        dropHelper->Drop(data, &p, effect);
    }
}

HRESULT STDMETHODCALLTYPE CorralDropTarget::Drop(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    POINT clientPt = {pt.x, pt.y};
    ScreenToClient(owner->hwnd, &clientPt);

    // Dropped straight onto an inactive tab: that tab takes the drop
    int tab = owner->HitTestTab(clientPt.x, clientPt.y);
    if (tab >= 0 && tab != owner->config.ActiveTabIndex)
        owner->SetActiveTab(tab);

    if (owner->FolderKnownDead())
    {
        // The share went away during the drag: nothing here can take a drop
        *pdwEffect = DROPEFFECT_NONE;
        NotifyHelperOfDrop(pDataObj, pt, *pdwEffect);
        EndDragSession();
        return S_OK;
    }

    // Check if dropped on a corral icon -> shell-execute (open with that icon)
    int hit = owner->HitTestDropIcon(clientPt.x, clientPt.y);

    LogCorralDrop(L"Drop: screen=(%d,%d) client=(%d,%d) hitIcon=%d",
                  pt.x, pt.y, clientPt.x, clientPt.y, hit);

    allowedEffects = *pdwEffect;
    if (hit >= 0 && IconTakesDrops(hit)) // As the cursor showed: see EffectAt
    {
        // The icon's drop target is normally bound from DragOver already. If it
        // is bound here, its DragEnter gets dragKeyState: that is from the last
        // DragOver and still has the mouse button in it, which tells a
        // right-drag (menu) from a left one; grfKeyState no longer does.
        SyncFolderTarget(dragKeyState, pt, true, hit);
        if (folderTarget)
        {
            LogCorralDrop(L"Drop: on icon %d -> its drop target '%s'", hit, folderTargetPath.c_str());
            if (FAILED(folderTarget->Drop(pDataObj, grfKeyState, pt, pdwEffect)))
                *pdwEffect = DROPEFFECT_NONE;
            // Drop ends the target's session; it must not get a DragLeave too.
            ReleaseFolderTarget(false);
            NotifyHelperOfDrop(pDataObj, pt, *pdwEffect);
            EndDragSession();
            return S_OK; // *pdwEffect is what the icon's target did
        }
        LogCorralDrop(L"Drop: icon %d takes no drops", hit);
    }

    // An icon that takes no drops (a document) is just a place in the tab, as
    // in an Explorer window: the drop is for the tab.
    if (owner->GetActiveTab().IsVirtual)
    {
        // Bound only now (a tab brought forward, a share not asked yet): its
        // DragEnter needs the button still in the keys, as for an icon above
        SyncFolderTarget(dragKeyState, pt, true);
        if (folderTarget)
        {
            LogCorralDrop(L"Drop: virtual tab -> folder drop target '%s'", folderTargetPath.c_str());
            HRESULT hr = folderTarget->Drop(pDataObj, grfKeyState, pt, pdwEffect);
            if (FAILED(hr))
                *pdwEffect = DROPEFFECT_NONE;
            // Drop ends the folder target's session; it must not get a DragLeave too.
            ReleaseFolderTarget(false);
            // The folder watcher would pick the new files up; this makes it immediate.
            owner->LoadFiles();
        }
        else
        {
            *pdwEffect = DROPEFFECT_NONE;
        }
    }
    else if (hasDropData)
    {
        *pdwEffect = DROPEFFECT_LINK;
        LogCorralDrop(L"Drop: on empty space -> OnDrop (add to corral)");
        owner->OnDrop(pDataObj);
    }
    else
    {
        *pdwEffect = DROPEFFECT_NONE;
    }

    NotifyHelperOfDrop(pDataObj, pt, *pdwEffect);
    EndDragSession();
    return S_OK;
}

// ============================================================================
// OnDrop - adds the dropped items to the active (non-virtual) tab
// ============================================================================

void CorralWindow::OnDrop(IDataObject *pDataObj)
{
    // A virtual tab is a folder view: CorralDropTarget hands those drops to the
    // folder's own drop target instead.
    if (GetActiveTab().IsVirtual)
        return;

    std::vector<std::string> added;

    auto addEntry = [&](const std::string &entryUtf8)
    {
        if (entryUtf8.empty())
            return;
        auto &files = GetActiveTab().Files;
        if (std::find(files.begin(), files.end(), entryUtf8) != files.end())
            return;
        files.push_back(entryUtf8);
        added.push_back(entryUtf8);
    };

    FORMATETC fmtShellIdList = {ShellIdListFormat(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    bool hasShellIdList = (pDataObj->QueryGetData(&fmtShellIdList) == S_OK);

    // CF_HDROP: only for a source that offers no shell ID list. It carries bare
    // paths, and the desktop shell resolves .lnk shortcuts in it (it gives the
    // target path), so all it can do is take the files that lie on the desktop.
    FORMATETC fmtHdrop = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM stgHdrop = {};

    if (!hasShellIdList && SUCCEEDED(pDataObj->GetData(&fmtHdrop, &stgHdrop)))
    {
        HDROP hDrop = (HDROP)GlobalLock(stgHdrop.hGlobal);
        if (hDrop)
        {
            UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
            ParentMemo memo;
            for (UINT i = 0; i < fileCount; i++)
            {
                wchar_t filePath[MAX_PATH];
                if (!DragQueryFileW(hDrop, i, filePath, MAX_PATH))
                    continue;

                if (IsHdropDesktopFile(filePath, memo))
                    addEntry(WideToUtf8(NameOf(filePath)));
            }
            GlobalUnlock(stgHdrop.hGlobal);
        }
        ReleaseStgMedium(&stgHdrop);
    }

    // Shell ID list: every item as the shell knows it, so it is the one to trust
    // when present. Desktop shortcuts keep their .lnk name here, special items
    // (Recycle Bin, This PC) come as ::{CLSID}, and a file from any other folder
    // gets a desktop shortcut that joins the corral.
    STGMEDIUM stgShellIdList = {};

    if (hasShellIdList && SUCCEEDED(pDataObj->GetData(&fmtShellIdList, &stgShellIdList)))
    {
        CIDA *pida = (CIDA *)GlobalLock(stgShellIdList.hGlobal);
        if (pida && pida->cidl > 0)
        {
            LPCITEMIDLIST pidlParent = (LPCITEMIDLIST)((BYTE *)pida + pida->aoffset[0]);

            ParentMemo memo; // A shell ID list has one parent for all its items
            for (UINT i = 0; i < pida->cidl; i++)
            {
                LPCITEMIDLIST pidlChild = (LPCITEMIDLIST)((BYTE *)pida + pida->aoffset[i + 1]);

                LPITEMIDLIST pidlAbsolute = ILCombine(pidlParent, pidlChild);
                if (!pidlAbsolute)
                    continue;

                // SIGDN_FILESYSPATH gives the actual filesystem path (e.g.
                // "C:\Users\...\Desktop\DexCorral-Register.lnk") without resolving
                // through shortcuts like other SIGDN flags do.
                PWSTR pszPath = nullptr;
                if (SUCCEEDED(SHGetNameFromIDList(pidlAbsolute, SIGDN_FILESYSPATH, &pszPath)) && pszPath)
                {
                    std::wstring fsPath = pszPath;
                    CoTaskMemFree(pszPath);

                    if (IsDesktopItem(fsPath, memo))
                    {
                        addEntry(WideToUtf8(NameOf(fsPath)));
                    }
                    else
                    {
                        std::wstring display;
                        PWSTR pszDisplay = nullptr;
                        if (SUCCEEDED(SHGetNameFromIDList(pidlAbsolute, SIGDN_NORMALDISPLAY, &pszDisplay)) && pszDisplay)
                        {
                            display = pszDisplay;
                            CoTaskMemFree(pszDisplay);
                        }

                        std::wstring shortcut = CreateDesktopShortcut(fsPath, display);
                        LogCorralDrop(L"OnDrop: '%s' is not on the desktop -> shortcut '%s'",
                                      fsPath.c_str(), shortcut.c_str());
                        addEntry(WideToUtf8(shortcut));
                    }
                }
                else
                {
                    // No filesystem path - check for special shell item (::CLSID)
                    PWSTR pszParsing = nullptr;
                    if (SUCCEEDED(SHGetNameFromIDList(pidlAbsolute, SIGDN_DESKTOPABSOLUTEPARSING, &pszParsing)) && pszParsing)
                    {
                        if (pszParsing[0] == L':' && pszParsing[1] == L':')
                        {
                            std::wstring clsid = pszParsing + 2;
                            addEntry("shell:" + WideToUtf8(clsid));
                        }
                        CoTaskMemFree(pszParsing);
                    }
                }

                CoTaskMemFree(pidlAbsolute);
            }
        }
        if (pida)
            GlobalUnlock(stgShellIdList.hGlobal);
        ReleaseStgMedium(&stgShellIdList);
    }

    if (!added.empty())
    {
        if (App::GetInstance())
            App::GetInstance()->RemoveFilesFromOtherCorrals(added, &GetActiveTab());
        LoadFiles();
        if (App::GetInstance())
        {
            App::GetInstance()->SaveConfig();
        }
    }
}
// ============================================================================
// BindIconDropTarget - the shell's drop target of one icon
// ============================================================================

IDropTarget *CorralWindow::BindIconDropTarget(int iconIndex)
{
    if (iconIndex < 0 || iconIndex >= (int)icons.size())
        return nullptr;
    const CorralIcon &icon = icons[iconIndex];
    const std::wstring path = icon.isSpecialIcon ? L"::" + icon.clsid : icon.fullPath;

    // What Explorer does for a drop on an item: an exe opens the file, a folder
    // moves or copies it, a shortcut hands it to its target. A document has none.
    IShellItem *item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) || !item)
        return nullptr;
    IDropTarget *target = nullptr;
    if (FAILED(item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&target))))
        target = nullptr;
    item->Release();
    return target;
}

bool CorralWindow::CorralShellTakesDropAt(POINT screenPt, IDataObject *data, DWORD keyState)
{
    App *app = App::GetInstance();
    if (!app || !data)
        return false;
    HWND root = GetAncestor(WindowFromPoint(screenPt), GA_ROOT);
    for (const auto &corral : app->GetCorrals())
    {
        if (corral->GetHWND() != root)
            continue;
        // As CorralDropTarget::EffectAt decides, so the result is what the cursor showed
        POINT client = screenPt;
        ScreenToClient(root, &client);
        // An inactive tab: EffectAt shows what that tab would take
        const int tab = corral->HitTestTab(client.x, client.y);
        if (tab >= 0 && tab != corral->config.ActiveTabIndex && tab < (int)corral->config.Tabs.size())
            return corral->config.Tabs[tab].IsVirtual;
        const int hit = corral->HitTestDropIcon(client.x, client.y);
        if (hit >= 0 && corral->FolderAnswers()) // Binding blocks on a share that does not answer
        {
            if (IDropTarget *target = corral->BindIconDropTarget(hit))
            {
                DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
                bool takes = false;
                if (SUCCEEDED(target->DragEnter(data, keyState | MK_LBUTTON, {screenPt.x, screenPt.y}, &effect)))
                {
                    takes = effect != DROPEFFECT_NONE;
                    target->DragLeave();
                }
                target->Release();
                if (takes)
                    return true;
            }
        }
        return corral->GetActiveTab().IsVirtual;
    }
    return false;
}

bool CorralWindow::DesktopIconTakesDropsAt(POINT screenPt, IDataObject *data, DWORD keyState)
{
    const std::wstring name = DesktopIcons::GetVisibleIconParsingNameAt(screenPt.x, screenPt.y);
    if (name.empty())
        return false;

    if (data)
    {
        // The release: the icon itself says whether it takes these files. Every
        // shortcut has a drop target, but one to a document refuses them.
        bool takes = false;
        if (IDropTarget *target = BindFolderDropTarget(name))
        {
            DWORD effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
            if (SUCCEEDED(target->DragEnter(data, keyState | MK_LBUTTON, {screenPt.x, screenPt.y}, &effect)))
            {
                takes = effect != DROPEFFECT_NONE;
                target->DragLeave();
            }
            target->Release();
        }
        LogCorralDrop(L"DesktopIconTakesDropsAt: '%s' -> %d", name.c_str(), takes);
        return takes;
    }

    // Mouse moves come fast and binding is not free: reuse the answer for the
    // same icon while asked again within a second (one drag), else ask anew.
    static std::wstring asked;
    static bool answer = false;
    static DWORD askedAt = 0;
    if (name != asked || GetTickCount() - askedAt > 1000)
    {
        IDropTarget *target = BindFolderDropTarget(name);
        answer = target != nullptr;
        if (target)
            target->Release();
        asked = name;
    }
    askedAt = GetTickCount();
    return answer;
}

// ============================================================================
// Icon reordering
// ============================================================================

void CorralWindow::OnIconDrag(int x, int y)
{
    if (!isDraggingIcon || draggedIconIndex < 0)
        return;

    // Find which icon slot we're over (not one scrolled out under the header)
    int newDropTarget = HitTestIcon(x, y);

    // Over one of this corral's other tabs: dropping there moves the icons to it.
    // The tab's reorder grip doubles as the "you are over this tab" cue.
    int tabUnderCursor = HitTestTab(x, y);
    bool canTakeIcons = tabUnderCursor >= 0 && tabUnderCursor != config.ActiveTabIndex &&
                        !config.Tabs[tabUnderCursor].IsVirtual && !GetActiveTab().IsVirtual;
    int newHoveredTab = canTakeIcons ? tabUnderCursor : -1;

    if (newDropTarget != dropTargetIndex || newHoveredTab != hoveredTab)
    {
        dropTargetIndex = newDropTarget;
        hoveredTab = newHoveredTab;
        UpdateLayeredContent();
    }

    // Track if we're outside this corral (for drag-out detection). This test uses
    // the raw client point, not the scroll-adjusted one above — clientRect is in
    // unscrolled client coordinates, so adding scrollPosition would report a drag
    // near the bottom of a scrolled corral as having left the window.
    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    POINT clientPt = {x, y};
    iconDragOutside = !PtInRect(&clientRect, clientPt);
}

// ============================================================================
// Shell drag out of a corral
// ============================================================================

namespace
{
    /// Drop source for a drag out of a normal tab. A release over a corral or the
    /// desktop is cancelled as an OLE drop: OnIconDragEnd handles those (reorder,
    /// other corral, back to the desktop), and Explorer must not act on them too.
    /// Over a desktop icon that takes drops the drop goes ahead: the desktop's
    /// own target hands it to that icon (moves, recycles, opens with).
    class CorralDropSource : public IDropSource
    {
    public:
        bool releasedAtHome = false;
        IDataObject *data = nullptr; // What is dragged; outlives the drag loop

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppvObject) override
        {
            if (riid == IID_IUnknown || riid == IID_IDropSource)
            {
                *ppvObject = static_cast<IDropSource *>(this);
                AddRef();
                return S_OK;
            }
            *ppvObject = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refCount); }
        ULONG STDMETHODCALLTYPE Release() override
        {
            LONG count = InterlockedDecrement(&refCount);
            if (count == 0)
                delete this;
            return count;
        }

        HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escapePressed, DWORD keyState) override
        {
            if (escapePressed)
                return DRAGDROP_S_CANCEL;
            if (keyState & MK_LBUTTON)
                return S_OK;

            POINT pt;
            GetCursorPos(&pt);
            App *app = App::GetInstance();
            // On a Corral or the desktop the drag comes home (OnIconDragEnd puts
            // it in place), unless the spot hands it to the shell, as the cursor showed
            if (app && app->IsPointOnCorralOrDesktop(pt) &&
                !CorralWindow::DesktopIconTakesDropsAt(pt, data, keyState) &&
                !CorralWindow::CorralShellTakesDropAt(pt, data, keyState))
            {
                releasedAtHome = true;
                return DRAGDROP_S_CANCEL;
            }
            return DRAGDROP_S_DROP;
        }
        HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

    private:
        LONG refCount = 1;
    };
} // namespace

void CorralWindow::StartShellDrag()
{
    std::vector<int> dragged = GetDraggedIconIndices();
    int draggedIndex = draggedIconIndex;
    bool isVirtual = GetActiveTab().IsVirtual;

    // The shell's drag loop takes over the mouse from here: the button-up never
    // reaches this window, so end our own click/drag tracking first.
    draggedIconIndex = -1;
    dropTargetIndex = -1;
    isDraggingIcon = false;
    iconDragOutside = false;
    ReleaseCapture();

    if (dragged.empty())
        return;

    // One data object for the whole selection. An item array, because a normal
    // tab mixes parents: the user's desktop, the public desktop, special items.
    std::vector<LPITEMIDLIST> fullPidls;
    for (int i : dragged)
    {
        LPITEMIDLIST pidl = nullptr;
        if (!icons[i].fullPath.empty() &&
            SUCCEEDED(SHParseDisplayName(icons[i].fullPath.c_str(), nullptr, &pidl, 0, nullptr)) && pidl)
        {
            fullPidls.push_back(pidl);
        }
    }

    IDataObject *dataObject = nullptr;
    if (!fullPidls.empty())
    {
        IShellItemArray *items = nullptr;
        if (SUCCEEDED(SHCreateShellItemArrayFromIDLists((UINT)fullPidls.size(),
                                                        (LPCITEMIDLIST *)fullPidls.data(), &items)) && items)
        {
            if (FAILED(items->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&dataObject))))
                dataObject = nullptr;
            items->Release();
        }
    }

    bool releasedAtHome = false;
    if (dataObject)
    {
        // SHDoDragDrop supplies the drag image (and, for a virtual tab, the drop
        // source) and runs the modal drag loop. Move, copy and link are all
        // offered; the drop target and the modifier keys pick one, as for a drag
        // out of an Explorer window.
        CorralDropSource *source = isVirtual ? nullptr : new CorralDropSource();
        if (source)
            source->data = dataObject;
        DWORD effect = DROPEFFECT_NONE;
        // While the drag runs, none of these may be its own drop target (HitTestDropIcon)
        for (int i : dragged)
            shellDragPaths.push_back(icons[i].fullPath);
        HRESULT hr = SHDoDragDrop(hwnd, dataObject, source,
                                  DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
        shellDragPaths.clear();
        LogCorralDrop(L"StartShellDrag: %zu item(s), hr=0x%08X effect=0x%X", fullPidls.size(), hr, effect);
        if (source)
        {
            releasedAtHome = source->releasedAtHome;
            source->Release();
        }
        dataObject->Release();
    }

    for (LPITEMIDLIST pidl : fullPidls)
        CoTaskMemFree(pidl);

    // The drag loop can leave the corral above other windows
    PinToBandTop();

    if (releasedAtHome)
    {
        // Back over a corral or the desktop: finish as the internal drag it began as
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        draggedIconIndex = draggedIndex;
        isDraggingIcon = true;
        OnIconDrag(pt.x, pt.y);
        OnIconDragEnd();
        return;
    }

    // A move has taken files out of the folder (or off the desktop). The watcher
    // would catch up; this is immediate.
    LoadFiles();
}

std::vector<int> CorralWindow::GetDraggedIconIndices() const
{
    if (draggedIconIndex < 0 || draggedIconIndex >= (int)icons.size())
        return {};
    // A drag that starts on a selected icon carries the whole selection
    if (selection.size() > 1 && IsSelected(draggedIconIndex))
        return GetSelectedIndices();
    return {draggedIconIndex};
}

bool CorralWindow::IsIconBeingDragged(int index) const
{
    if (!isDraggingIcon)
        return false;
    if (index == draggedIconIndex)
        return true;
    return selection.size() > 1 && IsSelected(draggedIconIndex) && IsSelected(index);
}

void CorralWindow::OnIconDragEnd()
{
    std::vector<int> dragged = GetDraggedIconIndices();

    // Virtual tabs show a folder; their icons have no place in Files to move.
    if (!isDraggingIcon || dragged.empty() || GetActiveTab().IsVirtual)
    {
        isDraggingIcon = false;
        draggedIconIndex = -1;
        dropTargetIndex = -1;
        iconDragOutside = false;
        hoveredTab = -1;
        return;
    }

    // Work on config names, in on-screen order, rather than on indices: the icon
    // list is shorter than Files whenever a listed file has gone missing.
    std::vector<std::string> names;
    for (int i : dragged)
        names.push_back(icons[i].fileName);

    auto &files = GetActiveTab().Files;
    auto removeDraggedFromTab = [&]()
    {
        for (const std::string &name : names)
            files.erase(std::remove(files.begin(), files.end(), name), files.end());
    };

    App *app = App::GetInstance();

    POINT screenPt;
    GetCursorPos(&screenPt);

    // One of this corral's own inactive tabs under the cursor, or -1
    POINT ownPt = screenPt;
    ScreenToClient(hwnd, &ownPt);
    int ownTab = iconDragOutside ? -1 : HitTestTab(ownPt.x, ownPt.y);
    if (ownTab == config.ActiveTabIndex)
        ownTab = -1;

    const bool onOtherIcon = dropTargetIndex >= 0 && dropTargetIndex < (int)icons.size() &&
                             std::find(dragged.begin(), dragged.end(), dropTargetIndex) == dragged.end();
    // Released on the empty space after the last icon: the block goes to the end
    const bool toEnd = dropTargetIndex < 0 && !icons.empty() &&
                       ownPt.y >= GetIconAreaTop() &&
                       LayoutMath::IsPastLastCell(icons.back().rect, {ownPt.x, ownPt.y + scrollPosition});

    // Check if dragged outside the corral
    if (iconDragOutside)
    {

        // Check if dropped on another corral: the one the user sees on top there.
        // One with a dialog open (disabled) takes nothing, and the icons stay put.
        CorralWindow *targetCorral = nullptr;
        bool overDisabledCorral = false;

        if (app)
        {
            HWND root = GetAncestor(WindowFromPoint(screenPt), GA_ROOT);
            for (const auto &other : app->GetCorrals())
            {
                if (other.get() != this && other->GetHWND() == root)
                {
                    if (IsWindowEnabled(root))
                        targetCorral = other.get();
                    else
                        overDisabledCorral = true;
                    break;
                }
            }
        }

        if (targetCorral)
        {
            // Dropped on one of the target's tabs: that tab; anywhere else: the
            // one it is showing.
            POINT targetPt = screenPt;
            ScreenToClient(targetCorral->GetHWND(), &targetPt);
            int targetTab = targetCorral->HitTestTab(targetPt.x, targetPt.y);
            if (targetTab < 0)
                targetTab = targetCorral->config.ActiveTabIndex;

            // A virtual tab cannot hold desktop icons. Leave them where they are
            // rather than taking them out of this corral and adding them nowhere.
            if (targetTab >= 0 && targetTab < (int)targetCorral->config.Tabs.size() &&
                !targetCorral->config.Tabs[targetTab].IsVirtual)
            {
                removeDraggedFromTab();
                targetCorral->AddFilesToTab(names, targetTab);
                ClearSelection();
                LoadFiles();
                if (app)
                {
                    app->SaveConfig();
                }
            }
        }
        else if (!overDisabledCorral)
        {
            // Dropped outside all corrals - remove from this corral (back to desktop)
            removeDraggedFromTab();
            ClearSelection();
            LoadFiles();
            if (app)
            {
                app->SaveConfig();
                app->UpdateHookHiddenIcons();

                // Position the icons at the drop location on the desktop,
                // identified canonically so a name-twin can't be moved instead
                HWND hListView = DesktopIcons::GetDesktopListView();
                if (hListView)
                {
                    POINT clientPt = screenPt;
                    ScreenToClient(hListView, &clientPt);

                    // Several icons are laid out in rows from the drop point, one
                    // desktop grid cell apart, so they do not land on one spot.
                    DWORD spacing = (DWORD)SendMessageW(hListView, LVM_GETITEMSPACING, FALSE, 0);
                    int stepX = LOWORD(spacing) > 0 ? LOWORD(spacing) : Dpi(76);
                    int stepY = HIWORD(spacing) > 0 ? HIWORD(spacing) : Dpi(100);
                    RECT listRect = {};
                    GetClientRect(hListView, &listRect);

                    std::vector<IconPositionRequest> requests;
                    int px = clientPt.x;
                    int py = clientPt.y;
                    for (const std::string &name : names)
                    {
                        IconPositionRequest req;
                        if (CorralWindow::IsSpecialIconEntry(name))
                        {
                            std::wstring clsid = CorralWindow::GetSpecialIconClsid(name);
                            req.displayName = DesktopIcons::GetSpecialIconDisplayName(clsid);
                            req.parsingName = L"::" + clsid;
                        }
                        else
                        {
                            std::wstring wFileName = Utf8ToWide(name);
                            std::wstring fullPath = GetDesktopPath() + L"\\" + wFileName;
                            if (GetFileAttributesW(fullPath.c_str()) == INVALID_FILE_ATTRIBUTES)
                            {
                                std::wstring pubPath = GetPublicDesktopPath() + L"\\" + wFileName;
                                if (GetFileAttributesW(pubPath.c_str()) != INVALID_FILE_ATTRIBUTES)
                                    fullPath = pubPath;
                            }
                            req.parsingName = fullPath;
                            req.displayName = DesktopIcons::GetShellDisplayName(fullPath);
                        }

                        if (req.displayName.empty() && req.parsingName.empty())
                            continue;

                        req.pt = {px, py};
                        requests.push_back(req);

                        px += stepX;
                        if (px + stepX > listRect.right)
                        {
                            px = clientPt.x;
                            py += stepY;
                        }
                    }

                    if (!requests.empty())
                        DesktopIcons::PositionIconsByPath(requests);
                }
            }
        }
    }
    else if (ownTab >= 0)
    {
        // Dropped on another tab of this corral
        MoveEntriesToTab(names, ownTab);
    }
    else if (onOtherIcon || toEnd)
    {
        // Reorder within corral: the dragged block goes in front of the icon it
        // was dropped on, or to the end when dropped past the last one, keeping
        // its own order.
        std::string targetName = onOtherIcon ? icons[dropTargetIndex].fileName : std::string();
        removeDraggedFromTab();
        auto insertAt = onOtherIcon ? std::find(files.begin(), files.end(), targetName) : files.end();
        files.insert(insertAt, names.begin(), names.end());

        LoadFiles();

        // Indices changed with the reorder: keep the moved icons selected
        if (names.size() > 1)
        {
            ClearSelection();
            for (int i = 0; i < (int)icons.size(); i++)
            {
                if (std::find(names.begin(), names.end(), icons[i].fileName) != names.end())
                    selection.insert(i);
            }
            if (!selection.empty())
            {
                selectedIcon = *selection.begin();
                selectionAnchor = selectedIcon;
            }
        }

        if (app)
        {
            app->SaveConfig();
        }
    }

    isDraggingIcon = false;
    draggedIconIndex = -1;
    dropTargetIndex = -1;
    iconDragOutside = false;
    hoveredTab = -1;
    UpdateLayeredContent();
}

void CorralWindow::AddFilesToTab(const std::vector<std::string> &names, int tabIndex)
{
    if (tabIndex < 0 || tabIndex >= (int)config.Tabs.size() || config.Tabs[tabIndex].IsVirtual)
        return;

    auto &files = config.Tabs[tabIndex].Files;
    for (const std::string &name : names)
    {
        if (!name.empty() && std::find(files.begin(), files.end(), name) == files.end())
            files.push_back(name);
    }

    if (tabIndex == config.ActiveTabIndex)
        LoadFiles();
}

void CorralWindow::MoveEntriesToTab(const std::vector<std::string> &names, int tabIndex)
{
    if (tabIndex < 0 || tabIndex >= (int)config.Tabs.size() || tabIndex == config.ActiveTabIndex)
        return;
    if (GetActiveTab().IsVirtual || config.Tabs[tabIndex].IsVirtual)
        return;

    auto &from = GetActiveTab().Files;
    for (const std::string &name : names)
        from.erase(std::remove(from.begin(), from.end(), name), from.end());

    AddFilesToTab(names, tabIndex);
    ClearSelection();
    LoadFiles();

    if (App::GetInstance())
        App::GetInstance()->SaveConfig();
}

std::vector<std::string> CorralWindow::GetActionEntries(int iconIndex) const
{
    std::vector<std::string> names;
    if (iconIndex < 0 || iconIndex >= (int)icons.size())
        return names;

    if (selection.size() > 1 && IsSelected(iconIndex))
    {
        for (int i : GetSelectedIndices())
            names.push_back(icons[i].fileName);
    }
    else
    {
        names.push_back(icons[iconIndex].fileName);
    }
    return names;
}