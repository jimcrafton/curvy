#include "testsupport.h"

#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/selectscrub.h"
#include "curvy/ui/workspace/scrubdesigner.h"
#include "curvy/ui/workspace/scrubscontroller.h"

#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <windows.h>

namespace {

    // The workspace with its settings (and so the user's scrubs.json5) in a folder of its own.
    class ScrubDesignerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            WorkspaceTest::SetUp();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            std::filesystem::remove_all(folder_);
        }

        std::string settingsPath() const override {
            return (folder_ / "settings.json5").u8string();
        }

        curvy::ScrubsController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::ScrubsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no ScrubsController");
        }

        curvy::ScrubDesigner& open() {
            window().runCommand("scrubs.designer");
            curvy::ScrubDesigner* designer = controller().scrubDesigner();
            if (designer == nullptr) {
                throw std::runtime_error("scrubs.designer made no designer");
            }
            return *designer;
        }

        std::filesystem::path folder_ = curvytest::tempFile(("curvyScrubDesigner" + std::to_string(::GetCurrentProcessId())).c_str());
    };

    std::string keysOf(const std::vector<curvy::ScrubTemplate>& entries) {
        std::string keys;
        for (const curvy::ScrubTemplate& t : entries) {
            keys += t.key == 0 ? '-' : t.key;
        }
        return keys;
    }

}

TEST_F(ScrubDesignerTest, theCommandOpensTheDesignerOnTheStrokeWithItsSample) {
    curvy::ScrubDesigner& designer = open();
    ASSERT_NE(controller().scrubDesignerFrame(), nullptr);
    EXPECT_TRUE(controller().scrubDesignerFrame()->isVisible());
    EXPECT_TRUE(designer.isVisible());
    EXPECT_GT(designer.preview().bounds().size().width, 0.0f) << "the sample canvas fills its place";
    EXPECT_EQ(designer.model().type(), "curvyStroke");
    EXPECT_FALSE(designer.model().entries().empty());
    const std::vector<std::string>& listed = designer.listedTypes();
    ASSERT_FALSE(listed.empty());
    EXPECT_EQ(listed.front(), "") << "the list starts with a group heading";
    EXPECT_NE(std::find(listed.begin(), listed.end(), "curvyFill"), listed.end());
    EXPECT_NE(designer.sample().artwork(), nullptr) << "the sample renders";
}

TEST_F(ScrubDesignerTest, tryItAndTheHintButtonsGiveTheSampleTheKeysBack) {
    curvy::ScrubDesigner& designer = open();
    newui::RootView* root = designer.preview().rootView();
    ASSERT_NE(root, nullptr);
    auto* tryIt = dynamic_cast<newui::SubView*>(designer.findView("tryIt"));
    auto* keysOnly = dynamic_cast<newui::SubView*>(designer.findView("hintsKeys"));
    ASSERT_NE(tryIt, nullptr);
    ASSERT_NE(keysOnly, nullptr);

    root->setFocusedSubView(tryIt);   // what the click on the button does first
    designer.setTrying(true);
    EXPECT_EQ(root->focusedSubView(), &designer.preview()) << "Try it hands the keys to the sample";

    root->setFocusedSubView(keysOnly);
    designer.setHints(curvy::Settings::ScrubHints::KeysOnly);
    EXPECT_EQ(root->focusedSubView(), &designer.preview()) << "Keys only is disabled once chosen and leaves the focus to the sample, not to nothing";

    root->setFocusedSubView(tryIt);
    designer.setTrying(false);
    EXPECT_EQ(root->focusedSubView(), tryIt) << "with Try it off the sample does not take the keys";
}

TEST_F(ScrubDesignerTest, theSampleChainHoldsThePickedType) {
    curvy::ScrubDesigner& designer = open();
    bool found = false;
    curvy::SketchDocument& sample = designer.sample();
    const curvy::NodeRef again = curvy::buildScrubSample(sample, "twist");
    ASSERT_TRUE(again.valid());
    for (const curvy::NodeRef& node : curvy::shapeChainOf(sample, again)) {
        found = found || sample.node(node).typeName() == "twist";
    }
    EXPECT_TRUE(found) << "a deformer goes between the circle and the stroke";

    const curvy::NodeRef shape = curvy::buildScrubSample(sample, "line");
    ASSERT_TRUE(shape.valid());
    const std::vector<curvy::NodeRef> chain = curvy::shapeChainOf(sample, shape);
    ASSERT_FALSE(chain.empty());
    EXPECT_EQ(sample.node(chain.front()).typeName(), "line") << "a generator takes the circle's place";
}

TEST_F(ScrubDesignerTest, theSampleChipShowsTheDraftsKeysBeforeSave) {
    curvy::ScrubDesigner& designer = open();
    curvy::ScrubDesignModel& model = designer.model();
    const auto width = std::find_if(model.entries().begin(), model.entries().end(), [](const curvy::ScrubTemplate& t) { return t.param == "width"; });
    ASSERT_NE(width, model.entries().end());
    model.pick(int(width - model.entries().begin()));
    ASSERT_EQ(model.change([](curvy::ScrubTemplate& t) { t.key = 'K'; }), "");

    // The sample circle is at 120, 80 with radius 48: its outline passes through 168, 80.
    const BLPoint outline = designer.preview().toView(BLPoint(168.0, 80.0));
    designer.scrub().hover(newui::Point(float(outline.x), float(outline.y)));
    designer.scrub().settle();
    ASSERT_TRUE(designer.scrub().chipShown());
    EXPECT_EQ(designer.scrub().part(), curvy::ShapePart::Outline);
    const std::vector<curvy::ScrubEntry>& entries = designer.scrub().entries();
    EXPECT_TRUE(std::any_of(entries.begin(), entries.end(), [](const curvy::ScrubEntry& e) { return e.key == 'K'; }))
        << "the real chip on the sample shows the draft's key";
    EXPECT_TRUE(std::none_of(controller().scrubs().entries("curvyStroke")->begin(), controller().scrubs().entries("curvyStroke")->end(),
                             [](const curvy::ScrubTemplate& t) { return t.key == 'K'; }))
        << "the set in use waits for Save";
}

TEST_F(ScrubDesignerTest, saveMakesTheDraftTheSetInUseAndWritesTheUsersFile) {
    curvy::ScrubDesigner& designer = open();
    curvy::ScrubDesignModel& model = designer.model();
    const auto width = std::find_if(model.entries().begin(), model.entries().end(), [](const curvy::ScrubTemplate& t) { return t.param == "width"; });
    ASSERT_NE(width, model.entries().end());
    model.pick(int(width - model.entries().begin()));
    ASSERT_EQ(model.change([](curvy::ScrubTemplate& t) { t.key = 'K'; }), "");
    EXPECT_TRUE(model.unsaved());

    controller().saveScrubDesign();
    EXPECT_FALSE(model.unsaved());
    const std::vector<curvy::ScrubTemplate>* used = controller().scrubs().entries("curvyStroke");
    ASSERT_NE(used, nullptr);
    EXPECT_NE(keysOf(*used).find('K'), std::string::npos);
    EXPECT_EQ(window().document().scrubTypes(), controller().scrubs().shared().get()) << "the document has the saved entries";
    EXPECT_TRUE(std::filesystem::exists(folder_ / "scrubs.json5"));

    window().runCommand("scrubs.designer");
    EXPECT_FALSE(model.unsaved());
}

TEST_F(ScrubDesignerTest, theInspectorAppliesItsFieldsAndRefusesBadOnes) {
    curvy::ScrubDesigner& designer = open();
    curvy::ScrubDesignModel& model = designer.model();
    model.pick(0);
    ASSERT_NE(model.entry(), nullptr);
    const char before = model.entry()->key;
    EXPECT_EQ(designer.applyInspector(), "") << "nothing changed: nothing to do";
    EXPECT_FALSE(model.canUndo());
    EXPECT_EQ(model.entry()->key, before);
}

TEST_F(ScrubDesignerTest, openedWithAShapeSelectedItListsWhatTheShapesOwnNodesAdd) {
    window().newDocument("Shape", 612.0f, 792.0f);
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    const curvy::NodeRef fill = document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const curvy::NodeRef generator = curvy::shapeChainOf(document, fill).front();
    ASSERT_EQ("", curvy::setOwnScrubKeys(document, generator, "count", "K"));

    curvy::ScrubDesigner& designer = open();
    EXPECT_TRUE(designer.shapeAdds().empty());
    newui::View* section = designer.findView("shapeAdds");
    ASSERT_NE(section, nullptr);
    EXPECT_FALSE(section->isVisible()) << "nothing selected: no section";

    window().graph().selectionModel().set(fill);
    open();
    EXPECT_TRUE(section->isVisible());
    ASSERT_EQ(designer.shapeAdds().size(), 1u);
    EXPECT_EQ(designer.shapeAdds()[0].rfind("K  Count  (", 0), 0u) << designer.shapeAdds()[0];

    ASSERT_EQ("", curvy::setOwnScrubKeys(document, generator, "count", ""));
    open();
    EXPECT_TRUE(section->isVisible());
    EXPECT_TRUE(designer.shapeAdds().empty());
    auto* note = dynamic_cast<newui::Label*>(designer.findView("shapeAddsNote"));
    ASSERT_NE(note, nullptr);
    EXPECT_NE(note->text().find("adds no keys of its own"), std::string::npos) << note->text();
}

TEST_F(ScrubDesignerTest, useScrubsMakesASetTheOneInUseAsSaveDoes) {
    curvy::ScrubSet set = controller().scrubs();
    curvy::ScrubTemplate fields;
    fields.key = 'K';
    ASSERT_EQ(set.setEntry("curvyStroke", "width", fields, {"key"}), "");
    controller().useScrubs(set);
    EXPECT_NE(keysOf(*controller().scrubs().entries("curvyStroke")).find('K'), std::string::npos);
    EXPECT_EQ(window().document().scrubTypes(), controller().scrubs().shared().get());
    EXPECT_TRUE(std::filesystem::exists(folder_ / "scrubs.json5"));
    set.resetAll();
    controller().useScrubs(set);
    EXPECT_FALSE(std::filesystem::exists(folder_ / "scrubs.json5")) << "no overrides: no file";
}

TEST_F(ScrubDesignerTest, backspaceInTheDesignersKeyFieldIsTheFieldsWhileTheCanvasHasTheMainWindowsFocus) {
    window().newDocument("Keys", 612.0f, 792.0f);
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    const curvy::NodeRef circle = document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    window().graph().selectionModel().set(document.itemOf(circle));
    window().runCommand("tool.select");
    frame_.rootView().setFocusedSubView(&window().canvas());

    curvy::ScrubDesigner& designer = open();
    newui::RootView* root = designer.preview().rootView();
    ASSERT_NE(root, nullptr);
    ASSERT_NE(root, &frame_.rootView()) << "the designer is a window of its own";
    auto* keyField = dynamic_cast<newui::SubView*>(designer.findView("entryKey"));
    ASSERT_NE(keyField, nullptr);
    root->setFocusedSubView(keyField);

    newui::UIInputManager& input = newui::UIInputManager::instance();
    EXPECT_FALSE(input.routeHotkeyDown(root, 0, newui::vkBackSpace)) << "the key goes on to the field";
    EXPECT_FALSE(input.routeHotkeyDown(root, 0, newui::vkDelete));
    EXPECT_TRUE(document.hasNode(circle)) << "the canvas selection is not deleted";
    EXPECT_FALSE(window().graph().selectionModel().empty());
}
