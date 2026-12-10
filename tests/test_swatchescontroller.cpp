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
    ASSERT_FALSE(controller().tab().onImportPalette.empty());
    controller().tab().onImportPalette.syncCall(controller().tab());
    EXPECT_EQ(said(), "Nothing is open to import into");
    controller().tab().onPaletteFromImage.syncCall(controller().tab());
    EXPECT_EQ(said(), "Nothing is open to add a palette to");
}

TEST_F(SwatchesControllerTest, usingASwatchNeedsASelectedShape) {
    window().newDocument("Swatches", 612.0f, 792.0f);
    controller().tab().onUse(controller().tab(), curvy::Swatch());
    EXPECT_EQ(said(), "Select a shape first, then use the swatch on its fill");
}

