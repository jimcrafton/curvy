#include "curvy/document/appearancenode.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <gtest/gtest.h>

#include <memory>

namespace {

    using curvy::NodeRef;
    using Role = curvy::SelectionModel::Role;

    // A layer with one circle (circle -> fill -> the layer's merge).
    struct OneShape {
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        NodeRef layer, fill;
        OneShape() {
            layer = document.addLayer();
            fill = document.addCircle(layer, 0.0f, 0.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }
        NodeRef add(const char* type, std::uint32_t scope, const NodeRef& after) {
            const NodeRef node = document.addGraphNode(type, "", scope);
            document.connectGraphNodes(after, node);
            return node;
        }
    };

}

TEST(SelectionModelTest, setAddToggleAndRemoveKeepThePrimary) {
    OneShape s;
    curvy::SelectionModel sel(&s.document);
    int fired = 0;
    sel.onChanged += [&fired](newui::Model&) {
        ++fired;
        return newui::SyncReturn::Ignored;
    };
    EXPECT_TRUE(sel.set(s.layer));
    EXPECT_FALSE(sel.set(s.layer));   // the same again changes nothing
    EXPECT_EQ(fired, 1);
    EXPECT_TRUE(sel.add(s.fill));
    EXPECT_EQ(sel.primary(), s.fill);
    EXPECT_EQ(sel.items().size(), 2u);
    EXPECT_TRUE(sel.setPrimary(s.layer));
    EXPECT_EQ(sel.primary(), s.layer);
    EXPECT_EQ(sel.items().size(), 2u);
    EXPECT_TRUE(sel.toggle(s.layer));
    EXPECT_EQ(sel.primary(), s.fill);
    EXPECT_TRUE(sel.toggle(s.fill));
    EXPECT_TRUE(sel.empty());
    EXPECT_EQ(fired, 5);
}

TEST(SelectionModelTest, aModelWhoseDocumentIsGoneReadsAsHavingNone) {
    auto scoped = std::make_unique<OneShape>();
    auto* freed = new curvy::SketchDocument();
    const NodeRef inFreed = freed->addLayer();
    curvy::SelectionModel fromScoped(&scoped->document);
    curvy::SelectionModel fromFreed(freed);
    EXPECT_TRUE(fromScoped.set(scoped->fill));
    EXPECT_TRUE(fromFreed.set(inFreed));
    const NodeRef gone = scoped->fill;

    scoped.reset();
    freed->free();

    for (curvy::SelectionModel* sel : {&fromScoped, &fromFreed}) {
        EXPECT_EQ(sel->document(), nullptr);
        EXPECT_FALSE(sel->add(gone));
        EXPECT_FALSE(sel->selectShapeKey("1"));
        EXPECT_FALSE(sel->isShapeKeySelected("1"));
        EXPECT_FALSE(sel->enclosing(gone).valid());
        EXPECT_FALSE(sel->fill().valid());
    }
    OneShape next;
    fromScoped.setDocument(&next.document);
    EXPECT_TRUE(fromScoped.set(next.layer));
}

TEST(SelectionModelTest, aModelDestroyedFirstStopsListening) {
    OneShape s;
    {
        curvy::SelectionModel sel(&s.document);
        EXPECT_TRUE(sel.set(s.fill));
    }
    s.document.removeGraphNode(s.fill);
    EXPECT_FALSE(s.document.hasNode(s.fill));
}

TEST(SelectionModelTest, anUnknownNodeIsNeverSelected) {
    OneShape s;
    curvy::SelectionModel sel(&s.document);
    EXPECT_FALSE(sel.add(NodeRef()));
    EXPECT_FALSE(sel.add(NodeRef(0, 9999)));
    EXPECT_TRUE(sel.set(s.layer));
    EXPECT_TRUE(sel.set(NodeRef(0, 9999)));   // clears: it is the same as set of nothing
    EXPECT_TRUE(sel.empty());
}

TEST(SelectionModelTest, addAllNotifiesOnceAndTheLastNewOneIsThePrimary) {
    OneShape s;
    const NodeRef other = s.document.addLayer();
    curvy::SelectionModel sel(&s.document);
    int fired = 0;
    sel.onChanged += [&fired](newui::Model&) {
        ++fired;
        return newui::SyncReturn::Ignored;
    };
    EXPECT_TRUE(sel.addAll({s.layer, other}));
    EXPECT_EQ(fired, 1);
    EXPECT_EQ(sel.primary(), other);
    EXPECT_FALSE(sel.addAll({s.layer, other}));
    EXPECT_EQ(fired, 1);
}

TEST(SelectionModelTest, deletedNodesLeaveTheSelection) {
    OneShape s;
    curvy::SelectionModel sel(&s.document);
    sel.add(s.layer);
    sel.add(s.fill);
    int fired = 0;
    sel.onChanged += [&fired](newui::Model&) {
        ++fired;
        return newui::SyncReturn::Ignored;
    };
    s.document.removeGraphNode(s.fill);
    EXPECT_EQ(sel.items(), std::vector<NodeRef>{s.layer});
    EXPECT_EQ(sel.primary(), s.layer);
    EXPECT_EQ(fired, 1);
}

TEST(SelectionModelTest, anObjectSeesItsOwnPartsFromAShapeInside) {
    OneShape s;
    curvy::SelectionModel sel(&s.document);
    sel.set(s.fill);
    EXPECT_EQ(sel.object(), s.layer);
    EXPECT_EQ(sel.layer(), s.layer);
    EXPECT_EQ(sel.fill(), s.fill);
    EXPECT_EQ(s.document.node(sel.shape()).typeName(), "circle");
    ASSERT_TRUE(sel.objectXform().valid());
    EXPECT_TRUE(s.document.node(sel.objectXform()).hasTag(curvy::objectXformTag));
    EXPECT_FALSE(sel.stroke().valid());
    EXPECT_FALSE(sel.localTransform().valid());
    EXPECT_EQ(sel.count(Role::Stroke), 0);

    sel.set(sel.shape());   // selecting the circle finds the same fill downstream
    EXPECT_EQ(sel.fill(), s.fill);
}

TEST(SelectionModelTest, aSelectedLayerHasNoFillOfItsOwn) {
    OneShape s;
    curvy::SelectionModel sel(&s.document);
    sel.set(s.layer);
    EXPECT_EQ(sel.object(), s.layer);
    EXPECT_TRUE(sel.objectXform().valid());
    EXPECT_FALSE(sel.fill().valid());
    EXPECT_FALSE(sel.shape().valid());
}

TEST(SelectionModelTest, aGroupInsideALayerIsTheObjectAndTheLayerIsFoundAbove) {
    OneShape s;
    const NodeRef group = s.document.addGroup(s.layer);
    const NodeRef fill = s.document.addCircle(group, 5.0f, 5.0f, 3.0f, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    curvy::SelectionModel sel(&s.document);
    sel.set(fill);
    EXPECT_EQ(sel.object(), group);
    EXPECT_EQ(sel.layer(), s.layer);
    sel.set(group);
    EXPECT_EQ(sel.layer(), s.layer);
}

TEST(SelectionModelTest, theChainIsFollowedPastABranchThatAlsoFeedsTheMerge) {
    OneShape s;
    const std::uint32_t scope = s.fill.scope;
    const NodeRef stroke = s.add(curvy::strokeNodeType, scope, s.fill);
    const NodeRef transform = s.add("transform", scope, stroke);
    curvy::SelectionModel sel(&s.document);
    sel.set(s.fill);
    EXPECT_EQ(sel.stroke(), stroke);
    EXPECT_EQ(sel.localTransform(), transform);
    sel.set(transform);   // and upstream from the other end
    EXPECT_EQ(sel.fill(), s.fill);
    EXPECT_EQ(s.document.node(sel.shape()).typeName(), "circle");
}

TEST(SelectionModelTest, twoFillsAreCountedAndTheNearestToTheMergeWins) {
    OneShape s;
    const NodeRef second = s.add(curvy::fillNodeType, s.fill.scope, s.fill);
    curvy::SelectionModel sel(&s.document);
    sel.set(s.fill);
    EXPECT_EQ(sel.count(Role::Fill), 2);
    EXPECT_EQ(sel.fill(), second);
}

TEST(SelectionModelTest, nothingSelectedMeansNothingFound) {
    OneShape s;
    curvy::SelectionModel sel(&s.document);
    EXPECT_FALSE(sel.object().valid());
    EXPECT_FALSE(sel.fill().valid());
    EXPECT_EQ(sel.count(Role::Fill), 0);
}

TEST(SelectionModelTest, theGraphViewAndAnotherViewShareOneSelection) {
    OneShape s;
    curvy::SelectionModel shared(&s.document);
    TestOwner owner;
    auto& view = *owner.make<curvy::GraphView>();
    view.setSelectionModel(&shared);
    view.setDocument(&s.document);
    int fired = 0;
    view.onSelectionChanged += [&fired](curvy::GraphView&) {
        ++fired;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    };

    shared.set(s.layer);   // another view picked it
    EXPECT_EQ(view.selected(), s.layer);
    EXPECT_EQ(fired, 1);

    view.select(s.fill);   // and the other way round
    EXPECT_EQ(shared.primary(), s.fill);
    EXPECT_EQ(fired, 2);
}

TEST(SelectionModelTest, theViewKeepsItsOwnSelectionUntilGivenAShared) {
    OneShape s;
    TestOwner owner;
    auto& view = *owner.make<curvy::GraphView>();
    view.setDocument(&s.document);
    view.select(s.layer);
    EXPECT_EQ(view.selection().size(), 1u);
    EXPECT_EQ(view.selectionModel().primary(), s.layer);
}

namespace {

    // A layer holding group outer, which holds group inner, which holds a circle.
    struct NestedGroups {
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        NodeRef layer, outer, inner, circle;
        NestedGroups() {
            layer = document.addLayer("Sky");
            outer = document.addGroup(layer, "Clouds");
            inner = document.addGroup(outer, "Puff");
            circle = document.addCircle(inner, 0.0f, 0.0f, 10.0f, newui::Color(1.0f, 1.0f, 1.0f, 1.0f));
        }
    };

    void countChanges(curvy::SelectionModel& sel, int& fired) {
        sel.onChanged += [&fired](newui::Model&) {
            ++fired;
            return newui::SyncReturn::Ignored;
        };
    }

}

TEST(SelectionModelTest, theIsolationPathRunsFromTheLayerToTheIsolatedGroup) {
    NestedGroups s;
    curvy::SelectionModel sel(&s.document);
    EXPECT_TRUE(sel.isolationPath().empty());
    ASSERT_TRUE(sel.enterGroup(s.inner));
    EXPECT_EQ(sel.isolationPath(), (std::vector<NodeRef>{s.layer, s.outer, s.inner}));
}

TEST(SelectionModelTest, exitToGoesUpSeveralLevelsInOneChange) {
    NestedGroups s;
    curvy::SelectionModel sel(&s.document);
    ASSERT_TRUE(sel.enterGroup(s.inner));
    int fired = 0;
    countChanges(sel, fired);
    EXPECT_FALSE(sel.exitTo(s.inner)) << "already there";
    EXPECT_FALSE(sel.exitTo(s.circle)) << "not above the isolated group";
    EXPECT_TRUE(sel.exitTo(s.outer));
    EXPECT_EQ(sel.isolation(), s.outer);
    EXPECT_EQ(sel.primary(), s.inner) << "the group that was left is selected";
    ASSERT_TRUE(sel.enterGroup(s.inner));
    fired = 0;
    EXPECT_TRUE(sel.exitTo(s.layer));
    EXPECT_FALSE(sel.isolation().valid()) << "a layer is the top level";
    EXPECT_EQ(sel.primary(), s.outer);
    EXPECT_EQ(fired, 1);
    EXPECT_FALSE(sel.exitTo(curvy::kNoNode)) << "already at the top level";
}

TEST(SelectionModelTest, revealSelectsANodeAndIsolatesTheGroupAroundIt) {
    NestedGroups s;
    curvy::SelectionModel sel(&s.document);
    int fired = 0;
    countChanges(sel, fired);
    EXPECT_TRUE(sel.reveal(s.circle));
    EXPECT_EQ(sel.isolation(), s.inner);
    EXPECT_EQ(sel.primary(), s.circle);
    EXPECT_EQ(fired, 1);
    EXPECT_TRUE(sel.reveal(s.outer));
    EXPECT_FALSE(sel.isolation().valid()) << "a group in a layer is picked at the top level";
    EXPECT_EQ(sel.primary(), s.outer);
    EXPECT_FALSE(sel.reveal(NodeRef(12345u)));
}
