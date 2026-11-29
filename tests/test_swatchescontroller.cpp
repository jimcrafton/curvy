#include "testsupport.h"

#include <stdexcept>

namespace {

    class SwatchesControllerTest : public curvytest::WorkspaceTest {
    protected:
        curvy::SwatchesController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::SwatchesController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no SwatchesController");
        }

        std::string said() {
            return window().workspace().hintKeys();
        }
    };

}

TEST_F(SwatchesControllerTest, theTabIsTheOneInTheDocumentPanel) {
    EXPECT_EQ(&controller().tab(), &window().swatchesTab());
    EXPECT_FALSE(controller().tab().documentOpen());
    window().newDocument("Swatches", 612.0f, 792.0f);
    EXPECT_TRUE(controller().tab().documentOpen());
}

TEST_F(SwatchesControllerTest, importingNeedsADocument) {
    ASSERT_TRUE(static_cast<bool>(controller().tab().onImportPalette));
    controller().tab().onImportPalette();
    EXPECT_EQ(said(), "Nothing is open to import into");
    controller().tab().onPaletteFromImage();
    EXPECT_EQ(said(), "Nothing is open to add a palette to");
}

TEST_F(SwatchesControllerTest, usingASwatchNeedsASelectedShape) {
    window().newDocument("Swatches", 612.0f, 792.0f);
    controller().tab().onUse(curvy::Swatch());
    EXPECT_EQ(said(), "Select a shape first, then use the swatch on its fill");
}

TEST_F(SwatchesControllerTest, theCardsMenusStopCallingAControllerThatIsGone) {
    curvy::SwatchPaletteController* card = window().nodePanel().swatches();
    ASSERT_NE(card, nullptr);
    ASSERT_TRUE(static_cast<bool>(card->onImportPalette));
    ASSERT_TRUE(static_cast<bool>(card->onSelectUsers));
    controller().free();
    EXPECT_FALSE(static_cast<bool>(card->onImportPalette));
    EXPECT_FALSE(static_cast<bool>(card->onPaletteFromImage));
    EXPECT_FALSE(static_cast<bool>(card->onSelectUsers));
}
