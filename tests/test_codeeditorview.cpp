#include "testsupport.h"

#include "curvy/ui/scripting/codeeditorview.h"

#include <newui/controllers.h>
#include <newui/keyboard_constants.h>

namespace {

    // Answers the editor's syntax question with a fixed problem, through connect, so the answer ends with it.
    class SyntaxAnswer : public newui::Controller {
    public:
        explicit SyntaxAnswer(curvy::CodeEditorView& editor) {
            connect(editor.onCheckSyntax, [this](curvy::CodeEditorView&, const std::string&, std::optional<curvy::SyntaxProblem>& problem) {
                ++asked;
                curvy::SyntaxProblem found;
                found.line = 3;
                found.column = 5;
                found.endLine = 3;
                found.endColumn = 5;
                found.message = "invalid syntax";
                problem = found;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }

        int asked = 0;
    };

    class CodeEditorViewTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            editor_ = new curvy::CodeEditorView(nullptr, "testEditor");
            frame_.rootView().addChild(editor_);
        }

        curvy::CodeEditorView* editor_ = nullptr;
    };

}

TEST_F(CodeEditorViewTest, withNobodyToAskThereIsNoProblem) {
    editor_->setText("x = (");
    editor_->checkSyntax();
    EXPECT_FALSE(editor_->syntaxProblem().has_value());
    EXPECT_TRUE(editor_->problemText().empty());
}

TEST_F(CodeEditorViewTest, theAnswerOfTheListenerIsTheProblemShown) {
    editor_->setText("x = (");
    auto* answer = frame_.rootView().createOwned<SyntaxAnswer>(*editor_);
    int problemChanges = 0;
    editor_->onProblemChanged += [&problemChanges](curvy::CodeEditorView&) {
        ++problemChanges;
        return newui::SyncReturn(newui::SyncReturn::Ignored);
    };
    editor_->checkSyntax();
    EXPECT_EQ(answer->asked, 1);
    ASSERT_TRUE(editor_->syntaxProblem().has_value());
    EXPECT_EQ(editor_->problemText(), "Line 3, col 5: invalid syntax");
    EXPECT_EQ(problemChanges, 1);
}

TEST_F(CodeEditorViewTest, aFreedListenerIsNoLongerAsked) {
    auto* answer = frame_.rootView().createOwned<SyntaxAnswer>(*editor_);
    editor_->checkSyntax();
    ASSERT_TRUE(editor_->syntaxProblem().has_value());

    answer->free();
    editor_->checkSyntax();
    EXPECT_FALSE(editor_->syntaxProblem().has_value()) << "the editor must not call into a listener that has gone";
}

TEST_F(CodeEditorViewTest, anEditFiresHistoryChangedAndTheExecuteKeyFiresExecute) {
    int history = 0;
    int executed = 0;
    editor_->onHistoryChanged += [&history](curvy::CodeEditorView&) {
        ++history;
        return newui::SyncReturn(newui::SyncReturn::Ignored);
    };
    editor_->onExecuteKey += [&executed](curvy::CodeEditorView&) {
        ++executed;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    };
    editor_->textControl()->model().insert(0, L"a");
    EXPECT_GE(history, 1);
    EXPECT_FALSE(editor_->isClean());

    EXPECT_EQ(editor_->textControl()->controller().handleKeyDown(0, 0, 1, newui::vkF5), newui::SyncReturn::Handled);
    EXPECT_EQ(executed, 1);
    EXPECT_EQ(editor_->textControl()->controller().handleKeyDown(newui::kmCtrl, 0, 1, newui::vkReturn), newui::SyncReturn::Handled);
    EXPECT_EQ(executed, 2);
}

TEST_F(CodeEditorViewTest, theExecuteKeyIsTakenWithNobodyListening) {
    editor_->setText("x");
    EXPECT_EQ(editor_->textControl()->controller().handleKeyDown(0, 0, 1, newui::vkF5), newui::SyncReturn::Handled);
    EXPECT_EQ(editor_->text(), "x");
}

TEST_F(CodeEditorViewTest, ctrlFOpensTheFindBarAndCtrlHAddsTheReplaceRow) {
    auto* replace = frame_.rootView().findView<newui::TextField>("testEditorReplace");
    ASSERT_NE(replace, nullptr);
    newui::TextController& keys = editor_->textControl()->controller();

    EXPECT_EQ(keys.handleKeyDown(newui::kmCtrl, 0, 1, newui::vkLetterF), newui::SyncReturn::Handled);
    EXPECT_TRUE(editor_->findVisible());
    EXPECT_FALSE(replace->isVisible());

    EXPECT_EQ(keys.handleKeyDown(newui::kmCtrl, 0, 1, newui::vkLetterH), newui::SyncReturn::Handled);
    EXPECT_TRUE(editor_->findVisible());
    EXPECT_TRUE(replace->isVisible());
}

TEST_F(CodeEditorViewTest, f3StepsForwardAndShiftF3Back) {
    editor_->setText("ab ab ab");
    editor_->showFind();
    editor_->setFindText("ab");
    newui::TextController& keys = editor_->textControl()->controller();
    const auto selectedStart = [this]() { return editor_->textControl()->selection().ranges()[0].start(); };

    ASSERT_TRUE(editor_->hasSelection());
    const std::size_t first = selectedStart();
    EXPECT_EQ(keys.handleKeyDown(0, 0, 1, newui::vkF3), newui::SyncReturn::Handled);
    EXPECT_EQ(selectedStart(), first + 3);
    EXPECT_EQ(keys.handleKeyDown(newui::kmShift, 0, 1, newui::vkF3), newui::SyncReturn::Handled);
    EXPECT_EQ(selectedStart(), first);
}

TEST_F(CodeEditorViewTest, escClosesAnOpenFindBarAndOtherwiseGoesOnToTheText) {
    newui::TextController& keys = editor_->textControl()->controller();
    editor_->showFind();
    EXPECT_EQ(keys.handleKeyDown(0, 0, 1, newui::vkEscape), newui::SyncReturn::Handled);
    EXPECT_FALSE(editor_->findVisible());

    const newui::SyncReturn base = keys.handleKeyDown(0, 0, 1, newui::vkEscape);
    EXPECT_FALSE(editor_->findVisible());
    EXPECT_FALSE(base.handled()) << "with no find bar open Esc is left to the text control, which does not take it";
}

TEST_F(CodeEditorViewTest, theFindFieldsStepWithF3AndCloseWithEsc) {
    editor_->setText("ab ab ab");
    editor_->showReplace();
    editor_->setFindText("ab");
    const auto selectedStart = [this]() { return editor_->textControl()->selection().ranges()[0].start(); };
    for (const char* name : {"testEditorFind", "testEditorReplace"}) {
        auto* field = frame_.rootView().findView<newui::TextField>(name);
        ASSERT_NE(field, nullptr) << name;
        editor_->showReplace();
        const std::size_t before = selectedStart();
        EXPECT_EQ(field->controller().handleKeyDown(0, 0, 1, newui::vkF3), newui::SyncReturn::Handled) << name;
        EXPECT_EQ(selectedStart(), (before + 3) % 9) << name;
        EXPECT_EQ(field->controller().handleKeyDown(newui::kmShift, 0, 1, newui::vkF3), newui::SyncReturn::Handled) << name;
        EXPECT_EQ(selectedStart(), before) << name;
        EXPECT_EQ(field->controller().handleKeyDown(0, 0, 1, newui::vkEscape), newui::SyncReturn::Handled) << name;
        EXPECT_FALSE(editor_->findVisible()) << name;
    }
}
