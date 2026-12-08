#include "curvy/document/inputattributes.h"
#include "curvy/document/strokerecorder.h"

#include <gtest/gtest.h>

#include <cmath>

namespace {

    curvy::ToolEvent eventAt(double x, double y, double time, float pressure = 1.0f, bool pen = false) {
        curvy::ToolEvent event;
        event.document = BLPoint(x, y);
        event.view = newui::Point(float(x), float(y));
        event.time = time;
        event.pen = pen;
        event.hasPressure = pen;
        event.pressure = pressure;
        return event;
    }

    curvy::StrokeData straightLine(double speed, int count) {
        curvy::StrokeRecorder recorder;
        recorder.begin(eventAt(0.0, 0.0, 10.0));
        for (int i = 1; i < count; ++i) {
            recorder.add(eventAt(speed * 0.01 * i, 0.0, 10.0 + 0.01 * i));
        }
        return recorder.data();
    }

}

TEST(StrokeRecorder, keepsSamplesInOrderWithTheirTimes) {
    curvy::StrokeRecorder recorder;
    recorder.begin(eventAt(0.0, 0.0, 5.0));
    EXPECT_TRUE(recorder.recording());
    EXPECT_TRUE(recorder.add(eventAt(3.0, 4.0, 5.5)));
    recorder.end(eventAt(6.0, 8.0, 6.0));
    EXPECT_FALSE(recorder.recording());
    ASSERT_EQ(3u, recorder.data().size());
    EXPECT_DOUBLE_EQ(1.0, recorder.data().duration());
    EXPECT_DOUBLE_EQ(10.0, recorder.data().length());
}

TEST(StrokeRecorder, dropsSamplesNearerThanTheMinimumButAlwaysKeepsTheLast) {
    curvy::StrokeRecorder recorder;
    recorder.setMinDistance(2.0);
    recorder.begin(eventAt(0.0, 0.0, 0.0));
    EXPECT_FALSE(recorder.add(eventAt(0.5, 0.0, 0.1)));
    EXPECT_TRUE(recorder.add(eventAt(3.0, 0.0, 0.2)));
    EXPECT_FALSE(recorder.add(eventAt(3.5, 0.0, 0.3)));
    recorder.end(eventAt(3.6, 0.0, 0.4));
    ASSERT_EQ(3u, recorder.data().size());
    EXPECT_DOUBLE_EQ(3.6, recorder.data().samples.back().x);
}

TEST(StrokeRecorder, cancelForgetsTheStroke) {
    curvy::StrokeRecorder recorder;
    recorder.begin(eventAt(0.0, 0.0, 0.0));
    recorder.add(eventAt(5.0, 0.0, 0.1));
    recorder.cancel();
    EXPECT_FALSE(recorder.recording());
    EXPECT_TRUE(recorder.data().empty());
    EXPECT_FALSE(recorder.add(eventAt(9.0, 0.0, 0.2)));
}

TEST(InputAttributePipeline, aStraightLineGivesTimeArcLengthAndVelocity) {
    const curvy::StrokeData stroke = straightLine(100.0, 20);
    const auto geometry = curvy::InputAttributePipeline::standard().build(stroke);
    ASSERT_EQ(stroke.size(), geometry->pointCount());
    ASSERT_EQ(1u, geometry->primitiveCount());
    const std::size_t last = stroke.size() - 1;
    EXPECT_NEAR(0.19, (*geometry->findPointAttrib("t"))[last], 1e-4);
    EXPECT_NEAR(19.0, (*geometry->findPointAttrib("s"))[last], 1e-3);
    EXPECT_NEAR(100.0, (*geometry->findPointAttrib("vx"))[last], 0.5);
    EXPECT_NEAR(0.0, (*geometry->findPointAttrib("vy"))[last], 1e-3);
    EXPECT_NEAR(100.0, (*geometry->findPointAttrib("speed"))[last], 0.5);
    EXPECT_NEAR(0.0, (*geometry->findPointAttrib("heading"))[last], 1e-3);
    EXPECT_NEAR(19.0, geometry->detail("strokeLength"), 1e-3);
    EXPECT_NEAR(0.19, geometry->detail("strokeDuration"), 1e-4);
}

TEST(InputAttributePipeline, aMouseGetsFullPressureAndNoTilt) {
    const auto geometry = curvy::InputAttributePipeline::standard().build(straightLine(50.0, 5));
    for (std::size_t i = 0; i < geometry->pointCount(); ++i) {
        EXPECT_EQ(1.0f, (*geometry->findPointAttrib("pressure"))[i]);
        EXPECT_EQ(1.0f, (*geometry->findPointAttrib("w"))[i]);
        EXPECT_EQ(0.0f, (*geometry->findPointAttrib("tiltX"))[i]);
        EXPECT_EQ(0.0f, (*geometry->findPointAttrib("twist"))[i]);
    }
    EXPECT_EQ(0.0f, geometry->detail("pen"));
}

TEST(InputAttributePipeline, aPenKeepsPressureTiltAndTheFlag) {
    curvy::StrokeRecorder recorder;
    curvy::ToolEvent first = eventAt(0.0, 0.0, 1.0, 0.2f, true);
    first.hasTilt = true;
    first.tiltX = 30.0f;
    first.twist = 90.0f;
    recorder.begin(first);
    recorder.end(eventAt(10.0, 0.0, 1.1, 0.0f, true));
    const auto geometry = curvy::InputAttributePipeline::standard().build(recorder.data());
    EXPECT_NEAR(0.2f, (*geometry->findPointAttrib("pressure"))[0], 1e-6);
    EXPECT_NEAR(0.2f, (*geometry->findPointAttrib("w"))[0], 1e-6);
    EXPECT_NEAR(0.05f, (*geometry->findPointAttrib("w"))[1], 1e-6) << "w never drops below 0.05";
    EXPECT_NEAR(30.0f, (*geometry->findPointAttrib("tiltX"))[0], 1e-6);
    EXPECT_NEAR(90.0f, (*geometry->findPointAttrib("twist"))[0], 1e-6);
    EXPECT_EQ(1.0f, geometry->detail("pen"));
}

TEST(InputAttributePipeline, anEmptyStrokeGivesAnEmptyGeometryAndEveryCalculatorNamesItsOutputs) {
    const curvy::InputAttributePipeline pipeline = curvy::InputAttributePipeline::standard();
    EXPECT_EQ(0u, pipeline.build(curvy::StrokeData())->pointCount());
    EXPECT_EQ(4u, pipeline.size());
    EXPECT_EQ(15u, pipeline.outputs().size());
}
