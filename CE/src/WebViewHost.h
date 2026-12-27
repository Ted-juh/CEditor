#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "ValueTreeBridge.h"

/**
 * A component that hosts a WebBrowserComponent and bridges it to a ValueTree.
 * In dev mode, loads from Vite dev server (localhost:5173).
 * In production, serves from the ResourceProvider.
 */
class AppSettings;
namespace conspire { class DocumentationWindow; }

class WebViewHost : public juce::Component
{
public:
    WebViewHost (AppSettings* settings = nullptr);
    ~WebViewHost() override;

    void resized() override;

    /** Quit once the page agrees (ValueTreeBridge::requestQuit). */
    void requestQuit (std::function<void()> quitNow) { bridge.requestQuit (std::move (quitNow)); }

private:
    void showStatusMessage (const juce::String& title, const juce::String& message);

    // The manual's own window (DocumentationWindow.h). Opened and brought forward by the editor
    // page; closed by its close button or by its page asking to go back into a tab.
    void openDocumentationWindow (const juce::String& doc, const juce::String& anchor);
    void closeDocumentationWindow();
    void dockDocumentation (const juce::String& doc, const juce::String& anchor);

    AppSettings* appSettings = nullptr;

    ValueTreeBridge bridge;
    // After the bridge, for the lifetime invariant ValueTreeBridge.h documents.
    std::unique_ptr<juce::WebBrowserComponent> webView;
    std::unique_ptr<juce::Label> statusLabel;
    // After the webView, so it goes first: its browser shares the editor's WebView2 profile.
    std::unique_ptr<conspire::DocumentationWindow> documentationWindow;
};
