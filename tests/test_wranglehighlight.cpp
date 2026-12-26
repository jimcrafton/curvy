#include "curvy/ui/scripting/wranglehighlight.h"
#include "testowner.h"

#include <newui/textstyle.h>

#include <gtest/gtest.h>

namespace {

    // The names of the styles covering the character at `offset` in order ("" when none): a problem comes after the colour.
    std::vector<std::string> stylesAt(const std::vector<newui::text::TextStyleRange>& ranges, std::size_t offset) {
        std::vector<std::string> found;
        for (const auto& range : ranges) {
            if (offset >= range.start && offset < range.start + range.length) {
                found.push_back(range.style);
            }
        }
        return found;
    }

    std::vector<std::string> stylesOf(const std::u16string& text, const std::u16string& word, std::size_t occurrence = 0) {
        std::size_t at = 0;
        for (std::size_t i = 0; i <= occurrence; ++i) {
            at = text.find(word, i == 0 ? 0 : at + 1);
            if (at == std::u16string::npos) {
                return {"<not found>"};
            }
        }
        return stylesAt(curvy::wrangleStyleRanges(text), at);
    }

    std::string styleOf(const std::u16string& text, const std::u16string& word, std::size_t occurrence = 0) {
        const std::vector<std::string> styles = stylesOf(text, word, occurrence);
        return styles.empty() ? std::string() : styles.front();
    }

    bool hasProblem(const std::u16string& text, const std::u16string& word) {
        const std::vector<std::string> styles = stylesOf(text, word);
        return std::find(styles.begin(), styles.end(), "problem") != styles.end();
    }

}

TEST(WrangleHighlight, aCommentOnItsOwnLineAndAfterAStatement) {
    const std::u16string text = u"# double it\nx = x * 2.5 + a; # tail\ny = x >= 1e3 ? 1 : 0;\n";
    EXPECT_EQ(styleOf(text, u"# double it"), "comment");
    EXPECT_EQ(styleOf(text, u"double"), "comment");   // words in a comment are not names
    EXPECT_EQ(styleOf(text, u"# tail"), "comment");
    EXPECT_EQ(styleOf(text, u"1e3"), "number");
}

TEST(WrangleHighlight, aCommentRunsToTheEndOfTheLineOnly) {
    const std::u16string text = u"x = 1; # note\ny = 2;";
    EXPECT_EQ(styleOf(text, u"# note"), "comment");
    EXPECT_EQ(styleOf(text, u"y"), "identifier");
    EXPECT_EQ(styleOf(text, u"2"), "number");
}

TEST(WrangleHighlight, tokensOfAnAssignment) {
    const std::u16string text = u"x = x * 2.5 + a;";
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
    EXPECT_EQ(styleOf(text, u"="), "operator");
    EXPECT_EQ(styleOf(text, u"*"), "operator");
    EXPECT_EQ(styleOf(text, u"2.5"), "number");
    EXPECT_EQ(styleOf(text, u"a"), "constant");
    EXPECT_EQ(styleOf(text, u";"), "punctuation");
}

TEST(WrangleHighlight, doubledOperatorsAreOneToken) {
    const std::u16string text = u"k = x >= 1 && x != 3 || !x;";
    const auto ranges = curvy::wrangleStyleRanges(text);
    const auto covering = [&](std::size_t at) {
        for (const auto& range : ranges) {
            if (at >= range.start && at < range.start + range.length) {
                return range;
            }
        }
        return newui::text::TextStyleRange{};
    };
    EXPECT_EQ(covering(text.find(u">=")).length, 2u);
    EXPECT_EQ(covering(text.find(u"&&")).length, 2u);
    EXPECT_EQ(covering(text.find(u"!=")).length, 2u);
    EXPECT_EQ(covering(text.find(u"||")).length, 2u);
    EXPECT_EQ(styleOf(text, u"!x"), "operator");
}

TEST(WrangleHighlight, functionsAreColouredWhenCalled) {
    const std::u16string text = u"y = lerp(a, b, clamp(x, 0, 1)); sin = 2;";
    EXPECT_EQ(styleOf(text, u"lerp"), "definition");
    EXPECT_EQ(styleOf(text, u"clamp"), "definition");
    EXPECT_EQ(styleOf(text, u"sin"), "identifier");   // not a call: an attribute that shares the name
    EXPECT_FALSE(hasProblem(text, u"lerp"));
}

TEST(WrangleHighlight, aCallOfAnUnknownFunctionIsMarked) {
    EXPECT_TRUE(hasProblem(u"y = foo(1);", u"foo"));
    EXPECT_EQ(styleOf(u"y = foo(1);", u"foo"), "definition");
}

TEST(WrangleHighlight, aRampDeclarationAndItsCallAreNotMarked) {
    const std::u16string text = u"| gain = 1, profile = ramp(\"0 0, 1 1\") |\nw = profile(x) * gain; v = gain(1);";
    EXPECT_FALSE(hasProblem(text, u"ramp"));
    EXPECT_EQ(styleOf(text, u"ramp"), "definition");
    EXPECT_FALSE(hasProblem(text, u"profile(x)"));
    EXPECT_TRUE(hasProblem(text, u"gain(1)")) << "a number is not callable";
}

TEST(WrangleHighlight, dottedNamesAreOneNameAndParametersAreConstants) {
    const std::u16string text = u"N.x = Cd.y + group.top + sampleIndex + b;";
    const auto ranges = curvy::wrangleStyleRanges(text);
    const std::size_t at = text.find(u"N.x");
    EXPECT_EQ(styleOf(text, u"N.x"), "identifier");
    EXPECT_EQ(stylesAt(ranges, at + 2), stylesAt(ranges, at));   // the x of N.x is part of the same name
    EXPECT_EQ(styleOf(text, u"Cd.y"), "identifier");
    EXPECT_EQ(styleOf(text, u"sampleIndex"), "constant");
    EXPECT_EQ(styleOf(text, u"b"), "constant");
}

TEST(WrangleHighlight, declarationsBetweenBarsAreColouredAsParameters) {
    const std::u16string text = u"| gain = 1.5(0, 10), count(1,), plain |\nx = x * gain + count;\ny = a || b;\n";
    EXPECT_EQ(styleOf(text, u"|"), "keyword");        // the opening bar
    EXPECT_EQ(styleOf(text, u"|", 1), "keyword");     // the closing bar
    EXPECT_EQ(styleOf(text, u"||"), "operator");      // an or is still an or
    EXPECT_EQ(styleOf(text, u"gain"), "constant");    // the declared name
    EXPECT_EQ(styleOf(text, u"gain", 1), "constant"); // and its later uses
    EXPECT_EQ(styleOf(text, u"count"), "constant");   // not mistaken for a call of a function named count
    EXPECT_FALSE(hasProblem(text, u"count"));
    EXPECT_EQ(styleOf(text, u"plain"), "constant");
    EXPECT_EQ(styleOf(text, u"1.5"), "number");
    EXPECT_EQ(styleOf(text, u"10"), "number");
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
}

TEST(WrangleHighlight, aCommentMayComeInsideTheBars) {
    const std::u16string text = u"# first\n| # tweak\n  speed = 3 |\nx = speed;";
    EXPECT_EQ(styleOf(text, u"|"), "keyword");
    EXPECT_EQ(styleOf(text, u"speed"), "constant");
    EXPECT_EQ(styleOf(text, u"speed", 1), "constant");
}

TEST(WrangleHighlight, aBarAfterTheFirstAssignmentIsNotADeclaration) {
    const std::u16string text = u"x = 1;\n| g |\n";
    EXPECT_TRUE(hasProblem(text, u"|"));
    EXPECT_EQ(styleOf(text, u"g"), "identifier");
}

TEST(WrangleHighlight, paramIsAnOrdinaryName) {
    EXPECT_EQ(styleOf(u"param = 3;", u"param"), "identifier");
}

TEST(WrangleHighlight, stringLiteralsAreColouredAndKeepTheirHash) {
    const std::u16string text = u"t = label == \"a # b\"; # real comment";
    EXPECT_EQ(styleOf(text, u"\"a # b\""), "string");
    EXPECT_EQ(styleOf(text, u"# b"), "string");
    EXPECT_EQ(styleOf(text, u"# real comment"), "comment");
    EXPECT_FALSE(hasProblem(text, u"\"a # b\""));
}

TEST(WrangleHighlight, anUnterminatedStringIsMarkedAndEndsAtTheLine) {
    const std::u16string text = u"t = label == \"oops;\nx = 1;";
    EXPECT_TRUE(hasProblem(text, u"\"oops;"));
    EXPECT_EQ(styleOf(text, u"x"), "identifier");
    EXPECT_EQ(styleOf(text, u"1"), "number");
}

TEST(WrangleHighlight, whatTheParserRejectsIsMarked) {
    EXPECT_TRUE(hasProblem(u"x = 1.5f;", u"f"));     // a suffix
    EXPECT_EQ(styleOf(u"x = 1.5f;", u"1.5"), "number");
    EXPECT_TRUE(hasProblem(u"x = 5 % 2;", u"%"));
    EXPECT_TRUE(hasProblem(u"x = a & b;", u"&"));
    EXPECT_TRUE(hasProblem(u"x = a | b;", u"|"));
    EXPECT_TRUE(hasProblem(u"x = [1];", u"["));
    EXPECT_TRUE(hasProblem(u"x = 1 + .;", u"."));   // a lone dot is not a number
    EXPECT_FALSE(hasProblem(u"x = 1 + .5;", u".5"));
}

TEST(WrangleHighlight, numbersInTheirForms) {
    for (const char16_t* number : {u"3", u"0.5", u".5", u"5.", u"1e3", u"2.5e-1", u"1E+2"}) {
        const std::u16string text = std::u16string(u"x = ") + number + u";";
        EXPECT_EQ(styleOf(text, number), "number") << std::u16string(number).size();
        EXPECT_FALSE(hasProblem(text, number));
    }
}

TEST(WrangleHighlight, emptyTextHasNothing) {
    EXPECT_TRUE(curvy::wrangleStyleRanges(u"").empty());
}

TEST(WrangleHighlight, theLanguageUsesTheSharedStyleNamesAndKeepsIndentation) {
    const auto language = curvy::WrangleLanguage::instance();
    TestOwner owner;
    newui::TextStyleSheet* sheet = language->styleSheet(false, {});
    ASSERT_TRUE(sheet != nullptr);
    owner.component().addComponent(sheet);
    EXPECT_TRUE(sheet->style("keyword") != nullptr);
    EXPECT_TRUE(sheet->style("problem") != nullptr);
    EXPECT_EQ(language->newLineIndent(u"    x = 1;", 4), u"    ");
    EXPECT_TRUE(language->folds(u"x = 1;\ny = 2;").empty());
    EXPECT_FALSE(language->styleRanges(u"x = 1;").empty());
}
