#pragma once

#include "curvy/canvasview.h"
#include "curvy/commandregistry.h"
#include "curvy/docklayout.h"
#include "curvy/settings.h"
#include "curvy/sketchdocument.h"
#include "curvy/workspacemodel.h"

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
        std::weak_ptr<const void> alive;   // the window controller's lifetime(), for posts from other threads
    };

}
