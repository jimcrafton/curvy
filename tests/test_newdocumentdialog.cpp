#include "curvy/ui/dialogs/newdocumentdialogsession.h"

#include "testsupport.h"

using curvy::NewDocumentModel;
using curvy::utf16ToUtf8;
using curvy::newdocdialog::Session;

namespace {

    // The dialog loaded from Resources/newdocument.newui and driven like a user would, without showing it.
    class NewDocumentDialogTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            dialog_.setName("newdocument");
            ASSERT_TRUE(newui::Bundle::instance().loadDialog(dialog_));
            session_ = std::make_unique<Session>(dialog_.rootView(), model_);
            session_->wire([](newui::DialogResult) {});
            session_->start();
            dialog_.rootView().updateLayout();
        }

        void TearDown() override {
            session_.reset();
            WorkspaceTest::TearDown();
        }

        template <typename T>
        T* find(const char* name) {
            return dynamic_cast<T*>(dialog_.rootView().findView(name));
        }

        newui::Dialog dialog_;
        NewDocumentModel model_;
        std::unique_ptr<Session> session_;
    };
}

TEST_F(NewDocumentDialogTest, LoadsWithItsPositionAndAllItsControls) {
    EXPECT_EQ(newui::DialogPosition::CenterOnRootView, dialog_.position());
    EXPECT_NE(nullptr, find<newui::SegmentedControl>("categoryControl"));
    EXPECT_NE(nullptr, find<newui::ListView>("presetList"));
    EXPECT_NE(nullptr, find<newui::TextField>("widthField"));
    EXPECT_NE(nullptr, find<newui::TextField>("heightField"));
    EXPECT_NE(nullptr, find<newui::DropDownList>("unitCombo"));
    EXPECT_NE(nullptr, find<newui::SegmentedControl>("colorModeControl"));
    EXPECT_NE(nullptr, find<newui::ToolbarButton>("landscapeButton"));
    EXPECT_NE(nullptr, find<newui::ToolbarButton>("portraitButton"));
    EXPECT_NE(nullptr, find<newui::ToolbarButton>("linkProportionsButton"));
    EXPECT_NE(nullptr, find<newui::DropDownList>("ppiPresetCombo"));
    EXPECT_NE(nullptr, find<newui::Label>("summaryLabel"));
    EXPECT_NE(nullptr, find<curvy::PagePreview>("pagePreview"));
}

TEST_F(NewDocumentDialogTest, OpensOnLetter) {
    EXPECT_EQ(4u, find<newui::SegmentedControl>("categoryControl")->segments().size());
    ASSERT_NE(nullptr, find<newui::ListView>("presetList")->model());
    EXPECT_EQ(10u, find<newui::ListView>("presetList")->model()->size()) << "the Print list has ten presets";
    EXPECT_EQ("8.5", utf16ToUtf8(find<newui::TextField>("widthField")->text()));
    EXPECT_EQ("11", utf16ToUtf8(find<newui::TextField>("heightField")->text()));
    EXPECT_EQ(1u, find<newui::SegmentedControl>("colorModeControl")->selectedIndex()) << "Letter is a CMYK preset";
    EXPECT_TRUE(find<newui::ToolbarButton>("portraitButton")->isChecked());
    EXPECT_FALSE(find<newui::ToolbarButton>("landscapeButton")->isChecked());
}

TEST_F(NewDocumentDialogTest, TheFormFollowsTheModel) {
    model_.setWidth(5.0);
    EXPECT_EQ("5", utf16ToUtf8(find<newui::TextField>("widthField")->text()));
    model_.setColorMode(curvy::ColorSpace::RGB);
    EXPECT_EQ(0u, find<newui::SegmentedControl>("colorModeControl")->selectedIndex());
    NewDocumentModel other;
    other.setName("Poster");
    other.setLandscape(true);
    model_.assign(other);
    EXPECT_EQ("Poster", utf16ToUtf8(find<newui::TextField>("newDocumentName")->text()));
    EXPECT_TRUE(find<newui::ToolbarButton>("landscapeButton")->isChecked());
}

TEST_F(NewDocumentDialogTest, TypedFieldsAreAllTakenWhenTheUnitChanges) {
    find<newui::TextField>("newDocumentName")->setText(u"Card");
    find<newui::TextField>("ppiField")->setText(u"150");
    find<newui::TextField>("widthField")->setText(u"5");
    find<newui::DropDownList>("unitCombo")->setSelectedIndex(std::size_t(curvy::LengthUnit::Points));
    EXPECT_EQ("Card", model_.name());
    EXPECT_DOUBLE_EQ(150.0, model_.ppi());
    EXPECT_DOUBLE_EQ(360.0, model_.width()) << "5 in typed, then shown in points";
}

TEST_F(NewDocumentDialogTest, ANonAsciiNameSurvivesBothWays) {
    find<newui::TextField>("newDocumentName")->setText(u"Caf\x00e9");
    find<newui::DropDownList>("unitCombo")->setSelectedIndex(std::size_t(curvy::LengthUnit::Points));
    EXPECT_EQ("Caf\xc3\xa9", model_.name()) << "the typed name reaches the model as UTF-8";
    NewDocumentModel other;
    other.setName("\xc3\x9c" "ber");
    model_.assign(other);
    EXPECT_EQ(std::u16string(u"\x00dc") + u"ber", find<newui::TextField>("newDocumentName")->text()) << "a UTF-8 name is shown as its characters";
}

TEST(NewDocumentModelEvents, everyChangeFiresOnChangedAndAssignCopiesTheSettings) {
    NewDocumentModel model;
    int fired = 0;
    model.onChanged += [&fired](newui::Model&) {
        ++fired;
        return newui::SyncReturn::Handled;
    };
    model.setName("A");
    model.setWidth(4.0);
    model.setPpi(72.0);
    model.setUnit(curvy::LengthUnit::Points);
    model.setBackground(curvy::PageBackground::Transparent);
    EXPECT_EQ(5, fired);
    model.setPpi(-1.0);
    model.setWidth(0.0);
    EXPECT_EQ(5, fired) << "a refused value changes nothing";

    NewDocumentModel copy;
    copy.assign(model);
    EXPECT_EQ("A", copy.name());
    EXPECT_EQ(curvy::LengthUnit::Points, copy.unit());
    EXPECT_DOUBLE_EQ(model.width(), copy.width());
    EXPECT_EQ(curvy::PageBackground::Transparent, copy.background());
    EXPECT_EQ(5, fired) << "the copy has no subscribers of its own";
}

TEST_F(NewDocumentDialogTest, ChoosingAPresetLoadsIt) {
    find<newui::SegmentedControl>("categoryControl")->setSelectedIndex(1);   // Web
    auto* list = find<newui::ListView>("presetList");
    EXPECT_EQ(6u, list->model()->size());
    EXPECT_EQ("1920", utf16ToUtf8(find<newui::TextField>("widthField")->text()));
    EXPECT_EQ("1080", utf16ToUtf8(find<newui::TextField>("heightField")->text()));
    EXPECT_EQ(0u, find<newui::SegmentedControl>("colorModeControl")->selectedIndex()) << "Full HD is an RGB preset";
    EXPECT_TRUE(find<newui::ToolbarButton>("landscapeButton")->isChecked());
    EXPECT_FALSE(find<newui::ToolbarButton>("portraitButton")->isChecked());
    auto* preview = find<curvy::PagePreview>("pagePreview");
    EXPECT_EQ(1920.0f, preview->pageWidth());
    EXPECT_EQ("1920 px", preview->widthLabel());

    list->setSelectedIndex(std::size_t(5));   // Banner 728 x 90
    EXPECT_EQ("728", utf16ToUtf8(find<newui::TextField>("widthField")->text()));
    EXPECT_EQ("90", utf16ToUtf8(find<newui::TextField>("heightField")->text()));
}

TEST_F(NewDocumentDialogTest, UnitsOrientationAndLinkedProportionsFollowTheNumbers) {
    find<newui::SegmentedControl>("categoryControl")->setSelectedIndex(1);
    find<newui::ListView>("presetList")->setSelectedIndex(std::size_t(5));   // 728 x 90 px
    auto* widthField = find<newui::TextField>("widthField");
    auto* heightField = find<newui::TextField>("heightField");

    find<newui::DropDownList>("unitCombo")->setSelectedIndex(std::size_t(4));   // inches
    EXPECT_EQ("10.11", utf16ToUtf8(widthField->text())) << "px to in at 72 ppi keeps the physical size";
    EXPECT_NE(std::string::npos, find<newui::Label>("summaryLabel")->text().find("728 x 90 pt"));

    find<newui::ToolbarButton>("portraitButton")->setChecked(true);
    EXPECT_EQ("1.25", utf16ToUtf8(widthField->text())) << "portrait swaps width and height";
    EXPECT_EQ("10.11", utf16ToUtf8(heightField->text()));
    EXPECT_FALSE(find<newui::ToolbarButton>("landscapeButton")->isChecked());

    auto* link = find<newui::ToolbarButton>("linkProportionsButton");
    link->setChecked(true);
    widthField->setText(u"2.5");
    widthField->onReturnPressed(*widthField);
    EXPECT_EQ("20.22", utf16ToUtf8(heightField->text())) << "linked proportions scale the height";
    link->setChecked(false);
}

TEST_F(NewDocumentDialogTest, ResolutionColorModeAndBackgroundChangeTheModel) {
    find<newui::DropDownList>("ppiPresetCombo")->setSelectedIndex(std::size_t(1));   // 96 ppi
    EXPECT_EQ("96", utf16ToUtf8(find<newui::TextField>("ppiField")->text()));
    find<newui::SegmentedControl>("colorModeControl")->setSelectedIndex(1);
    EXPECT_EQ(curvy::ColorSpace::CMYK, model_.colorMode());
    find<newui::DropDownList>("backgroundCombo")->setSelectedIndex(std::size_t(1));
    EXPECT_EQ(curvy::PageBackground::Transparent, model_.background());
}
