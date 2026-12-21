#pragma once

#include "curvy/io/fileformat.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/services/commandregistry.h"
#include "curvy/ui/workspace/docklayout.h"
#include "curvy/services/messagelog.h"
#include "curvy/services/settings.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/services/taskcenter.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/controllers.h>
#include <newui/frame.h>
#include <newui/runloop.h>

#include <memory>

namespace curvy {

    // What every feature controller of the workspace needs, built by WorkspaceController once the window's views exist. References only; a
    // controller that needs another controller takes it in its constructor instead (docs/WorkspaceController-restructure-plan.md, 4.2).
    // @reflect ignore=true
    struct WorkspaceContext {
        newui::Frame& frame;
        Settings& settings;
        SketchDocument& document;
        newui::DocumentController& documents;
        WorkspaceModel& model;   // status line, hints
        CanvasView& canvas;
        CommandRegistry& commands;
        DockLayout& panelLayout;
        newui::RunLoop& loop;
        MessageLog& log;     // what is kept to be read later (say() is for passing hints)
        TaskCenter& tasks;   // work beside the editor, one task at a time
        FormatRegistry& formats;   // the file formats other than .curvy (SVG, ...)
    };

}
