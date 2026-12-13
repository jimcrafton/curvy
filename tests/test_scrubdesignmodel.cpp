#include "testowner.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/services/scrubdesignmodel.h"

#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

    const char* const kDefaults = R"({ version: 1, types: {
        curvyStroke: [ { key: "O", param: "opacity", name: "Opacity", rate: 0.004 }, { key: "H", group: "color", channel: "hue" },
                       { key: "W", param: "width", name: "Width", range: [0.5, 40], rate: 0.08 } ],
        circle: [ { key: "R", param: "radius", low: 0.5 } ] } })";

    // A document first: making one registers curvy's node types.
    class ScrubDesignModelTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_ = owner_.make<curvy::SketchDocument>();
            document_->newBlank("Scrubs", 200.0f, 200.0f);
            live_.fromText(kDefaults);
            model_ = owner_.make<curvy::ScrubDesignModel>(jitnodes::NodeRegistry::instance());
            model_->onChanged.add([this](newui::Model&) {
                ++changes_;
                return newui::SyncReturn::Handled;
            });
            model_->start(live_);
        }

        std::string keys() const {
            std::string text;
            for (const curvy::ScrubTemplate& t : model_->entries()) {
                text += t.key == 0 ? '-' : t.key;
            }
            return text;
        }

        TestOwner owner_;
        curvy::SketchDocument* document_ = nullptr;
        curvy::ScrubSet live_{jitnodes::NodeRegistry::instance()};
        curvy::ScrubDesignModel* model_ = nullptr;
        int changes_ = 0;
    };

}

TEST_F(ScrubDesignModelTest, startsOnTheStrokeWithItsFirstEntryPickedAndNothingUnsaved) {
    EXPECT_EQ("curvyStroke", model_->type());
    EXPECT_EQ(0, model_->picked());
    EXPECT_EQ("OHW", keys());
    EXPECT_FALSE(model_->unsaved());
    EXPECT_FALSE(model_->canUndo());
    EXPECT_EQ(1, changes_);
}

TEST_F(ScrubDesignModelTest, aChangeEditsTheDraftNotTheLiveSetAndUndoes) {
    model_->pick(2);
    EXPECT_EQ("", model_->change([](curvy::ScrubTemplate& t) { t.key = 'T'; }));
    EXPECT_EQ("OHT", keys());
    EXPECT_EQ('W', (*live_.entries("curvyStroke"))[2].key) << "the live set waits for Save";
    EXPECT_TRUE(model_->unsaved());
    EXPECT_TRUE(model_->isChanged("key"));
    EXPECT_FALSE(model_->isChanged("rate"));

    model_->undo();
    EXPECT_EQ("OHW", keys());
    EXPECT_FALSE(model_->unsaved());
    EXPECT_EQ(2, model_->picked());
    model_->redo();
    EXPECT_EQ("OHT", keys());
    model_->markSaved();
    EXPECT_FALSE(model_->unsaved());
}

TEST_F(ScrubDesignModelTest, aKeyTheTypeUsesIsRefusedAndChangesNothing) {
    model_->pick(2);
    EXPECT_NE("", model_->change([](curvy::ScrubTemplate& t) { t.key = 'O'; }));
    EXPECT_EQ("OHW", keys());
    EXPECT_FALSE(model_->canUndo());
}

TEST_F(ScrubDesignModelTest, addMoveAndRemoveEntries) {
    const std::vector<std::string> ids = model_->draft().availableIds("curvyStroke");
    ASSERT_NE(ids.end(), std::find(ids.begin(), ids.end(), "miter"));
    EXPECT_EQ("", model_->addEntry("miter"));
    EXPECT_EQ("OHWM", keys());
    EXPECT_EQ(3, model_->picked());
    EXPECT_NE("", model_->addEntry("width")) << "in use already";

    EXPECT_EQ("", model_->addEntry("color_saturation"));
    EXPECT_EQ(curvy::ScrubEntry::Channel::Saturation, model_->entry()->channel);
    EXPECT_EQ("color", model_->entry()->param);
    EXPECT_EQ('S', model_->entry()->key);

    EXPECT_EQ("", model_->moveEntry(3, 0));
    EXPECT_EQ("MOHWS", keys());
    EXPECT_EQ(0, model_->picked());
    EXPECT_EQ("", model_->removeEntry());
    EXPECT_EQ("OHWS", keys());

    model_->undo();
    model_->undo();
    EXPECT_EQ("OHWMS", keys());
}

TEST_F(ScrubDesignModelTest, theEyeTakesAKeyAwayAndGivesItBack) {
    model_->pick(1);
    EXPECT_EQ("", model_->toggleKey());
    EXPECT_EQ("O-W", keys());
    EXPECT_EQ("", model_->toggleKey());
    EXPECT_EQ("OHW", keys()) << "its shipped key, free again";
}

TEST_F(ScrubDesignModelTest, resetFieldEntryAndTypePutWhatWasShippedBack) {
    model_->pick(2);
    EXPECT_EQ("", model_->change([](curvy::ScrubTemplate& t) {
        t.key = 'T';
        t.rate = 0.5;
        t.name = "Thickness";
    }));
    EXPECT_EQ("", model_->resetField("rate"));
    EXPECT_EQ(0.08, model_->entry()->rate.value_or(0.0));
    EXPECT_EQ('T', model_->entry()->key);
    EXPECT_NE("", model_->resetField("rate")) << "as shipped already";
    EXPECT_NE("", model_->resetField("colour")) << "no such field";

    EXPECT_EQ("", model_->resetEntry());
    EXPECT_EQ("OHW", keys());
    EXPECT_EQ("Width", model_->entry()->name.value_or(""));

    EXPECT_EQ("", model_->removeEntry());
    EXPECT_EQ("", model_->resetType());
    EXPECT_EQ("OHW", keys());
    EXPECT_FALSE(model_->draft().hasOverrides());
    EXPECT_NE("", model_->resetType()) << "as shipped already";
}

TEST_F(ScrubDesignModelTest, pickingATypeOrAnEntryIsNotAnUndoStep) {
    model_->pickType("circle");
    EXPECT_EQ("R", keys());
    EXPECT_EQ(0, model_->picked());
    model_->pick(5);
    EXPECT_EQ(-1, model_->picked());
    EXPECT_FALSE(model_->canUndo());
    model_->pickType("noSuchType");
    EXPECT_EQ("circle", model_->type());
}

TEST_F(ScrubDesignModelTest, startKeepsThePickedTypeAndDropsTheHistory) {
    model_->pickType("circle");
    EXPECT_EQ("", model_->change([](curvy::ScrubTemplate& t) { t.key = 'Q'; }));
    model_->start(live_);
    EXPECT_EQ("circle", model_->type());
    EXPECT_EQ("R", keys());
    EXPECT_FALSE(model_->canUndo());
}

TEST_F(ScrubDesignModelTest, typeGroupsListLooksShapesAndTransforms) {
    const std::vector<curvy::ScrubTypeGroup> some = curvy::scrubTypeGroups(model_->draft(), false);
    ASSERT_EQ(2u, some.size());
    EXPECT_EQ("Looks", some[0].title);
    EXPECT_EQ(std::vector<std::string>{"curvyStroke"}, some[0].types);
    EXPECT_EQ("Shapes", some[1].title);
    EXPECT_EQ(std::vector<std::string>{"circle"}, some[1].types);

    const std::vector<curvy::ScrubTypeGroup> all = curvy::scrubTypeGroups(model_->draft(), true);
    ASSERT_GE(all.size(), 3u);
    EXPECT_EQ("curvyFill", all[0].types[0]);
    EXPECT_EQ("Transforms and deformers", all[2].title);
}

TEST_F(ScrubDesignModelTest, chainTypesUsingSaysWhoElseGivesAKeyToAPart) {
    const std::vector<std::string> users = model_->draft().chainTypesUsing("circle", 'O');
    EXPECT_EQ(std::vector<std::string>{"curvyStroke"}, users) << "a generator's entry shows on the outline the stroke's O is on";
    EXPECT_TRUE(model_->draft().chainTypesUsing("circle", 'Z').empty());
    EXPECT_TRUE(model_->draft().chainTypesUsing("curvyStroke", 'W').empty());
}
