#include "curvy/services/ringdesignmodel.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

    curvy::RingSet twoRings() {
        curvy::RingSet set;
        set.fromText(R"({ version: 1, contexts: { page: "ring.a" }, rings: [
            { id: "ring.a", title: "A", caption: "Back", hub: "a.hub", slots: [
                { label: "One", key: "O", command: "a.one" }, { label: "Two", key: "T", command: "a.two" }, { label: "Three", command: "a.three" } ] },
            { id: "ring.b", title: "B", slots: [ { label: "Bee", command: "b.bee" } ] } ] })");
        return set;
    }

    // A model owned for one test, counting its onChanged.
    struct Designing {
        Designing() : model(*owner.make<curvy::RingDesignModel>()) {
            model.start(twoRings());
            watch = model.onChanged.add([this](newui::Model&) {
                ++changes;
                return newui::SyncReturn::Handled;
            });
        }

        TestOwner owner;
        curvy::RingDesignModel& model;
        newui::ScopedConnection watch;
        int changes = 0;
    };

}

TEST(RingDesignModel, startsOnTheFirstRingsHubWithNothingUnsaved) {
    Designing d;
    EXPECT_EQ(d.model.selectedRing(), "ring.a");
    EXPECT_EQ(d.model.selectedSlot(), curvy::RingDesignModel::hub);
    EXPECT_EQ(d.model.slot(), nullptr);
    EXPECT_FALSE(d.model.unsaved());
    EXPECT_FALSE(d.model.canUndo());
    d.model.selectSlot(1);
    ASSERT_NE(d.model.slot(), nullptr);
    EXPECT_EQ(d.model.slot()->label, "Two");
    d.model.selectRing("ring.b");
    EXPECT_EQ(d.model.selectedSlot(), curvy::RingDesignModel::hub);
    d.model.selectRing("ring.nope");
    EXPECT_EQ(d.model.selectedRing(), "ring.b");
    EXPECT_EQ(d.changes, 2);
}

TEST(RingDesignModel, anEditIsOneUndoStepAndARefusedOneChangesNothing) {
    Designing d;
    EXPECT_EQ(d.model.putCommand(2, "a.other", "Other"), "");
    EXPECT_EQ(d.model.selectedSlot(), 2);
    EXPECT_EQ(d.model.ring()->slots[2].command, "a.other");
    EXPECT_TRUE(d.model.unsaved());
    EXPECT_EQ(d.model.setSlot(2, curvy::RadialSlot{"Clash", "O", "a.clash"}), "key O is already used by slot 0 (One)");
    EXPECT_EQ(d.model.ring()->slots[2].command, "a.other");
    EXPECT_TRUE(d.model.canUndo());
    d.model.undo();
    EXPECT_EQ(d.model.ring()->slots[2].command, "a.three");
    EXPECT_FALSE(d.model.unsaved());
    d.model.redo();
    EXPECT_EQ(d.model.ring()->slots[2].command, "a.other");
    d.model.markSaved();
    EXPECT_FALSE(d.model.unsaved());
}

TEST(RingDesignModel, putCommandKeepsTheSlotsKey) {
    Designing d;
    ASSERT_EQ(d.model.putCommand(1, "a.new", "New"), "");
    EXPECT_EQ(d.model.ring()->slots[1].key, "T");
    EXPECT_EQ(d.model.ring()->slots[1].label, "New");
}

TEST(RingDesignModel, movingASlotSwapsItWithTheOtherKeysAndAll) {
    Designing d;
    ASSERT_EQ(d.model.moveSlot(0, 1), "");
    const curvy::RadialRing* ring = d.model.ring();
    EXPECT_EQ(ring->slots[0].command, "a.two");
    EXPECT_EQ(ring->slots[0].key, "T");
    EXPECT_EQ(ring->slots[1].command, "a.one");
    EXPECT_EQ(ring->slots[1].key, "O");
    EXPECT_EQ(d.model.selectedSlot(), 1);
    d.model.undo();
    EXPECT_EQ(d.model.ring()->slots[0].command, "a.one");
    EXPECT_NE(d.model.moveSlot(7, 0), "");
}

TEST(RingDesignModel, anAddedSlotIsShownUntilACommandFillsIt) {
    Designing d;
    ASSERT_EQ(d.model.addSlot(), "");
    EXPECT_EQ(d.model.selectedSlot(), 3);
    EXPECT_EQ(d.model.ring()->slots.size(), 3u);
    EXPECT_EQ(d.model.shownRing().slots.size(), 4u);
    EXPECT_FALSE(d.model.canUndo());
    ASSERT_EQ(d.model.putCommand(3, "a.four", "Four"), "");
    EXPECT_EQ(d.model.ring()->slots.size(), 4u);
    d.model.selectRing("ring.b");
    d.model.selectRing("ring.a");
    EXPECT_EQ(d.model.shownRing().slots.size(), 4u);
}

TEST(RingDesignModel, theHubAndAResetRing) {
    Designing d;
    ASSERT_EQ(d.model.setHub(std::string("Make"), std::nullopt, std::string("a.other")), "");
    EXPECT_EQ(d.model.ring()->title, "Make");
    EXPECT_EQ(d.model.ring()->caption, "Back");
    EXPECT_TRUE(d.model.draft().isOverridden("ring.a"));
    ASSERT_EQ(d.model.resetRing(), "");
    EXPECT_EQ(d.model.ring()->title, "A");
    EXPECT_EQ(d.model.ring()->hubCommand, "a.hub");
}

TEST(RingDesignModel, ringsOfYourOwnAreMadeCopiedAndDeleted) {
    Designing d;
    EXPECT_EQ(d.model.freeId("ring.a"), "ring.a2");
    EXPECT_EQ(d.model.freeId("mine"), "ring.mine");
    ASSERT_EQ(d.model.duplicateRing(d.model.freeId("ring.a")), "");
    EXPECT_EQ(d.model.selectedRing(), "ring.a2");
    EXPECT_EQ(d.model.ring()->slots.size(), 3u);
    EXPECT_TRUE(d.model.draft().isUserRing("ring.a2"));
    ASSERT_EQ(d.model.newRing("ring.mine", "Mine"), "");
    EXPECT_EQ(d.model.ring()->title, "Mine");
    EXPECT_EQ(d.model.newRing("ring.mine", "Again"), "there is a ring 'ring.mine' already");
    ASSERT_EQ(d.model.setContext("tracing", "ring.mine"), "");
    ASSERT_EQ(d.model.deleteRing(), "");
    EXPECT_EQ(d.model.draft().find("ring.mine"), nullptr);
    EXPECT_EQ(d.model.draft().ringFor("tracing"), nullptr);
    EXPECT_EQ(d.model.selectedRing(), "ring.a");
    EXPECT_EQ(d.model.deleteRing(), "only a ring of your own can be deleted; reset a shipped one instead");
    d.model.undo();
    EXPECT_EQ(d.model.selectedRing(), "ring.mine");
    EXPECT_NE(d.model.draft().find("ring.mine"), nullptr);
}

TEST(RingDesignModel, startingAgainDropsTheHistoryAndKeepsThePickedRing) {
    Designing d;
    d.model.selectRing("ring.b");
    ASSERT_EQ(d.model.putCommand(0, "b.other", "Other"), "");
    d.model.start(twoRings());
    EXPECT_EQ(d.model.selectedRing(), "ring.b");
    EXPECT_FALSE(d.model.canUndo());
    EXPECT_FALSE(d.model.unsaved());
    EXPECT_EQ(d.model.ring()->slots[0].command, "b.bee");
}

TEST(RingDesignModel, theOutlineListsRingsByContextWithTheRingsTheyOpen) {
    curvy::RingSet set;
    set.fromText(R"({ version: 1, contexts: { page: "ring.a", workspace: "ring.b", tracing: "ring.a" }, rings: [
        { id: "ring.a", slots: [ { label: "C", command: "ring.c" }, { label: "X", command: "x.x" } ] },
        { id: "ring.b", hub: "ring.a", slots: [ { label: "E", command: "ring.e" } ] },
        { id: "ring.c", slots: [ { label: "A", command: "ring.a" } ] },
        { id: "ring.d", slots: [ { label: "X", command: "x.x" } ] },
        { id: "ring.e", slots: [ { label: "X", command: "x.x" } ] } ] })");
    std::vector<std::string> rows;
    for (const curvy::RingOutlineRow& row : curvy::ringOutline(set)) {
        rows.push_back(!row.heading.empty() ? "# " + row.heading : std::string(std::size_t(row.depth), '.') + row.ring + (row.again ? " again" : ""));
    }
    // contexts() order: timeline, node, graphEmpty, noDocument, tracing, overPoint, overText, overShape, artboard, page, workspace.
    EXPECT_EQ(rows, (std::vector<std::string>{"# tracing", "ring.a", ".ring.c", "# page", "ring.a again", "# workspace", "ring.b", ".ring.e",
                                              "# nothing opens these", "ring.d"}));
}

TEST(RingDesignModel, aContextIsChangedAndResetAsOneUndoStepEach) {
    Designing d;
    ASSERT_EQ(d.model.setContext("page", "ring.b"), "");
    EXPECT_EQ(d.model.draft().ringFor("page")->id, "ring.b");
    ASSERT_EQ(d.model.resetContext("page"), "");
    EXPECT_EQ(d.model.draft().ringFor("page")->id, "ring.a");
    EXPECT_FALSE(d.model.unsaved());
    d.model.undo();
    EXPECT_EQ(d.model.draft().ringFor("page")->id, "ring.b");
    const int changes = d.changes;
    EXPECT_EQ(d.model.resetContext("workspace"), "");
    EXPECT_EQ(d.changes, changes) << "nothing to reset is no step";
    EXPECT_NE(d.model.resetContext("nowhere"), "");
}
