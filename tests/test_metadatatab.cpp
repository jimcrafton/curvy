#include "testsupport.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/panels/metadatatab.h"

#include <filesystem>

namespace {

    class MetadataTabTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Notes", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            tab().refresh();
        }

        curvy::MetadataTab& tab() { return window().documentPanel().metadata(); }
        curvy::SketchDocument& document() { return window().document(); }

        template <typename T>
        T* find(const std::string& name) {
            return dynamic_cast<T*>(tab().findView(name));
        }
        std::string text(const std::string& name) {
            if (auto* field = find<newui::TextField>(name)) {
                return curvy::utf16ToUtf8(field->text());
            }
            if (auto* area = find<newui::TextControl>(name)) {
                return curvy::utf16ToUtf8(area->text());
            }
            if (auto* label = find<newui::Label>(name)) {
                return label->text();
            }
            ADD_FAILURE() << "no field " << name;
            return std::string();
        }
        // Types into the field and presses Enter (or, for the description, leaves it).
        void type(const std::string& name, const std::string& typed) {
            if (auto* field = find<newui::TextField>(name)) {
                field->setText(curvy::utf8ToUtf16(typed));
                field->onReturnPressed(*field);
            } else if (auto* area = find<newui::TextControl>(name)) {
                area->setText(curvy::utf8ToUtf16(typed));
                area->onLostFocus(*area);
            } else {
                ADD_FAILURE() << "no field " << name;
            }
        }
        void runUntilIdle(const std::function<void()>& task) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &task]() {
                task();
                loop.postDelayed(std::chrono::milliseconds(20), [this, &loop]() {
                    if (window().busy()) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }
        void undo() { document().undoStack().undo(); }
        std::string undoName() { return document().undoStack().undoDescription(); }
    };

}

TEST_F(MetadataTabTest, TheDocumentPanelHasAMetadataTabThatFitsItsHeight) {
    curvy::DocumentPanel& panel = window().documentPanel();
    window().panels().setDockCollapsed(curvy::DockSide::Right, false);
    panel.tabs().selectTab(0);
    const float documentTab = panel.bodyHeight();
    panel.tabs().selectTab(2);
    frame_.rootView().updateLayout();
    EXPECT_GT(tab().contentHeight(), 400.0f) << "every section of the form";
    EXPECT_GT(tab().bounds().width(), 100.0f) << "the tab fills its page";
    EXPECT_GT(panel.bodyHeight(), documentTab) << "the panel asks for the form's height, up to its limit";
    EXPECT_NE(nullptr, find<newui::View>("metaSavedBy"));
    EXPECT_NE(nullptr, find<newui::View>("metaTitle"));
    EXPECT_EQ(nullptr, find<newui::View>("sampleCustom")) << "the mockup's sample row is removed";
}

TEST_F(MetadataTabTest, TheFieldsShowTheMetadataAndEachEditIsOneUndoStep) {
    document().setMetadataText(curvy::SketchDocument::MetadataText::Title, "Harbour");
    document().setAuthors({"Ann Lee", "Bo Chen"});
    EXPECT_EQ("Harbour", text("metaTitle")) << "an edit made elsewhere reads into the tab";
    EXPECT_EQ("Ann Lee, Bo Chen", text("metaAuthors"));

    type("metaTitle", "Harbour at dusk");
    EXPECT_EQ("Harbour at dusk", document().metadata().title);
    EXPECT_EQ("Change Title", undoName());
    type("metaKeywords", "sea, , boats ,dusk");
    EXPECT_EQ((std::vector<std::string>{"sea", "boats", "dusk"}), document().metadata().keywords);
    EXPECT_EQ("sea, boats, dusk", text("metaKeywords"));
    type("metaDescription", "Two boats.\nEvening.");
    EXPECT_EQ("Two boats.\nEvening.", document().metadata().description);
    type("metaCopyright", "(c) 2026 Ann Lee");
    type("metaLicence", "CC BY 4.0");
    EXPECT_EQ("CC BY 4.0", document().metadata().licence);
    EXPECT_TRUE(document().isModified());

    const std::size_t steps = document().undoStack().depth();
    type("metaTitle", "Harbour at dusk");
    EXPECT_EQ(steps, document().undoStack().depth()) << "Enter on an unchanged field is no step";

    undo();
    EXPECT_EQ("", text("metaLicence")) << "undo reads back into the tab";
    undo();
    undo();
    undo();
    EXPECT_EQ("", text("metaKeywords"));
    undo();
    EXPECT_EQ("Harbour", text("metaTitle"));
}

TEST_F(MetadataTabTest, CustomFieldsAreAddedEditedAndRemoved) {
    EXPECT_EQ(0u, tab().customRowCount());
    type("metaNewName", "Client");
    type("metaNewValue", "Acme");
    EXPECT_EQ(1u, tab().customRowCount());
    ASSERT_NE(nullptr, document().metadata().field("Client"));
    EXPECT_EQ("Acme", document().metadata().field("Client")->value);
    EXPECT_EQ("", text("metaNewName")) << "the add row empties for the next one";
    EXPECT_EQ("Client", text("metaCustomName0"));
    EXPECT_EQ("Acme", text("metaCustomValue0"));

    auto* type = find<newui::DropDownList>("metaNewType");
    ASSERT_NE(nullptr, type);
    type->setSelectedIndex(std::size_t(1));
    find<newui::TextField>("metaNewName")->setText(u"Hours");
    find<newui::TextField>("metaNewValue")->setText(u"soon");
    tab().addField();
    EXPECT_EQ("Hours: needs a number", tab().customNote());
    EXPECT_EQ(nullptr, document().metadata().field("Hours")) << "refused, nothing changes";
    find<newui::TextField>("metaNewValue")->setText(u"12.50");
    tab().addField();
    EXPECT_EQ("", tab().customNote());
    ASSERT_NE(nullptr, document().metadata().field("Hours"));
    EXPECT_EQ(curvy::MetadataFieldType::Number, document().metadata().field("Hours")->type);
    EXPECT_EQ("12.5", text("metaCustomValue1")) << "the stored form";

    find<newui::TextField>("metaNewName")->setText(u"Client");
    tab().addField();
    EXPECT_EQ("There is already a field called Client", tab().customNote());

    this->type("metaCustomValue1", "x");
    EXPECT_EQ("Hours: needs a number", tab().customNote());
    this->type("metaCustomValue0", "Acme Ltd");
    EXPECT_EQ("Acme Ltd", document().metadata().field("Client")->value);

    auto* remove = find<newui::Button>("metaCustomRemove0");
    ASSERT_NE(nullptr, remove);
    remove->onClick(*remove);
    EXPECT_EQ(1u, tab().customRowCount());
    EXPECT_EQ(nullptr, document().metadata().field("Client"));
    EXPECT_EQ("Hours", text("metaCustomName0")) << "the rows follow the fields";
    undo();
    EXPECT_EQ(2u, tab().customRowCount()) << "undo puts it back";
    EXPECT_EQ("Client", text("metaCustomName0"));
}

TEST_F(MetadataTabTest, CoordinatesAreTypedOrPastedAndShownBack) {
    type("metaPlace", "Paris");
    EXPECT_EQ("Give the coordinates first", tab().locationNote());
    EXPECT_FALSE(document().metadata().location.has_value());

    type("metaCoordinates", "48\xC2\xB0" "51'30\"N 2\xC2\xB0" "17'40\"E");
    ASSERT_TRUE(document().metadata().location.has_value());
    EXPECT_NEAR(48.858333, document().metadata().location->latitude, 1e-6);
    EXPECT_NEAR(2.294444, document().metadata().location->longitude, 1e-6);
    EXPECT_EQ("48.858333, 2.294444", text("metaCoordinates"));
    EXPECT_EQ("", tab().locationNote());
    EXPECT_EQ("Change Location", undoName());

    type("metaCoordinates", "https://www.openstreetmap.org/?mlat=48.8583701&mlon=2.2944813#map=17/48.85837/2.29448");
    EXPECT_DOUBLE_EQ(48.8583701, document().metadata().location->latitude);
    const std::size_t steps = document().undoStack().depth();
    auto* coordinates = find<newui::TextField>("metaCoordinates");
    coordinates->onLostFocus(*coordinates);
    EXPECT_EQ(steps, document().undoStack().depth()) << "leaving the field as shown keeps the full values";
    EXPECT_DOUBLE_EQ(48.8583701, document().metadata().location->latitude);

    type("metaCoordinates", "somewhere nice");
    EXPECT_NE(std::string::npos, tab().locationNote().find("Could not read those coordinates"));
    EXPECT_DOUBLE_EQ(48.8583701, document().metadata().location->latitude) << "unchanged";

    type("metaAltitude", "35.5");
    EXPECT_EQ(35.5, document().metadata().location->altitude.value_or(0.0));
    type("metaAltitude", "high");
    EXPECT_EQ("Altitude needs a number of metres", tab().locationNote());
    type("metaPlace", "Champ de Mars");
    EXPECT_EQ("Champ de Mars", document().metadata().location->placeName);
    EXPECT_DOUBLE_EQ(48.8583701, document().metadata().location->latitude) << "the place keeps the coordinates";

    tab().clearLocation();
    EXPECT_FALSE(document().metadata().location.has_value());
    EXPECT_EQ("", text("metaCoordinates"));
    EXPECT_EQ("", text("metaPlace"));
    undo();
    EXPECT_EQ("Champ de Mars", text("metaPlace"));
    type("metaCoordinates", "");
    EXPECT_FALSE(document().metadata().location.has_value()) << "an emptied field removes the location";
}

TEST_F(MetadataTabTest, TheDatesAndTheFileVersionShowAfterASave) {
    EXPECT_EQ("not saved yet", text("metaCreated"));
    EXPECT_EQ("not saved yet", text("metaFormatVersion"));
    EXPECT_EQ("not saved yet", text("metaSavedBy"));
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyMetadataTab.curvy";
    runUntilIdle([this, &file]() { window().saveFile(file.u8string()); });
    ASSERT_TRUE(std::filesystem::exists(file)) << "the editor's Save ran";
    std::filesystem::remove(file);
    EXPECT_NE("not saved yet", text("metaCreated")) << "the tab reads the document again after the save's task";
    EXPECT_NE(std::string::npos, text("metaCreated").find(" UTC"));
    EXPECT_EQ("version " + std::to_string(document().savedFormatVersion()), text("metaFormatVersion"));
    EXPECT_EQ("curvy " + document().savedAppVersion(), text("metaSavedBy"));
}
