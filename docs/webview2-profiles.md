# WebView2 profile folders on Windows

The editor and exported player use our own web view, `CE/core/window`. Unless
a program names a folder (`cw::WebView::Options::dataFolder`), it uses
`%LOCALAPPDATA%\CONspire\WebView2\<program>`, where `<program>` is the
running executable's name without `.exe`: `CONspire` for CONspire. In a
plug-in the executable belongs to the DAW or its worker. Different instruments
in the same process can therefore use the same directory. An environment
override (`WEBVIEW2_USER_DATA_FOLDER`) can affect the final path.

This is browser storage. Keep panel files, application preferences and device
profiles separate. Avoid clearing a host's browser directory as a debugging
step because other plug-ins may use it too.

## Verify on Windows

Use a fresh Windows user with WebView2 installed. Open two different panels
in one DAW, then open a second host process. Check the WebView2 process
command lines for the effective user data directories. Confirm each view
paints and accepts input. Minimise, restore, close and reopen each editor,
then restart the host and repeat. Record the runtime version and process
names if a view stays blank.

Earlier experiments with per-process temporary folders and engine sharing
belonged to the previous player. A blank second editor and memory retained
by hidden pages were the reasons for those tests. The [earlier measurements](https://github.com/Ted-juh/CEditor/blob/ae630da17d04efb83505abe8b0e13477d0f55ab1/docs/webview2-profiles.md)
are historical and need fresh measurements on the current backend.
