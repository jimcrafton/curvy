#include "curvy/ui/swatches/rampmodel.h"

#include <gtest/gtest.h>

namespace {

    curvy::RampModel four() {
        return curvy::RampModel::fromText("0 0 monotone, 0.4 0.55 monotone, 0.7 0.9 smooth, 1 0.95 linear");
    }

}

TEST(RampModel, aNewModelIsTheStraightLineAndItsTextRoundTrips) {
    curvy::RampModel model;
    EXPECT_EQ(2u, model.size());
    EXPECT_FLOAT_EQ(0.25f, model.eval(0.25f));
    const curvy::RampModel again = curvy::RampModel::fromText(four().text());
    EXPECT_EQ(four().text(), again.text());
    EXPECT_EQ(4u, again.size());
}

TEST(RampModel, aBadTextIsRefusedWithTheReasonAndChangesNothing) {
    curvy::RampModel model = four();
    const std::string before = model.text();
    EXPECT_NE("", model.setText("0 0, 0.5 oops"));
    EXPECT_EQ(before, model.text());
    std::string error;
    const curvy::RampModel fallback = curvy::RampModel::fromText("nonsense", &error);
    EXPECT_NE("", error);
    EXPECT_EQ(2u, fallback.size());
    EXPECT_EQ("", model.setText("0 1, 1 0"));
    EXPECT_EQ(2u, model.size());
}

TEST(RampModel, aPointStaysBetweenItsNeighboursAndSharesAPositionOnlyWhenAsked) {
    curvy::RampModel model = four();
    model.movePoint(1, 0.9f, 0.5f);
    EXPECT_LT(model.points()[1].pos, 0.7f);
    EXPECT_FLOAT_EQ(0.5f, model.points()[1].value);
    model.movePoint(1, 0.9f, 0.5f, true);
    EXPECT_FLOAT_EQ(0.7f, model.points()[1].pos) << "Shift lets two points share a position: a step";
    model.movePoint(1, -3.0f, 0.5f, true);
    EXPECT_FLOAT_EQ(0.0f, model.points()[1].pos);
    EXPECT_EQ(4u, model.size());
}

TEST(RampModel, addingAPointPutsItOnTheCurveWithTheInterpolationOfThePointBefore) {
    curvy::RampModel model = four();
    const float expected = model.eval(0.55f);
    const std::size_t at = model.addPoint(0.55f);
    EXPECT_EQ(2u, at);
    EXPECT_EQ(5u, model.size());
    EXPECT_EQ(2u, model.selected());
    EXPECT_FLOAT_EQ(expected, model.points()[at].value);
    EXPECT_EQ(jitnodes::RampInterp::monotone, model.points()[at].interp);
    EXPECT_NEAR(expected, model.eval(0.55f), 1e-5);
}

TEST(RampModel, thereAreAlwaysAtLeastTwoPoints) {
    curvy::RampModel model = four();
    model.select(3);
    EXPECT_TRUE(model.removePoint(3));
    EXPECT_EQ(2u, model.selected());
    EXPECT_TRUE(model.removePoint(0));
    EXPECT_EQ(2u, model.size());
    EXPECT_FALSE(model.removePoint(0)) << "the last two stay";
    EXPECT_FALSE(model.removePoint(9));
    EXPECT_EQ(2u, model.size());
}

TEST(RampModel, hitFindsTheNearestPointWithinTheTolerances) {
    const curvy::RampModel model = four();
    EXPECT_EQ(1u, model.hit(0.41f, 0.54f, 0.03f, 0.03f).value());
    EXPECT_FALSE(model.hit(0.55f, 0.2f, 0.03f, 0.03f).has_value());
    EXPECT_EQ(3u, model.hit(0.99f, 0.9f, 0.03f, 0.08f).value());
}

TEST(RampModel, setValueAndInterpAndPositionEditThePoint) {
    curvy::RampModel model = four();
    model.setValue(2, 0.1f);
    EXPECT_FLOAT_EQ(0.1f, model.points()[2].value);
    model.setInterp(2, jitnodes::RampInterp::constant);
    EXPECT_EQ(jitnodes::RampInterp::constant, model.points()[2].interp);
    model.setPosition(2, 0.5f);
    EXPECT_FLOAT_EQ(0.5f, model.points()[2].pos);
    model.setValue(99, 1.0f);
    model.setInterp(99, jitnodes::RampInterp::smooth);
    EXPECT_EQ(4u, model.size());
}

TEST(RampModel, everyChangeFiresOnChangedOnceAndARefusedOneFiresNothing) {
    curvy::RampModel model = four();
    int fired = 0;
    model.onChanged += [&fired](newui::Model&) {
        ++fired;
        return newui::SyncReturn::Handled;
    };
    model.movePoint(1, 0.5f, 0.5f);
    model.addPoint(0.2f);
    model.removePoint(1);
    model.setInterp(0, jitnodes::RampInterp::constant);
    model.applyPreset("Linear");
    EXPECT_EQ("", model.setText("0 1, 1 0"));
    EXPECT_EQ(6, fired);
    model.select(1);
    EXPECT_EQ(7, fired) << "the selection is part of the model";
    model.select(1);
    model.select(9);
    model.setInterp(1, model.points()[1].interp);
    EXPECT_NE("", model.setText("nonsense"));
    EXPECT_FALSE(model.removePoint(0));
    EXPECT_FALSE(model.applyPreset("no such preset"));
    EXPECT_EQ(7, fired) << "nothing changed, nothing fired";
}

TEST(RampModel, loadReplacesEverythingAndFallsBackToTheDefaultRamp) {
    curvy::RampModel model = four();
    model.select(3);
    int fired = 0;
    model.onChanged += [&fired](newui::Model&) {
        ++fired;
        return newui::SyncReturn::Handled;
    };
    std::string error;
    model.load("0 0.2 linear, 0.5 0.8 smooth, 1 1 linear", &error);
    EXPECT_EQ("", error);
    EXPECT_EQ(3u, model.size());
    EXPECT_EQ(0u, model.selected());
    model.load("nonsense", &error);
    EXPECT_NE("", error);
    EXPECT_EQ(2u, model.size());
    EXPECT_FLOAT_EQ(0.25f, model.eval(0.25f));
    EXPECT_EQ(2, fired);
}

TEST(RampModel, everyPresetIsAValidRampAndAnUnknownOneIsRefused) {
    curvy::RampModel model;
    for (const std::string& name : curvy::RampModel::presetNames()) {
        EXPECT_TRUE(model.applyPreset(name)) << name;
        EXPECT_GE(model.size(), 2u) << name;
        EXPECT_EQ("", jitnodes::Ramp::check(model.text())) << name;
        EXPECT_EQ(0u, model.selected());
    }
    EXPECT_FALSE(model.applyPreset("no such preset"));
    model.applyPreset("Step");
    EXPECT_FLOAT_EQ(0.0f, model.eval(0.3f));
    EXPECT_FLOAT_EQ(1.0f, model.eval(0.8f));
}
