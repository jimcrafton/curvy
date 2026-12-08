#include "curvy/document/sketchdocument.h"
#include "testowner.h"
#include "testsupport.h"

#include <gtest/gtest.h>

#include <filesystem>

using curvy::FrameRange;

TEST(AnimationSettings, aNewDocumentRunsFrames0To48At24WithNoWorkRange) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Fresh", 100.0f, 100.0f);
    EXPECT_EQ(document.frameRange(), (FrameRange{0, 48}));
    EXPECT_FALSE(document.workRange());
    EXPECT_EQ(document.playRange(), (FrameRange{0, 48}));
    EXPECT_DOUBLE_EQ(document.frameRate(), 24.0);
}

TEST(AnimationSettings, theFrameRangeAndTheRateAreUndoStepsAndBadOnesAreRefused) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Steps", 100.0f, 100.0f);
    int changes = 0;
    document.onTimelineChanged += [&changes](curvy::SketchDocument&) {
        ++changes;
        return newui::SyncReturn::Ignored;
    };
    const std::size_t depth = document.undoStack().depth();
    document.setFrameRange({10, 90});
    document.setFrameRate(30.0);
    EXPECT_EQ(document.undoStack().depth(), depth + 2);
    EXPECT_EQ(changes, 2);
    EXPECT_TRUE(document.isModified());
    document.setFrameRange({10, 90});
    document.setFrameRate(30.0);
    EXPECT_EQ(document.undoStack().depth(), depth + 2) << "the same values are no change";

    document.undoStack().undo();
    EXPECT_DOUBLE_EQ(document.frameRate(), 24.0);
    document.undoStack().undo();
    EXPECT_EQ(document.frameRange(), (FrameRange{0, 48}));
    document.undoStack().redo();
    document.undoStack().redo();
    EXPECT_EQ(document.frameRange(), (FrameRange{10, 90}));
    EXPECT_DOUBLE_EQ(document.frameRate(), 30.0);

    EXPECT_THROW(document.setFrameRange({5, 5}), std::runtime_error);
    EXPECT_THROW(document.setFrameRange({-1, 5}), std::runtime_error);
    EXPECT_THROW(document.setFrameRange({0, FrameRange::kMostFrames + 1}), std::runtime_error);
    EXPECT_THROW(document.setFrameRate(0.0), std::runtime_error);
    EXPECT_THROW(document.setFrameRate(1000.0), std::runtime_error);
}

TEST(AnimationSettings, theWorkRangeIsNotAStepAndCountsOnlyInsideTheFrameRange) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Work", 100.0f, 100.0f);
    const std::size_t depth = document.undoStack().depth();
    document.setWorkRange(FrameRange{20, 40});
    EXPECT_EQ(document.undoStack().depth(), depth);
    EXPECT_TRUE(document.isModified());
    EXPECT_EQ(document.playRange(), (FrameRange{20, 40}));

    document.setFrameRange({0, 30});
    EXPECT_EQ(document.workRange(), (FrameRange{20, 30}));
    document.setFrameRange({0, 10});
    EXPECT_FALSE(document.workRange());
    EXPECT_EQ(document.playRange(), (FrameRange{0, 10}));
    document.undoStack().undo();
    document.undoStack().undo();
    EXPECT_EQ(document.workRange(), (FrameRange{20, 40})) << "what was set comes back with the frames";
    EXPECT_THROW(document.setWorkRange(FrameRange{9, 8}), std::runtime_error);
    document.setWorkRange(std::nullopt);
    EXPECT_FALSE(document.workRange());
}

TEST(AnimationSettings, theyAreSavedWithTheDocumentAndResetByNew) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Saved", 100.0f, 100.0f);
    document.setFrameRange({1, 120});
    document.setWorkRange(FrameRange{40, 60});
    document.setFrameRate(12.0);
    const std::filesystem::path path = curvytest::tempFile("curvy_test_animation.curvy");
    std::filesystem::remove(path);
    ASSERT_TRUE(document.save(path.u8string()));

    auto& loaded = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
    EXPECT_EQ(loaded.frameRange(), (FrameRange{1, 120}));
    EXPECT_EQ(loaded.workRange(), (FrameRange{40, 60}));
    EXPECT_DOUBLE_EQ(loaded.frameRate(), 12.0);

    loaded.newBlank("Fresh", 100.0f, 100.0f);
    EXPECT_EQ(loaded.frameRange(), (FrameRange{0, 48}));
    EXPECT_FALSE(loaded.workRange());
    EXPECT_DOUBLE_EQ(loaded.frameRate(), 24.0);
    std::filesystem::remove(path);
}
