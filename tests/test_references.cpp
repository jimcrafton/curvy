#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/transformpanel.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>

#include <newui/mouse_constants.h>
#include <newui/pen.h>

#include <gtest/gtest.h>

#include <string>

using curvy::NodeRef;

namespace {

    // AN-22: Copy reference / Paste reference and transform nodes named after their shape. Layer A holds circle a1 and group G, which
    // holds group H with circle h1; layer B holds circle b1.
    class ReferencesTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("References", 400.0f, 400.0f);
            layerA_ = document_.addLayer("A");
            a1_ = document_.itemOf(circle(layerA_, 10.0f));
            groupG_ = document_.addGroup(layerA_, "G");
            groupH_ = document_.addGroup(groupG_, "H");
            h1Shape_ = circle(groupH_, 100.0f);
            h1_ = document_.itemOf(h1Shape_);
            layerB_ = document_.addLayer("B");
            b1_ = document_.itemOf(circle(layerB_, 160.0f));
            document_.setObjectTransform(h1_, {{"tx", 3.0f}, {"rot", 15.0f}});
        }

        NodeRef circle(const NodeRef& parent, float x) {
            return document_.addCircle(parent, x, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        std::string name(const NodeRef& ref) { return document_.node(ref).name(); }
        float value(const NodeRef& ref, const std::string& param) { return document_.networkOf(ref.scope).paramValueAt(ref.id, param, 0.0); }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        NodeRef layerA_, a1_, groupG_, groupH_, h1Shape_, h1_, layerB_, b1_;
    };

}

TEST_F(ReferencesTest, aReferenceNamesTheParameterFromTheRoot) {
    const std::string reference = document_.parameterReference(h1_, "tx");
    EXPECT_EQ(reference, "ch(\"/A/G/H/" + name(h1_) + "/tx\")");
    EXPECT_TRUE(curvy::SketchDocument::isParameterReference(reference));
    EXPECT_TRUE(curvy::SketchDocument::isParameterReference("  " + reference + "\n"));
    EXPECT_FALSE(curvy::SketchDocument::isParameterReference("ch(\"../x/tx\")")) << "a relative path depends on its reader";
    EXPECT_FALSE(curvy::SketchDocument::isParameterReference("1 + " + reference));
    EXPECT_FALSE(curvy::SketchDocument::isParameterReference("curvy-items 1"));
    EXPECT_THROW(document_.parameterReference(h1_, "nope"), std::runtime_error);
}

TEST_F(ReferencesTest, pastingAReferenceBetweenLayersAndGroupsIsOneStepAndReadsTheSameValue) {
    const std::string reference = document_.parameterReference(h1_, "tx");
    const std::size_t steps = document_.undoStack().depth();
    EXPECT_EQ(document_.pasteReference(b1_, "ty", reference, false), "");
    EXPECT_EQ(document_.node(b1_).expression("ty"), "ch(\"../../A/G/H/" + name(h1_) + "/tx\")") << "relative from the pasting node";
    EXPECT_FLOAT_EQ(value(b1_, "ty"), 3.0f);
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Paste Reference");
    document_.undoStack().undo();
    EXPECT_EQ(document_.node(b1_).expression("ty"), "");

    EXPECT_EQ(document_.pasteReference(b1_, "ty", reference, true), "");
    EXPECT_EQ(document_.node(b1_).expression("ty"), reference) << "Paste reference (absolute)";

    // Into a node deep inside a group (h1's local transform) from a shape in another layer.
    const NodeRef xform = document_.addLocalTransform(h1Shape_);
    EXPECT_EQ(document_.pasteReference(xform, "rot", document_.parameterReference(b1_, "rot"), false), "");
    EXPECT_EQ(document_.node(xform).expression("rot"), "ch(\"../../../../../B/" + name(b1_) + "/rot\")");
    document_.setObjectTransform(b1_, {{"rot", 40.0f}});
    EXPECT_FLOAT_EQ(value(xform, "rot"), 40.0f);
    // From inside the same shape, the path is short.
    EXPECT_EQ(document_.pasteReference(xform, "ty", document_.parameterReference(h1_, "rot"), false), "");
    EXPECT_EQ(document_.node(xform).expression("ty"), "ch(\"../rot\")");
    EXPECT_FLOAT_EQ(value(xform, "ty"), 15.0f);
}

TEST_F(ReferencesTest, aPastedReferenceFollowsRenames) {
    ASSERT_EQ(document_.pasteReference(b1_, "ty", document_.parameterReference(h1_, "tx"), false), "");
    ASSERT_EQ(document_.pasteReference(b1_, "sx", document_.parameterReference(h1_, "rot"), true), "");
    document_.renameObject(groupH_, "Hat");
    document_.renameObject(h1_, "dot");
    EXPECT_EQ(document_.node(b1_).expression("ty"), "ch(\"../../A/G/Hat/dot/tx\")");
    EXPECT_EQ(document_.node(b1_).expression("sx"), "ch(\"/A/G/Hat/dot/rot\")");
    EXPECT_FLOAT_EQ(value(b1_, "ty"), 3.0f);
    EXPECT_FLOAT_EQ(value(b1_, "sx"), 15.0f);
}

TEST_F(ReferencesTest, aPasteThatCannotReadIsRefusedAndChangesNothing) {
    const std::size_t steps = document_.undoStack().depth();
    EXPECT_NE(document_.pasteReference(b1_, "ty", "1 + 2", false), "");
    EXPECT_NE(document_.pasteReference(b1_, "ty", document_.parameterReference(b1_, "ty"), false).find("itself"), std::string::npos);
    EXPECT_NE(document_.pasteReference(b1_, "ty", "ch(\"/Nope/x/tx\")", false).find("not in this document"), std::string::npos);
    EXPECT_NE(document_.pasteReference(b1_, "nope", document_.parameterReference(h1_, "tx"), false), "");
    EXPECT_EQ(document_.undoStack().depth(), steps);
    EXPECT_EQ(document_.node(b1_).expression("ty"), "");
}

TEST_F(ReferencesTest, newTransformNodesAreNamedAfterTheirShape) {
    const NodeRef xform = document_.addLocalTransform(h1Shape_);
    EXPECT_EQ(name(xform), name(h1_) + "_xform");
    const std::uint32_t inside = document_.scopeOfSubnet(h1_);
    EXPECT_EQ(name(document_.addGraphNode("transform", "", inside)), name(h1_) + "_xform2");
    EXPECT_EQ(name(document_.addGraphNode("transform", "", inside)), name(h1_) + "_xform3");
    EXPECT_EQ(name(document_.addGraphNode("transform", "mine", inside)), "mine") << "a name given is kept";
    const NodeRef inLayer = document_.addGraphNode("transform", "", document_.scopeOfSubnet(layerA_));
    EXPECT_EQ(name(inLayer).find("_xform"), std::string::npos) << "a layer is no shape";

    // An old name stays: nothing renames a transform made before.
    document_.networkOf(xform.scope).renameNode(xform.id, "localXform4");
    document_.addGraphNode("transform", "", inside);
    EXPECT_EQ(name(xform), "localXform4");
    EXPECT_EQ(document_.localTransformOf(h1Shape_), xform);
}

TEST_F(ReferencesTest, pythonGivesAReferenceForSetExpression) {
    const std::string setup = "a = [l for l in doc.layers if l.name == 'A'][0].items[0]\n"
                              "b = [l for l in doc.layers if l.name == 'B'][0].items[0]\n";
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        setup + "print(doc.reference(b, 'tx'))\nprint(doc.reference(b, 'tx', relative_to=a))\ndoc.set_expression(a, 'ty', doc.reference(b, 'rot', relative_to=a))\n",
        &document_);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "ch(\"/B/" + name(b1_) + "/tx\")\nch(\"../../B/" + name(b1_) + "/tx\")\n");
    EXPECT_EQ(document_.node(a1_).expression("ty"), "ch(\"../../B/" + name(b1_) + "/rot\")");
    const curvy::ScriptResult refused = curvytest::sharedConsole().run(setup + "doc.reference(b, 'nope')\n", &document_);
    EXPECT_FALSE(refused.ok);
}

namespace {

    class ReferencePanelsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Panels", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            window().canvas().zoomToFit(1.0f);
            curvy::SketchDocument& document = window().document();
            layerA_ = document.addLayer("A");
            first_ = document.addCircle(layerA_, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            group_ = document.addGroup(layerA_, "G");
            second_ = document.addCircle(group_, 300.0f, 300.0f, 20.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
            clipboard_.clear();
            setNode_ = window().nodePanel().setClipboard.add([this](curvy::NodePanel&, const std::string& text) {
                clipboard_ = text;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            getNode_ = window().nodePanel().getClipboard.add([this](curvy::NodePanel&, std::string& text) {
                text = clipboard_;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            setTransform_ = window().transformPanel().setClipboard.add([this](curvy::TransformPanel&, const std::string& text) {
                clipboard_ = text;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            getTransform_ = window().transformPanel().getClipboard.add([this](curvy::TransformPanel&, std::string& text) {
                text = clipboard_;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }

        std::size_t rowOf(const std::string& caption) {
            for (std::size_t i = 0; i < window().nodePanel().paramCount(); ++i) {
                if (window().nodePanel().paramCaption(i) == caption) {
                    return i;
                }
            }
            return ~std::size_t(0);
        }

        std::string clipboard_;
        newui::ScopedConnection setNode_, getNode_, setTransform_, getTransform_;
        NodeRef layerA_, first_, group_, second_;
    };

}

TEST_F(ReferencePanelsTest, theNodePanelCopiesAndPastesAReferenceAsOneStep) {
    curvy::SketchDocument& document = window().document();
    curvy::NodePanel& panel = window().nodePanel();
    const NodeRef source = curvy::shapeOf(document, first_);
    const NodeRef reader = curvy::shapeOf(document, second_);
    panel.show(source);
    const std::size_t radius = rowOf("radius");
    ASSERT_NE(radius, ~std::size_t(0));
    ASSERT_TRUE(panel.referenceRow(radius));
    panel.copyReference(radius);
    EXPECT_EQ(clipboard_, document.parameterReference(source, "radius"));
    EXPECT_NE(window().workspace().hintKeys().find("Copied the reference"), std::string::npos);

    panel.show(reader);
    const std::size_t steps = document.undoStack().depth();
    panel.pasteReference(rowOf("radius"), false);
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    EXPECT_EQ(document.undoStack().undoDescription(), "Paste Reference");
    const std::string expression = document.node(reader).expression("radius");
    EXPECT_EQ(expression, "ch(\"../../../" + document.node(document.itemOf(first_)).name() + "/" + document.node(source).name() + "/radius\")");
    EXPECT_EQ(panel.paramValue(rowOf("radius")), expression) << "the field shows it is driven";
    EXPECT_FLOAT_EQ(document.networkOf(reader.scope).paramValueAt(reader.id, "radius", 0.0), 30.0f);

    // The command acts on the field used last; Paste reference (absolute) as the second item.
    frame_.rootView().setFocusedSubView(&panel.paramField(rowOf("radius")));
    window().runCommand("param.pasteReferenceAbsolute");
    EXPECT_EQ(document.node(reader).expression("radius"), clipboard_);
    clipboard_ = "not a reference";
    window().runCommand("param.pasteReference");
    EXPECT_EQ(document.node(reader).expression("radius"), document.parameterReference(source, "radius").c_str()) << "nothing changed";
}

TEST_F(ReferencePanelsTest, theTransformPanelCopiesAndPastesAReference) {
    curvy::SketchDocument& document = window().document();
    window().graph().selectionModel().selectNodes({document.itemOf(first_)}, curvy::SelectionModel::Combine::Replace);
    curvy::TransformPanel& panel = window().transformPanel();
    panel.refresh();
    ASSERT_TRUE(panel.hasNode(curvy::TransformPanel::Part::Object));
    panel.copyReference(curvy::TransformPanel::Part::Object, "rot");
    EXPECT_EQ(clipboard_, document.parameterReference(document.itemOf(first_), "rot"));

    window().graph().selectionModel().selectNodes({document.itemOf(second_)}, curvy::SelectionModel::Combine::Replace);
    panel.refresh();
    panel.pasteReference(curvy::TransformPanel::Part::Object, "rot", false);
    const NodeRef reader = document.itemOf(second_);
    EXPECT_EQ(document.node(reader).expression("rot"), "ch(\"../../" + document.node(document.itemOf(first_)).name() + "/rot\")");
    EXPECT_EQ(document.undoStack().undoDescription(), "Paste Reference");
    document.setObjectTransform(document.itemOf(first_), {{"rot", 25.0f}});
    EXPECT_FLOAT_EQ(document.networkOf(reader.scope).paramValueAt(reader.id, "rot", 0.0), 25.0f);
}
