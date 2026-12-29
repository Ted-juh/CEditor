// cw::EmbeddedView on Windows: the web view's own window made a child of the host's.

#include "cw/EmbeddedView.h"
#include "Win32.h"

namespace cw
{

struct EmbeddedView::Holder
{
    HWND parent = nullptr;

    void returnFocus (HWND child) const
    {
        // Only transfer keyboard focus we still own. A foreign UI thread
        // manages its own focus and must never be joined to our input queue.
        const auto focus = GetFocus();
        if (child && parent && focus && (focus == child || IsChild (child, focus))
            && GetParent (child) == parent && GetWindowThreadProcessId (parent, nullptr) == GetCurrentThreadId()
            && IsWindowVisible (parent) && IsWindowEnabled (parent))
            SetFocus (parent);
    }
};

void EmbeddedView::preferX11() {}

EmbeddedView::EmbeddedView (WebView::Options options) : holder (std::make_unique<Holder>())
{
    webView = std::make_unique<WebView> (std::move (options));
}

EmbeddedView::~EmbeddedView()
{
    holder->returnFocus (static_cast<HWND> (nativeHandle()));
    webView.reset();   // destroys its window, wherever it is
}

bool EmbeddedView::attach (std::uintptr_t parent, int width, int height)
{
    auto* child = static_cast<HWND> (webView ? webView->nativeHandle() : nullptr);
    auto* newParent = reinterpret_cast<HWND> (parent);
    if (child == nullptr || newParent == nullptr || ! IsWindow (newParent))
        return false;
    const auto style = GetWindowLongPtrW (child, GWL_STYLE);
    SetWindowLongPtrW (child, GWL_STYLE, (style & ~static_cast<LONG_PTR> (WS_POPUP)) | WS_CHILD);
    SetLastError (ERROR_SUCCESS);
    if (SetParent (child, newParent) == nullptr && GetLastError() != ERROR_SUCCESS)
        return false;
    holder->parent = newParent;
    return MoveWindow (child, 0, 0, width, height, TRUE) != 0;
}

void EmbeddedView::detach()
{
    auto* child = static_cast<HWND> (webView ? webView->nativeHandle() : nullptr);
    if (child == nullptr || holder->parent == nullptr)
        return;
    holder->returnFocus (child);
    ShowWindow (child, SW_HIDE);
    SetParent (child, nullptr);
    const auto style = GetWindowLongPtrW (child, GWL_STYLE);
    SetWindowLongPtrW (child, GWL_STYLE, (style & ~static_cast<LONG_PTR> (WS_CHILD)) | WS_POPUP);
    holder->parent = nullptr;
}

bool EmbeddedView::isAttached() const { return holder->parent != nullptr; }

bool EmbeddedView::setVisible (bool visible)
{
    auto* child = static_cast<HWND> (webView ? webView->nativeHandle() : nullptr);
    if (child == nullptr || holder->parent == nullptr)
        return false;
    if (! visible) holder->returnFocus (child);
    ShowWindow (child, visible ? SW_SHOWNA : SW_HIDE);
    return true;
}

void EmbeddedView::setSize (int width, int height)
{
    if (auto* child = static_cast<HWND> (webView ? webView->nativeHandle() : nullptr))
        MoveWindow (child, 0, 0, width, height, TRUE);
}

void* EmbeddedView::gtkWidget() { return nullptr; }
void* EmbeddedView::nativeHandle() const { return holder->parent != nullptr ? webView->nativeHandle() : nullptr; }
std::uint64_t EmbeddedView::x11Window() const { return 0; }
void EmbeddedView::pump() {}

} // namespace cw
