// PlatformMac.mm — Platform.h on macOS (Objective-C++, ARC): AppKit's NSOpenPanel and NSSavePanel for
// the file dialogs, NSAlert for a question, NSWorkspace for the Finder. Platform.cpp is the same
// for Windows and Linux. CONspire, HoSTage, Interrogator and Forger all take their dialogs from here
// (cmake/MacDialogs.cmake adds this file to each).
//
// Every panel runs modally on the main thread. A call from another thread waits there for it.
//
// The open panel's filter is a delegate that enables a file only when its name ends in one of the
// filter's suffixes, so ".mo-device.json" means that and not any ".json"; with more than one
// filter, a pop-up under the panel picks which. The save panel is given the extension each suffix
// ends with: it adds that to a typed name and asks before replacing the file. The callers put the
// rest of a longer suffix back (".json" to ".cescript.json"), as they do for the other systems.

#include "Platform.h"

#import <AppKit/AppKit.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <functional>
#include <system_error>

namespace fs = std::filesystem;

@interface ConspireDialogFilter : NSObject <NSOpenSavePanelDelegate>
@property (nonatomic, copy) NSArray<NSArray<NSString*>*>* suffixes;   // per filter, in lower case
@property (nonatomic) NSInteger shown;                                // which filter the panel shows
@property (nonatomic, weak) NSSavePanel* panel;
- (void) showFilter: (NSPopUpButton*) sender;
@end

@implementation ConspireDialogFilter

- (BOOL) panel: (id) sender shouldEnableURL: (NSURL*) url
{
    (void) sender;
    NSNumber* folder = nil;
    NSNumber* package = nil;
    [url getResourceValue: &folder forKey: NSURLIsDirectoryKey error: nil];
    [url getResourceValue: &package forKey: NSURLIsPackageKey error: nil];
    if (folder.boolValue && ! package.boolValue)
        return YES;     // to look inside

    if (self.shown < 0 || self.shown >= (NSInteger) self.suffixes.count)
        return YES;
    NSArray<NSString*>* wanted = self.suffixes[(NSUInteger) self.shown];
    if (wanted.count == 0)
        return YES;
    NSString* name = url.lastPathComponent.lowercaseString;
    for (NSString* suffix in wanted)
        if ([name hasSuffix: suffix])
            return YES;
    return NO;
}

- (void) showFilter: (NSPopUpButton*) sender
{
    self.shown = sender.indexOfSelectedItem;
    [self.panel validateVisibleColumns];
}

@end

namespace conspire
{

namespace
{
    NSString* text (const std::string& utf8)
    {
        NSString* s = [NSString stringWithUTF8String: utf8.c_str()];
        return s != nil ? s : @"";
    }

    std::string lowerAscii (std::string s)
    {
        for (auto& c : s)
            if (c >= 'A' && c <= 'Z')
                c = char (c - 'A' + 'a');
        return s;
    }

    NSURL* urlOf (const fs::path& path, bool folder)
    {
        return [NSURL fileURLWithPath: text (path.string()) isDirectory: folder ? YES : NO];
    }

    fs::path pathOf (NSURL* url)
    {
        if (url == nil || ! url.fileURL)
            return {};
        const char* representation = url.fileSystemRepresentation;
        return representation != nullptr ? fs::path (representation) : fs::path();
    }

    // Runs `work` on the main thread, which AppKit's panels need, and waits for it.
    void onMainThread (const std::function<void()>& work)
    {
        if ([NSThread isMainThread])
        {
            work();
            return;
        }
        const auto* job = &work;
        dispatch_sync (dispatch_get_main_queue(), ^{ (*job)(); });
    }

    // "Show: [Panels]" under the open panel, choosing among several filters.
    NSView* filterChooser (const std::vector<FileFilter>& filters, ConspireDialogFilter* filter)
    {
        NSTextField* label = [NSTextField labelWithString: @"Show:"];
        NSPopUpButton* popup = [[NSPopUpButton alloc] initWithFrame: NSZeroRect pullsDown: NO];
        for (const auto& f : filters)
            [popup.menu addItemWithTitle: text (f.name) action: nil keyEquivalent: @""];   // the menu keeps equal names apart
        [popup selectItemAtIndex: 0];
        popup.target = filter;
        popup.action = @selector (showFilter:);
        [label sizeToFit];
        [popup sizeToFit];

        const CGFloat margin = 12, gap = 8;
        const CGFloat height = std::max (label.frame.size.height, popup.frame.size.height) + 2 * margin;
        const CGFloat width = 2 * margin + label.frame.size.width + gap + popup.frame.size.width;
        NSView* view = [[NSView alloc] initWithFrame: NSMakeRect (0, 0, width, height)];
        [label setFrameOrigin: NSMakePoint (margin, (height - label.frame.size.height) / 2)];
        [popup setFrameOrigin: NSMakePoint (margin + label.frame.size.width + gap, (height - popup.frame.size.height) / 2)];
        [view addSubview: label];
        [view addSubview: popup];
        return view;
    }

    std::vector<fs::path> runPanel (NSWindow* parent, const DialogRequest& request)
    {
        std::vector<fs::path> chosen;
        NSOpenPanel* openPanel = request.save ? nil : [NSOpenPanel openPanel];
        NSSavePanel* panel = request.save ? [NSSavePanel savePanel] : openPanel;
        // The panel holds its delegate and the pop-up its target weakly: this keeps the filter.
        __attribute__ ((objc_precise_lifetime)) ConspireDialogFilter* filter = nil;

        if (! request.title.empty())
        {
            panel.title = text (request.title);
            panel.message = text (request.title);    // the title bar is not shown since macOS 11
        }
        panel.canCreateDirectories = YES;
        if (const auto folder = userFolder (request.startIn); ! folder.empty())
            panel.directoryURL = urlOf (folder, true);

        if (request.save)
        {
            NSMutableArray<NSString*>* extensions = [NSMutableArray array];
            if (! request.filters.empty())
                for (const auto& suffix : request.filters.front().suffixes)
                {
                    const auto dot = suffix.rfind ('.');
                    NSString* extension = text (lowerAscii (dot == std::string::npos ? suffix : suffix.substr (dot + 1)));
                    if (extension.length > 0 && ! [extensions containsObject: extension])
                        [extensions addObject: extension];
                }
            if (extensions.count > 0)
            {
               #pragma clang diagnostic push
               #pragma clang diagnostic ignored "-Wdeprecated-declarations"
                // Its successor, allowedContentTypes, wants a registered type for each extension;
                // ours (".conspire") are not registered anywhere.
                panel.allowedFileTypes = extensions;
               #pragma clang diagnostic pop
                panel.allowsOtherFileTypes = NO;
                panel.extensionHidden = NO;
            }
            if (! request.suggestedName.empty())
                panel.nameFieldStringValue = text (request.suggestedName);
        }
        else
        {
            openPanel.canChooseFiles = request.folder ? NO : YES;
            openPanel.canChooseDirectories = request.folder ? YES : NO;
            openPanel.allowsMultipleSelection = request.multiple && ! request.folder ? YES : NO;
            openPanel.resolvesAliases = YES;
            if (request.folder)
                openPanel.prompt = @"Choose";

            if (! request.folder && ! request.filters.empty())
            {
                NSMutableArray<NSArray<NSString*>*>* all = [NSMutableArray array];
                for (const auto& f : request.filters)
                {
                    NSMutableArray<NSString*>* suffixes = [NSMutableArray array];
                    for (const auto& s : f.suffixes)
                        [suffixes addObject: text (lowerAscii (s))];
                    [all addObject: suffixes];
                }
                filter = [[ConspireDialogFilter alloc] init];
                filter.suffixes = all;
                filter.shown = 0;
                filter.panel = openPanel;
                openPanel.delegate = filter;
                if (request.filters.size() > 1)
                {
                    openPanel.accessoryView = filterChooser (request.filters, filter);
                    openPanel.accessoryViewDisclosed = YES;
                }
            }
        }

        const NSModalResponse response = [panel runModal];
        panel.delegate = nil;
        if (response == NSModalResponseOK)
        {
            if (openPanel != nil)
            {
                for (NSURL* url in openPanel.URLs)
                    if (auto path = pathOf (url); ! path.empty())
                        chosen.push_back (path);
            }
            else if (auto path = pathOf (panel.URL); ! path.empty())
                chosen.push_back (path);
        }
        if (parent != nil)
            [parent makeKeyAndOrderFront: nil];
        return chosen;
    }
}

fs::path userFolder (StartFolder which)
{
    @autoreleasepool
    {
        NSURL* url = [[NSFileManager defaultManager] URLsForDirectory: which == StartFolder::pictures ? NSPicturesDirectory
                                                                                                        : NSDocumentDirectory
                                                            inDomains: NSUserDomainMask].firstObject;
        if (auto path = pathOf (url); ! path.empty())
            return path;
        return fs::path (NSHomeDirectory().fileSystemRepresentation);
    }
}

std::vector<fs::path> runFileDialog (void* parentWindow, const DialogRequest& request)
{
    std::vector<fs::path> chosen;
    onMainThread ([&]
    {
        @autoreleasepool
        {
            chosen = runPanel ((__bridge NSWindow*) parentWindow, request);
        }
    });
    return chosen;
}

void revealInFileManager (const fs::path& file)
{
    onMainThread ([&]
    {
        @autoreleasepool
        {
            std::error_code error;
            NSWorkspace* workspace = [NSWorkspace sharedWorkspace];
            // A plain folder is opened in the Finder. A package (an .app, a .vst3) is a folder
            // too, but opening one runs it, so it is only ever shown selected, as a file is.
            auto plainFolder = [&] (const fs::path& path)
            {
                return fs::is_directory (path, error) && ! [workspace isFilePackageAtPath: text (path.string())];
            };
            auto select = [&] (const fs::path& path)
            {
                [workspace activateFileViewerSelectingURLs: @[ urlOf (path, fs::is_directory (path, error)) ]];
            };
            if (plainFolder (file))
                [workspace openURL: urlOf (file, true)];
            else if (fs::exists (file, error))
                select (file);
            else if (file.has_parent_path() && plainFolder (file.parent_path()))
                [workspace openURL: urlOf (file.parent_path(), true)];
            else if (file.has_parent_path() && fs::is_directory (file.parent_path(), error))
                select (file.parent_path());
        }
    });
}

bool askYesNo (void* parentWindow, const std::string& title, const std::string& question,
               const std::string& yes, const std::string& no)
{
    bool allowed = false;
    onMainThread ([&]
    {
        @autoreleasepool
        {
            NSAlert* alert = [[NSAlert alloc] init];
            alert.alertStyle = NSAlertStyleInformational;
            alert.messageText = text (title);
            alert.informativeText = text (question);
            // The first button is the default (Return), and the safe answer is, as on Windows and Linux.
            [alert addButtonWithTitle: text (no)];
            [alert addButtonWithTitle: text (yes)];
            allowed = [alert runModal] == NSAlertSecondButtonReturn;
            if (NSWindow* parent = (__bridge NSWindow*) parentWindow; parent != nil)
                [parent makeKeyAndOrderFront: nil];
        }
    });
    return allowed;
}

} // namespace conspire
