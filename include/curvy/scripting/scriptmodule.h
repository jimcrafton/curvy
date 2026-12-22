#pragma once

#include "curvy/document/timelinecurves.h"

#include <newui/delegate.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pybind11 {
    class object;
}

namespace curvy {

    class CommandRegistry;
    class FormatRegistry;
    class KeyMap;
    class MessageLog;
    class RingSet;
    class ScrubSet;
    class TaskCenter;
    class SketchDocument;
    class SelectionModel;
    struct SnapOptions;

    // Registers the `curvy` Python module (Document, Object, Selection, Swatch, Palette) in sys.modules. Needs the interpreter to be running and is
    // called once, by ScriptConsole, on the main thread.
    void registerCurvyModule();

    // What `curvy.commands` works on: the editor's command registry and key map, running one command, what to do after the key map changed, and the
    // commands scripts register. ScriptingController implements it and sets it on the main thread; calls from scripts reach it through the main thread.
    // @reflect ignore=true
    class ScriptCommandHost {
    public:
        virtual ~ScriptCommandHost() = default;
        virtual CommandRegistry& commandRegistry() = 0;
        virtual KeyMap& keyMap() = 0;
        // False when the command is unknown or disabled.
        virtual bool runCommand(const std::string& id) = 0;
        // The key map changed: the window re-binds its Actions and saves keymap.json5.
        virtual void keyMapChanged() = 0;
        // Adds a command a script registers (or refreshes one the same script registered before), with an optional default key ("Ctrl+K", "" for none) in
        // a context. Its handler runs the script's callback. Returns "" when done, else why not (a built-in command has that id, the key is not allowed).
        virtual std::string addScriptCommand(const std::string& id, const std::string& title, const std::string& category, const std::string& context,
                                             const std::string& key) = 0;
        // Removes a command a script registered (a built-in one is refused). Returns "" when done, else why not.
        virtual std::string removeScriptCommand(const std::string& id) = 0;
    };
    void setScriptCommandHost(ScriptCommandHost* host);
    // Clears the host only if it is still `host` (a window that closes after a newer one opened leaves the newer one alone).
    void clearScriptCommandHost(const ScriptCommandHost* host);

    // What `curvy.rings` works on: the window's ring menus (defaults plus the user's overrides). RingsController implements it and sets it on the
    // main thread; calls from scripts reach it through the main thread.
    // @reflect ignore=true
    class ScriptRings {
    public:
        virtual ~ScriptRings() = default;
        virtual RingSet& ringSet() = 0;
        // The overrides changed: the window saves rings.json5.
        virtual void ringsChanged() = 0;
    };
    void setScriptRingsHost(ScriptRings* host);
    // Clears the host only if it is still `host`.
    void clearScriptRingsHost(const ScriptRings* host);

    // What `curvy.scrubs` works on: the window's scrub keys per node type (defaults plus the user's overrides). CanvasInputController implements
    // it and sets it on the main thread.
    // @reflect ignore=true
    class ScriptScrubs {
    public:
        virtual ~ScriptScrubs() = default;
        virtual ScrubSet& scrubSet() = 0;
        // The overrides changed: the window saves scrubs.json5 and gives the document the new entries.
        virtual void scrubsChanged() = 0;
    };
    void setScriptScrubsHost(ScriptScrubs* host);
    // Clears the host only if it is still `host`.
    void clearScriptScrubsHost(const ScriptScrubs* host);

    // What curvy.log, curvy.messages and curvy.tasks reach: the window's message log and background tasks. Set by the window on the main
    // thread; calls from scripts reach it through the main thread.
    // @reflect ignore=true
    struct ScriptActivityHost {
        MessageLog* log = nullptr;
        TaskCenter* tasks = nullptr;
    };
    void setScriptActivityHost(const ScriptActivityHost* host);
    // Clears the host only if it is still `host`.
    void clearScriptActivityHost(const ScriptActivityHost* host);

    // The file formats curvy.formats, doc.import_file, doc.place and doc.export_file use: the window's registry. Set by the window on the main
    // thread; the calls run on the main thread.
    void setScriptFormatsHost(const FormatRegistry* formats);
    // Clears the host only if it is still `formats`.
    void clearScriptFormatsHost(const FormatRegistry* formats);

    // What curvy.timeline calls on the window's timeline: its rows, the keys picked in it, copy and paste, Curves mode and the full view.
    // TimelineController implements it.
    // @reflect ignore=true
    class ScriptTimeline {
    public:
        virtual ~ScriptTimeline() = default;
        virtual TimelineRowModel& rows() = 0;
        virtual std::vector<KeyRef> selectedKeys() const = 0;
        virtual void setSelectedKeys(const std::vector<KeyRef>& keys) = 0;
        virtual void copySelectedKeys() = 0;
        virtual void pasteKeys(std::optional<int> frame) = 0;
        virtual const std::vector<KeyCopy>& copiedKeys() const = 0;
        virtual bool isCurves() const = 0;
        virtual void setCurves(bool on) = 0;
        virtual bool isNormalised() const = 0;
        virtual void setNormalised(bool on) = 0;
        virtual void fitCurves() = 0;
        virtual bool isFullView() const = 0;
        virtual void setFullView(bool on) = 0;
        virtual bool isCurveShown(const CurveId& curve) const = 0;
        virtual void setCurveShown(const CurveId& curve, bool shown) = 0;
        virtual std::optional<CurveId> editedCurve() const = 0;
        virtual void setEditedCurve(std::optional<CurveId> curve) = 0;
    };

    // What curvy.timeline reaches: the window's timeline (its rows and selected keys) and the document it shows. Set by the
    // TimelineController while it lives, on the main thread; the calls run on the main thread.
    // @reflect ignore=true
    struct ScriptTimelineHost {
        ScriptTimeline* timeline = nullptr;
        SketchDocument* document = nullptr;
    };
    void setScriptTimelineHost(const ScriptTimelineHost* host);
    // Clears the host only if it is still `host`.
    void clearScriptTimelineHost(const ScriptTimelineHost* host);

    // Runs `task` on the main thread, later; callable from any thread (the application passes RunLoop::post).
    using MainThreadPoster = std::function<void(std::function<void()>)>;

    // Scripts that run on a worker thread reach the document through these: every call into a `curvy` or `jitnodes` class is handed to the
    // main thread through the poster and the script waits for it, so the document is only ever touched from one thread. Without a poster,
    // or on the main thread itself, calls run directly.
    void setScriptMainThreadPoster(MainThreadPoster poster);
    bool hasScriptMainThreadPoster();
    // While set, a script waiting for a call the main thread has not started gives up with curvy.Cancelled (the window is closing).
    void setScriptDispatchAborting(bool aborting);

    // Told, on the main thread, when a script saved the document to a file (contentReplaced false: the file name or the modified marker may
    // have changed) or opened a file into it (true: everything the window shows of the document is stale). The window sets this so it
    // can refresh; none by default.
    using ScriptDocumentFileHook = std::function<void(bool contentReplaced)>;
    void setScriptDocumentFileHook(ScriptDocumentFileHook hook);

    // What `curvy.progress(fraction, message)` last reported; fraction is negative until a script reports one.
    struct ScriptProgress {
        float fraction = -1.0f;
        std::string message;
    };
    ScriptProgress scriptProgress();
    void resetScriptProgress();

    // A script object's pointer to its document. A script may keep its objects after the document closed: the document tells each holder
    // as it goes (onFreeing), and get() is then null. Main thread only.
    // @reflect ignore=true
    class ScriptDocumentRef {
    public:
        ScriptDocumentRef() = default;
        explicit ScriptDocumentRef(SketchDocument* document) { reset(document); }
        ScriptDocumentRef(const ScriptDocumentRef& other) { reset(other.document_); }
        ScriptDocumentRef& operator=(const ScriptDocumentRef& other) {
            reset(other.document_);
            return *this;
        }
        ~ScriptDocumentRef() { reset(nullptr); }

        void reset(SketchDocument* document);
        SketchDocument* get() const { return document_; }

    private:
        SketchDocument* document_ = nullptr;
        newui::Connection going_;
    };

    // Makes everything one script run changes in a document a single undo step: begin() notes the depth of the document's undo stack, end()
    // merges the steps pushed since. The script's own undo, redo and new_blank end the step first and start a new one after (they move or
    // clear the history, so a depth taken before would mean nothing). One per console; used on the main thread only.
    // @reflect ignore=true
    class ScriptTransaction {
    public:
        void begin(SketchDocument& document);
        // Safe when the document was closed meanwhile.
        void end();
        bool covers(const SketchDocument& document) const;

    private:
        ScriptDocumentRef document_;
        std::size_t mark_ = 0;
    };

    // The `curvy.Document` a script sees as `doc`. It reaches the document through a ScriptDocumentRef, so a script that keeps it after the
    // document closed gets an error instead of a crash. `transaction` must outlive every script object (the console owns both).
    // `selection` (the editor's, may be null) becomes `doc.selection`; it must outlive the script objects too.
    // `snap` (the editor's snap flags, may be null) is what `doc.snap_options` reads and writes and `doc.snap_point` follows; it must outlive them too.
    pybind11::object makeScriptDocument(SketchDocument& document, ScriptTransaction& transaction, SelectionModel* selection = nullptr,
                                        SnapOptions* snap = nullptr);

}
