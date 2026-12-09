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
}
