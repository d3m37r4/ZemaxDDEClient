#include "gui/window_chrome.h"

// Internal API: ButtonBehavior on an explicit rect is the only way to place
// interactive widgets in the title bar (see titleBarButton comment below).
#include "imgui_internal.h"

#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/viewport_placement.h"
#include "app/config_path.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace gui::chrome {

namespace {

// Shelf tiles are re-pushed every frame while their window stays minimized;
// entries a few frames stale belong to a window whose push site stopped
// running (data invalidated, panel hidden via the View menu) and are pruned
// instead of requiring explicit removal hooks.
constexpr unsigned kStaleFrameGap = 3;

// Layout of the "adaptive taskbar": nearly the whole window width is avail-
// able to the tiles (a small right margin keeps the strip clear of the
// status bar's right-side controls); they split it evenly, narrowing as new
// ones are added; once the minimum width is reached, tiles wrap to extra
// lines.
constexpr float SHELF_TILE_MIN_WIDTH = 90.0f;
constexpr float SHELF_TILE_MAX_WIDTH = 220.0f;
constexpr float SHELF_MAX_WIDTH_RATIO = 0.9f;
constexpr float SHELF_TILE_GAP = 4.0f;
constexpr float SHELF_ROW_GAP = 2.0f;
constexpr float SHELF_TILE_TEXT_INSET = 8.0f;

struct ShelfItem {
    const void* token = nullptr;
    std::string title;
    unsigned lastSeenFrame = 0;
};

std::unordered_map<const void*, State>& registry() {
    static std::unordered_map<const void*, State> map;
    return map;
}

std::vector<ShelfItem>& shelfItems() {
    static std::vector<ShelfItem> items;
    return items;
}

float& storedShelfHeight() {
    static float height = 0.0f;
    return height;
}

float& storedBottomBlockHeight() {
    static float height = 0.0f;
    return height;
}

State& state(const void* token) {
    return registry()[token];
}

std::unordered_map<const void*, std::string>& persistentKeys() {
    static std::unordered_map<const void*, std::string> map;
    return map;
}

std::unordered_map<std::string, State>& pendingLoaded() {
    static std::unordered_map<std::string, State> map;
    return map;
}

std::unordered_map<const void*, std::function<void()>>& closeHandlers() {
    static std::unordered_map<const void*, std::function<void()>> map;
    return map;
}

void pruneShelf() {
    const unsigned now = ImGui::GetFrameCount();
    auto& items = shelfItems();
    items.erase(std::remove_if(items.begin(), items.end(),
                    [now](const ShelfItem& i) {
                        return (now - i.lastSeenFrame) > kStaleFrameGap;
                    }),
        items.end());
}

struct ShelfLayout {
    float tileWidth = 0.0f;
    int perRow = 1;
    int rows = 1;
};

ShelfLayout shelfLayout(int count) {
    const float minW = ImGuiUtils::DpiScale(SHELF_TILE_MIN_WIDTH);
    const float maxW = ImGuiUtils::DpiScale(SHELF_TILE_MAX_WIDTH);
    const float availW = ImGui::GetMainViewport()->Size.x * SHELF_MAX_WIDTH_RATIO;
    ShelfLayout l;
    const int perRowCap = std::max(1, int(availW / minW));
    if (count <= perRowCap) {
        // All tiles fit one row: each added tile narrows all of them (down
        // to the shared even share); few tiles stay capped at the max width.
        l.perRow = count;
        l.tileWidth = std::clamp(availW / float(count), minW, maxW);
    } else {
        l.perRow = perRowCap;
        l.tileWidth = minW;
    }
    l.rows = (count + l.perRow - 1) / l.perRow;
    return l;
}

/// Stroke width for the title-bar glyphs: identical to CloseButton's cross
/// (imgui_widgets.cpp:937) so all three buttons share one visual weight.
/// _MainScale is the same DPR factor CloseButton inherits, hence the access
/// despite the upstream "do not use" note.
float glyphThickness() {
    return 1.0f * static_cast<float>(static_cast<int>(ImGui::GetStyle()._MainScale));
}

void drawMinimizeGlyph(ImDrawList* dl, const ImVec2& center, float extent, ImU32 color) {
    // Slightly narrower than the glyph box, mirroring the Windows dash look.
    dl->AddLine(ImVec2(center.x - extent * 0.9f, center.y),
        ImVec2(center.x + extent * 0.9f, center.y), color, glyphThickness());
}

/// The CloseButton cross (imgui_widgets.cpp:936-938), drawn with the same
/// metrics for the shelf tile controls.
void drawCloseGlyph(ImDrawList* dl, const ImVec2& center, float extent, ImU32 color) {
    dl->AddLine(ImVec2(center.x + extent, center.y + extent),
        ImVec2(center.x - extent, center.y - extent), color, glyphThickness());
    dl->AddLine(ImVec2(center.x + extent, center.y - extent),
        ImVec2(center.x - extent, center.y + extent), color, glyphThickness());
}

/// Square outline, the Windows "maximize" glyph; with a square shifted
/// up-right behind it when the window is maximized ("restore" glyph).
void drawWindowRects(ImDrawList* dl, const ImVec2& center, float extent, ImU32 color,
                     bool withBackSquare) {
    if (withBackSquare) {
        // Windows restore: the back square sits up-right of the front one.
        const float shift = extent * 0.35f;
        dl->AddRect(ImVec2(center.x + shift - extent, center.y - shift - extent),
            ImVec2(center.x + shift + extent, center.y - shift + extent),
            color, 0.0f, 0, glyphThickness());
    }
    dl->AddRect(ImVec2(center.x - extent, center.y - extent),
        ImVec2(center.x + extent, center.y + extent), color, 0.0f, 0,
        glyphThickness());
}

/// Interactive square in the title bar, replicating the CloseButton pattern
/// (imgui_widgets.cpp:907). An item submitted here sits above the content
/// clip, so an InvisibleButton would be culled by ItemAdd -> IsClippedEx and
/// never react. ButtonBehavior on the explicit rect bypasses that and claims
/// HoveredId/ActiveId mid-frame, which keeps the end-of-frame window-move
/// logic (UpdateMouseMovingWindowEndFrame) from turning the click into a
/// title-bar drag. The ItemAdd result is ignored on purpose - like
/// close/collapse buttons, ours must react while clipped.
///
/// IMPORTANT: must be called inside a window-scope clip pushed by the caller
/// (PushClipRect over the whole window). IsMouseHoveringRect() - used by
/// ItemHoverable for the hit test - clips its rect against
/// CurrentWindow->ClipRect, which after Begin() is the content-only region
/// below the title bar (PushClipRect(InnerClipRect), imgui.cpp:8888); our
/// button rects sit above it and would never pass. ImGui's own title-bar
/// buttons run inside Begin() BEFORE that clip is applied - we recreate
/// their environment here.
bool titleBarButton(const ImVec2& pos, const char* str_id, float size) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImGuiID id = window->GetID(str_id);
    const ImRect bb(pos, ImVec2(pos.x + size, pos.y + size));

    (void)ImGui::ItemAdd(bb, id);
    bool hovered = false;
    bool held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held,
        ImGuiButtonFlags_None);
    if (hovered || held) {
        window->DrawList->AddRectFilled(bb.Min, bb.Max,
            ImGui::GetColorU32(held ? ImGuiCol_ButtonActive
                                    : ImGuiCol_ButtonHovered));
    }
    return pressed;
}

/// Cuts the label to the available pixel width with an ellipsis; assumes
/// @p label already ends with "..." when called.
std::string truncateToWidth(ImFont* font, float fontSize, float avail,
    const std::string& title) {
    if (font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, title.c_str()).x <= avail) {
        return title;
    }
    std::string label = title + "...";
    while (label.size() > 4
        && font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label.c_str()).x > avail) {
        // Drop one full UTF-8 code point before the ellipsis tail: erasing a
        // single byte split Cyrillic letters and the degree sign (0xC2 0xB0).
        size_t cut = label.size() - 4;
        while (cut > 0 && (static_cast<unsigned char>(label[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        label.erase(cut, label.size() - 4 - cut + 1);
    }
    return label;
}

} // namespace

void setCloseHandler(const void* token, std::function<void()> onClose) {
    auto& handlers = closeHandlers();
    // Register once per stable token: callers invoke this every frame, and
    // replacing the function object each frame only churns the heap.
    if (handlers.find(token) != handlers.end()) {
        return;
    }
    handlers.emplace(token, std::move(onClose));
}

bool minimizedAndShelved(const void* token, std::string_view title) {
    State& st = state(token);
    if (!st.minimized) {
        return false;
    }
    auto& items = shelfItems();
    for (auto& i : items) {
        if (i.token == token) {
            i.title.assign(title);
            i.lastSeenFrame = ImGui::GetFrameCount();
            return true;
        }
    }
    items.push_back({token, std::string(title), unsigned(ImGui::GetFrameCount())});
    return true;
}

void applyFrameRect(const void* token) {
    State& st = state(token);
    // A window in its own OS window owns its rect: the platform places it and
    // ImGui follows the platform geometry, so nothing is forced here.
    if (st.ownWindow) {
        return;
    }
    if (st.maximized) {
        // Dock area: below the menu bar, above the status bar + shelf. The
        // bottom block height is reported by the status bar every frame.
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float menuBar = ImGui::GetFrameHeight();
        ImGui::SetNextWindowPos(
            ImVec2(vp->Pos.x, vp->Pos.y + menuBar), ImGuiCond_Always);
        ImGui::SetNextWindowSize(
            ImVec2(vp->Size.x, vp->Size.y - menuBar - storedBottomBlockHeight()),
            ImGuiCond_Always);
        return;
    }
    if (st.wantRestoreRect) {
        ImGui::SetNextWindowPos(st.restorePos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(st.restoreSize, ImGuiCond_Always);
        st.wantRestoreRect = false;
    }
}

bool isMaximized(const void* token) {
    return state(token).maximized;
}

void setBottomBlockHeight(float height) {
    storedBottomBlockHeight() = height;
}

void drawTitleBarButtons(const void* token, bool* open) {
    // The open flag belongs to the caller: minimize never closes the window,
    // it only hides it behind the shelf tile.
    (void)open;
    State& st = state(token);
    if (ImGui::IsWindowDocked()) {
        // The dock node owns the geometry and its tab owns the close button;
        // a floating-period state must not reassert itself on the next undock.
        if (st.maximized || st.minimized || st.wantRestoreRect) {
            st.maximized = false;
            st.minimized = false;
            st.wantRestoreRect = false;
        }
        return;
    }

    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // A window in its own OS window is placed by the platform helpers, not by
    // the dock-area rect: a maximize state taken in the main viewport must not
    // drag it back there.
    ImGuiViewport* windowViewport = ImGui::GetWindowViewport();
    const bool ownWindow = windowViewport != nullptr &&
                           windowViewport != ImGui::GetMainViewport();
    if (ownWindow) {
        st.maximized = false;
        st.wantRestoreRect = false;
    }
    st.ownWindow = ownWindow;
    if (ownWindow) {
        // The ImGui window is the source of truth here: ImGui moves and resizes
        // the platform window itself, which keeps viewport->Pos in step, and
        // io.MousePos is derived from that - driving the OS window directly left
        // it stale and the hit areas drifted from the cursor.
        const placement::Rect work = placement::workAreaOf(windowViewport);
        placement::Rect rect{};
        if (!placement::takePlacement(windowViewport, rect)) {
            // Only an oversized window is corrected: a layout stored by an
            // earlier session can be larger than the monitor, which leaves the
            // title bar and the resize grip out of reach. A window that is
            // merely dragged past the edge must stay under the mouse - pinning
            // it there would leave the content standing while the OS window
            // keeps moving, and never while the button is down.
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const int w = static_cast<int>(window->SizeFull.x);
                const int h = static_cast<int>(window->SizeFull.y);
                if (work.w > 0 && work.h > 0 && (w > work.w || h > work.h)) {
                    rect = {static_cast<int>(window->Pos.x), static_cast<int>(window->Pos.y), w, h};
                    if (rect.w > work.w) rect.w = work.w;
                    if (rect.h > work.h) rect.h = work.h;
                    if (rect.x < work.x) rect.x = work.x;
                    if (rect.y < work.y) rect.y = work.y;
                    if (rect.x + rect.w > work.x + work.w) rect.x = work.x + work.w - rect.w;
                    if (rect.y + rect.h > work.y + work.h) rect.y = work.y + work.h - rect.h;
                }
            }
        }
        if (rect.w > 0 && rect.h > 0) {
            const ImVec2 decorations(window->SizeFull.x - window->Size.x,
                                     window->SizeFull.y - window->Size.y);
            const ImVec2 target(static_cast<float>(rect.w) - decorations.x,
                                static_cast<float>(rect.h) - decorations.y);
            if (std::fabs(target.x - window->Size.x) > 0.5f ||
                std::fabs(target.y - window->Size.y) > 0.5f) {
                ImGui::SetWindowSize(target);
            }
            const ImVec2 position(static_cast<float>(rect.x), static_cast<float>(rect.y));
            if (std::fabs(position.x - window->Pos.x) > 0.5f ||
                std::fabs(position.y - window->Pos.y) > 0.5f) {
                ImGui::SetWindowPos(position);
            }
        }
    }
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImRect title = window->TitleBarRect();
    const float btnSz = ImGui::GetFontSize();
    const ImU32 glyphColor = ImGui::GetColorU32(ImGuiCol_Text);
    // Glyph extent identical to CloseButton's cross_extent
    // (imgui_widgets.cpp:936): all three buttons share one in-glyph box.
    const float extent = btnSz * 0.5f * 0.7071f - 1.0f;

    // Same layout math as RenderWindowTitleBarContents (imgui.cpp:7865): the
    // close square is FontSize wide, anchored FramePadding.x from the window
    // right edge; our buttons reuse its FontSize + ItemInnerSpacing pitch
    // leftwards, maximize nearest to the close button (Windows order x-□-−).
    const ImVec2 closePos(title.Max.x - style.FramePadding.x - btnSz,
        title.Min.y + style.FramePadding.y);
    const float pitch = btnSz + style.ItemInnerSpacing.x;
    const ImVec2 maximizePos(closePos.x - pitch, closePos.y);
    const ImVec2 minimizePos(closePos.x - 2.0f * pitch, closePos.y);
    const ImVec2 maximizeCenter(maximizePos.x + btnSz * 0.5f,
        maximizePos.y + btnSz * 0.5f);
    const ImVec2 minimizeCenter(minimizePos.x + btnSz * 0.5f,
        minimizePos.y + btnSz * 0.5f);

    // Everything below (buttons + glyphs) lives in the title bar, outside
    // the window ClipRect the content gets after Begin() — and worse,
    // IsMouseHoveringRect() shrinks its hit test by exactly that ClipRect,
    // which is why the buttons would stay dead and the click would fall
    // through into a title-bar drag. Push a full-window clip to recreate the
    // environment ImGui's own close button has inside Begin(), pop it before
    // the content is rendered.
    const ImVec2 winPos = window->Pos;
    const ImVec2 winMax(winPos.x + window->SizeFull.x,
        winPos.y + window->SizeFull.y);
    ImGui::PushClipRect(winPos, winMax, false);

    if (titleBarButton(maximizePos, "##Maximize", btnSz)) {
        if (ownWindow) {
            // The panel's own screen rect is what a later restore returns to;
            // the queued work-area rect is applied by the block above on the
            // next frame, so ImGui resizes its platform window itself.
            placement::toggleMaximize(windowViewport,
                {static_cast<int>(window->Pos.x), static_cast<int>(window->Pos.y),
                 static_cast<int>(window->SizeFull.x), static_cast<int>(window->SizeFull.y)});
        } else if (!st.maximized) {
            st.restorePos = window->Pos;
            st.restoreSize = window->Size;
            st.maximized = true;
        } else {
            st.maximized = false;
            st.wantRestoreRect = true;
        }
    }
    if (titleBarButton(minimizePos, "##Minimize", btnSz)) {
        // Preserve the maximized flag: restore brings the window back into
        // the state it was minimized from (floating rect covers the rest).
        if (!st.maximized) {
            st.restorePos = window->Pos;
            st.restoreSize = window->Size;
        }
        st.minimized = true;
    }

    // Glyphs live in the title bar, outside the content clip the window draw
    // list has after Begin(); the full-window clip pushed above also covers
    // them.
    ImDrawList* dl = window->DrawList;
    drawWindowRects(dl, maximizeCenter, extent, glyphColor,
                    ownWindow ? placement::isMaximized(windowViewport) : st.maximized);
    drawMinimizeGlyph(dl, minimizeCenter, extent, glyphColor);
    ImGui::PopClipRect();
}

float currentShelfHeight() {
    pruneShelf();
    auto& items = shelfItems();
    if (items.empty()) {
        storedShelfHeight() = 0.0f;
        return 0.0f;
    }
    const ShelfLayout l = shelfLayout(int(items.size()));
    const float tileH = ImGui::GetFrameHeight();
    const float rowGap = ImGuiUtils::DpiScale(SHELF_ROW_GAP);
    // One gap above and below the tiles keeps the strip breathing.
    const float h = float(l.rows) * tileH + float(l.rows + 1) * rowGap;
    storedShelfHeight() = h;
    return h;
}

void renderShelf() {
    // Self-sufficient strip height: computeStatusBarHeight() no longer
    // includes the shelf (it must stay constant for dock-area layout), so the
    // overlay refreshes pruning and its cached height here.
    currentShelfHeight();
    auto& items = shelfItems();
    if (items.empty() || storedShelfHeight() <= 0.0f) {
        return;
    }
    // The strip is a transparent overlay hovering over the bottom edge of
    // floating windows, right above the status bar: it never reserves layout
    // height, so windows under it keep their size (user requirement).
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 winPos(vp->Pos.x,
        vp->Pos.y + vp->Size.y - storedBottomBlockHeight()
            - storedShelfHeight());
    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(
        ImVec2(vp->Size.x, storedShelfHeight()), ImGuiCond_Always);
    ImGui::SetNextWindowViewport(vp->ID);

    if (!ImGui::Begin("##WindowShelf", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus)) {
        ImGui::End();
        return;
    }
    // Render draw order within a viewport is g.Windows display order
    // (imgui.cpp:6562), NOT submission order: any window the user clicks
    // gets BringWindowToDisplayFront (imgui.cpp:13925) and starts drawing
    // on top of this strip, burying the tiles under overlapping floating
    // window bottoms. Re-assert front placement every frame; yield to an
    // open modal so dialogs stay above the strip.
    if (ImGui::GetTopMostAndVisiblePopupModal() == nullptr) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    }

    const float gap = ImGuiUtils::DpiScale(SHELF_TILE_GAP);
    const float rowGap = ImGuiUtils::DpiScale(SHELF_ROW_GAP);
    const float tileH = ImGui::GetFrameHeight();
    const float inset = ImGuiUtils::DpiScale(SHELF_TILE_TEXT_INSET);
    const ShelfLayout l = shelfLayout(int(items.size()));

    // Rows stack from the status bar upward: the bottom row (adjacent to
    // the bar) is filled first with the first-minimized tiles, overflow
    // rows go above, so the last (partial) row always ends up on top and
    // the strip visually grows away from the bar.
    ImFont* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const float rowStep = tileH + rowGap;
    // Theme rounding on every tile fill: tiles read as app-styled pills,
    // matching the global window/tab rounding (already DPI-scaled by
    // ScaleAllSizes).
    const float tileRounding = ImGui::GetStyle().WindowRounding;
    const float glyphExtent = fontSize * 0.5f * 0.7071f - 1.0f;
    // Shelf tile right-edge controls (Windows taskbar style): restore and
    // close squares at the right edge; the label truncation yields that
    // zone. Same FontSize squares and glyph metrics as the title bar.
    const float ctrlReserve = 3.0f * fontSize + 2.0f * gap;

    int index = 0;
    int closedIndex = -1;
    for (auto& item : items) {
        const int rowFromBottom = index / l.perRow;
        const float x = gap + float(index % l.perRow) * (l.tileWidth + gap);
        const float y = rowGap
            + float(l.rows - 1 - rowFromBottom) * rowStep;
        const ImVec2 tileMin(x, y);
        const ImVec2 absMin(winPos.x + tileMin.x, winPos.y + tileMin.y);
        // Right-edge control strip (Zemax taskbar order): restore, maximize
        // and close squares, vertically centered inside the tile row.
        const ImVec2 closeAbs(absMin.x + l.tileWidth - inset - fontSize,
            absMin.y + (tileH - fontSize) * 0.5f);
        const ImVec2 maximizeAbs(closeAbs.x - gap - fontSize, closeAbs.y);
        const ImVec2 restoreAbs(maximizeAbs.x - gap - fontSize, closeAbs.y);
        // Hits inside the control zone must not fall through to the tile
        // button below, whose behavior runs first in the same frame.
        const bool overControls = ImGui::IsMouseHoveringRect(
            ImVec2(restoreAbs.x, absMin.y),
            ImVec2(closeAbs.x + fontSize, absMin.y + tileH));

        ImGui::PushID(item.token);
        ImGui::SetCursorScreenPos(
            ImVec2(winPos.x + tileMin.x, winPos.y + tileMin.y));
        // Overlapping mini-buttons must take the hover instead of the tile.
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##tile", ImVec2(l.tileWidth, tileH));
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(absMin,
            ImVec2(absMin.x + l.tileWidth, absMin.y + tileH),
            ImGui::GetColorU32(active ? ImGuiCol_ButtonActive
                                      : hovered ? ImGuiCol_ButtonHovered
                                                : ImGuiCol_Button),
            tileRounding);

        // Truncate the label to the tile width minus the control zone (no
        // hover tooltip - user request).
        const std::string label = truncateToWidth(font, fontSize,
            l.tileWidth - 2.0f * inset - ctrlReserve, item.title);
        const ImVec2 textSize =
            font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label.c_str());
        dl->AddText(ImVec2(absMin.x + inset, absMin.y + (tileH - textSize.y) * 0.5f),
            ImGui::GetColorU32(ImGuiCol_Text), label.c_str());

        ImGui::PushID("##tileRestore");
        ImGui::SetCursorScreenPos(restoreAbs);
        ImGui::InvisibleButton("##btn", ImVec2(fontSize, fontSize));
        const bool restoreHovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            State& st = state(item.token);
            st.minimized = false;
            st.wantRestoreRect = true;
        }
        ImGui::PopID();

        ImGui::PushID("##tileMaximize");
        ImGui::SetCursorScreenPos(maximizeAbs);
        ImGui::InvisibleButton("##btn", ImVec2(fontSize, fontSize));
        const bool maximizeHovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            State& st = state(item.token);
            st.minimized = false;
            st.maximized = true;
        }
        ImGui::PopID();

        ImGui::PushID("##tileClose");
        ImGui::SetCursorScreenPos(closeAbs);
        ImGui::InvisibleButton("##btn", ImVec2(fontSize, fontSize));
        const bool closeHovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            if (auto fn = closeHandlers().find(item.token);
                    fn != closeHandlers().end()) {
                fn->second();
            }
            // A closed window must not resurrect as a shelf tile on the next
            // session: drop the chrome state together with the tile.
            registry().erase(item.token);
            closedIndex = index;
        }
        ImGui::PopID();

        // Mini-control fills and glyphs draw on top of the tile fill.
        if (restoreHovered) {
            // Square hover fill, matching the title-bar buttons (CloseButton
            // has no rounding) — only the tile body is rounded.
            dl->AddRectFilled(restoreAbs,
                ImVec2(restoreAbs.x + fontSize, restoreAbs.y + fontSize),
                ImGui::GetColorU32(ImGuiCol_ButtonHovered));
        }
        // Restore glyph is the Windows double square; plain square = maximize.
        // The back square shifts up-right by extent*0.35, so the combined
        // glyph box is offset by half that shift; compensate the center
        // down-left to keep the two squares visually centered in the button.
        {
            const float shift = glyphExtent * 0.35f;
            drawWindowRects(dl,
                ImVec2(restoreAbs.x + (fontSize - shift) * 0.5f,
                    restoreAbs.y + (fontSize + shift) * 0.5f),
                glyphExtent, ImGui::GetColorU32(ImGuiCol_Text), true);
        }
        if (maximizeHovered) {
            dl->AddRectFilled(maximizeAbs,
                ImVec2(maximizeAbs.x + fontSize, maximizeAbs.y + fontSize),
                ImGui::GetColorU32(ImGuiCol_ButtonHovered));
        }
        drawWindowRects(dl,
            ImVec2(maximizeAbs.x + fontSize * 0.5f,
                maximizeAbs.y + fontSize * 0.5f),
            glyphExtent, ImGui::GetColorU32(ImGuiCol_Text), false);
        if (closeHovered) {
            dl->AddRectFilled(closeAbs,
                ImVec2(closeAbs.x + fontSize, closeAbs.y + fontSize),
                ImGui::GetColorU32(ImGuiCol_ButtonHovered));
        }
        drawCloseGlyph(dl,
            ImVec2(closeAbs.x + fontSize * 0.5f, closeAbs.y + fontSize * 0.5f),
            glyphExtent, ImGui::GetColorU32(ImGuiCol_Text));

        // No tooltips on the tile at all (title-bar parity, user request).
        if (clicked && !overControls) {
            State& st = state(item.token);
            st.minimized = false;
            st.wantRestoreRect = true;
        }
        // The token scope covers every item of this tile: mini-button ids are
        // token-scoped and cannot conflict between tiles.
        ImGui::PopID();
        ++index;
    }
    if (closedIndex >= 0) {
        items.erase(items.begin() + closedIndex);
    }

    ImGui::End();
}

// chrome_state.json: shelf layout serialization

nlohmann::json stateToJson(const State& st) {
    return {
        {"minimized", st.minimized},
        {"restorePos", {st.restorePos.x, st.restorePos.y}},
        {"restoreSize", {st.restoreSize.x, st.restoreSize.y}},
    };
}

State stateFromJson(const nlohmann::json& j) {
    State st;
    st.minimized = j.value("minimized", false);
    if (j.contains("restorePos") && j["restorePos"].is_array()
        && j["restorePos"].size() == 2) {
        st.restorePos.x = j["restorePos"][0].get<float>();
        st.restorePos.y = j["restorePos"][1].get<float>();
    }
    if (j.contains("restoreSize") && j["restoreSize"].is_array()
        && j["restoreSize"].size() == 2) {
        st.restoreSize.x = j["restoreSize"][0].get<float>();
        st.restoreSize.y = j["restoreSize"][1].get<float>();
    }
    return st;
}

void setPersistentKey(const void* token, std::string_view key) {
    if (key.empty()) {
        return;
    }
    auto& keyFor = persistentKeys();
    auto it = keyFor.find(token);
    if (it != keyFor.end()) {
        if (it->second == key) {
            return; // Same key, same frame: reassociation is a no-op.
        }
        return; // Already bound once; drifting keys would desync the file.
    }
    keyFor.emplace(token, std::string(key));

    const std::string str(key);
    auto& pending = pendingLoaded();
    auto loaded = pending.find(str);
    if (loaded == pending.end()) {
        return;
    }
    State& st = state(token);
    st.minimized = loaded->second.minimized;
    st.restorePos = loaded->second.restorePos;
    st.restoreSize = loaded->second.restoreSize;
    pending.erase(loaded);
}

void loadStateFromString(std::string_view json) {
    if (json.empty()) {
        return;
    }
    try {
        const nlohmann::json j = nlohmann::json::parse(json.begin(), json.end());
        if (!j.is_object()) {
            return;
        }
        auto& pending = pendingLoaded();
        for (auto& el : j.items()) {
            pending[el.key()] = stateFromJson(el.value());
        }
    } catch (const std::exception&) {
        // Corrupt or foreign data: default to session-only chrome state
        // instead of failing startup.
    }
}

void loadState() {
    std::ifstream in(app::getChromeStatePath());
    if (!in) {
        return;
    }
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    loadStateFromString(data);
}

std::string saveStateToString() {
    const auto& keyFor = persistentKeys();
    nlohmann::json j = nlohmann::json::object();
    if (keyFor.empty()) {
        return j.dump(4);
    }
    const auto& reg = registry();
    for (const auto& [token, key] : keyFor) {
        auto st = reg.find(token);
        if (st != reg.end()) {
            j[key] = stateToJson(st->second);
        }
    }
    return j.dump(4);
}

void saveState() {
    if (persistentKeys().empty()) {
        return;
    }
    std::ofstream out(app::getChromeStatePath());
    out << saveStateToString();
}

void resetState() {
    registry().clear();
    pendingLoaded().clear();
    shelfItems().clear();
    storedShelfHeight() = 0.0f;
}

} // namespace gui::chrome
