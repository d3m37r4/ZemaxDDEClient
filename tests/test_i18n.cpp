#include <gtest/gtest.h>

#include "i18n/translator.h"

using i18n::Translator;
using i18n::formatFields;

// --- formatFields -----------------------------------------------------------

TEST(FormatFields, EmptyStringHasNoFields) {
    const auto fields = formatFields("");
    ASSERT_TRUE(fields.has_value());
    EXPECT_TRUE(fields->empty());
}

TEST(FormatFields, PlainTextHasNoFields) {
    const auto fields = formatFields("Preferences");
    ASSERT_TRUE(fields.has_value());
    EXPECT_TRUE(fields->empty());
}

TEST(FormatFields, ExtractsBodiesInOrder) {
    const auto fields = formatFields("Released: {} of {} files");
    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 2u);
    EXPECT_EQ((*fields)[0], "");
    EXPECT_EQ((*fields)[1], "");
}

TEST(FormatFields, ExtractsFormatSpecs) {
    // Field content per std::format grammar: [arg-id] ':' format-spec.
    const auto fields = formatFields("{:.2f} mm");
    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 1u);
    EXPECT_EQ((*fields)[0], ":.2f");
}

TEST(FormatFields, EscapedBracesAreNotFields) {
    const auto fields = formatFields("use {{ }} for literals");
    ASSERT_TRUE(fields.has_value());
    EXPECT_TRUE(fields->empty());
}

TEST(FormatFields, UnbalancedBraceIsRejected) {
    EXPECT_FALSE(formatFields("broken { key").has_value());
    EXPECT_FALSE(formatFields("stray } key").has_value());
}

// --- parse + lookup ---------------------------------------------------------

TEST(Translator, HitReturnsTranslation) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Preferences": "Настройки"})"));
    EXPECT_STREQ(t.tr("Preferences"), "Настройки");
}

TEST(Translator, MissReturnsKey) {
    Translator t;
    ASSERT_TRUE(t.loadUser("{}"));
    EXPECT_STREQ(t.tr("Missing"), "Missing");
}

TEST(Translator, BrokenJsonKeepsPreviousCatalog) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Preferences": "Настройки"})"));
    EXPECT_FALSE(t.loadUser("{ not json"));
    EXPECT_STREQ(t.tr("Preferences"), "Настройки");   // fallback, not crash
}

TEST(Translator, NonObjectJsonIsRejected) {
    Translator t;
    EXPECT_FALSE(t.loadUser(R"(["a", "b"])"));
    EXPECT_FALSE(t.loadUser(R"("just a string")"));
    EXPECT_FALSE(t.loadUser(""));
}

TEST(Translator, BuiltinCoversKeysUserMisses) {
    Translator t;
    ASSERT_TRUE(t.loadBuiltin(R"({"Preferences": "Preferences", "About": "About"})"));
    ASSERT_TRUE(t.loadUser(R"({"About": "О приложении"})"));
    EXPECT_STREQ(t.tr("Preferences"), "Preferences");   // builtin layer
    EXPECT_STREQ(t.tr("About"), "О приложении");        // user layer wins
}

TEST(Translator, UserFileNeverWritesBack) {
    // loadUser only reads: nothing in the API returns the catalog for saving,
    // and a reload replaces it wholesale - a user edit survives app restarts
    // because extraction never overwrites (locale_pack, T2).
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"A": "edited by user"})"));
    ASSERT_TRUE(t.loadUser(R"({"A": "second load"})"));
    EXPECT_STREQ(t.tr("A"), "second load");
}

// --- format validation ------------------------------------------------------

TEST(Translator, TranslationWithMatchingFieldsIsKept) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Released: {} files": "Выпущено: {} файлов"})"));
    EXPECT_STREQ(t.tr("Released: {} files"), "Выпущено: {} файлов");
}

TEST(Translator, TranslationLosingAFieldIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Released: {} files": "Выпущено файлов"})"));
    EXPECT_STREQ(t.tr("Released: {} files"), "Released: {} files");   // falls back
}

TEST(Translator, TranslationAddingAFieldIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Done": "Готово: {}"})"));
    EXPECT_STREQ(t.tr("Done"), "Done");
}

TEST(Translator, TranslationWithDifferentSpecIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Size: {}": "Размер: {:.2f}"})"));
    EXPECT_STREQ(t.tr("Size: {}"), "Size: {}");
}

TEST(Translator, TranslationWithUnbalancedBraceIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Done": "Готово {"})"));
    EXPECT_STREQ(t.tr("Done"), "Done");
}

TEST(Translator, NonStringValueIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Count": 42, "Ok": "Хорошо"})"));
    EXPECT_STREQ(t.tr("Count"), "Count");
    EXPECT_STREQ(t.tr("Ok"), "Хорошо");
}

// --- global instance --------------------------------------------------------

TEST(TranslatorGlobal, TrShorthandUsesProcessInstance) {
    // The UI calls i18n::tr(); the instance must be a single shared object.
    EXPECT_EQ(&i18n::translator(), &i18n::translator());
    EXPECT_STREQ(i18n::tr("no-such-key-anywhere"), "no-such-key-anywhere");
}
