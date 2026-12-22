// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "base/text.hpp"

// Marks a text for the translation catalogue without translating it here.
#define TRANSLATE_NOOP(context, text) text

namespace eggbert {

// The texts of one language, read from a `.ts` file (the XML of the Linguist
// tools). Messages without a finished translation stay English.
class Catalog {
public:
    // Replaces the texts; false (and an empty catalogue) when `ts` is not a
    // well-formed `.ts` file.
    bool load(std::string_view ts);
    // Loads the catalogue of a language ("cs") that is part of the program;
    // false when there is none.
    bool loadLanguage(std::string_view language);

    // Empty when there is no translation. A count selects the plural form.
    [[nodiscard]] std::string translate(std::string_view context, std::string_view source,
                                        int count = -1) const;
    [[nodiscard]] bool empty() const { return messages_.empty(); }

    // Messages in the catalogue, and how many have a translation.
    [[nodiscard]] int messageCount() const { return messageCount_; }
    [[nodiscard]] int translatedCount() const { return static_cast<int>(messages_.size()); }
    [[nodiscard]] const std::string &language() const { return language_; }

    struct Message {
        std::string context;
        std::string source;
        StringList forms;
    };
    // Every message that has a translation, for checks.
    [[nodiscard]] std::vector<Message> translatedMessages() const;

    // Index of the plural form for a count in a language ("cs": one, two to
    // four, others; anything else: one, others).
    [[nodiscard]] static int pluralForm(std::string_view language, int count);

private:
    // Key: context, a zero byte, source text. Value: the plural forms (one
    // entry for an ordinary message).
    std::map<std::string, StringList, std::less<>> messages_;
    int messageCount_ = 0;
    std::string language_;
};

// The catalogue of the running program. An empty one means English.
void installCatalog(Catalog catalog);
[[nodiscard]] const Catalog &installedCatalog();

// The text in the interface's language. With a count, "%n" stands for it and
// the form of the text follows it.
[[nodiscard]] Phrase translate(std::string_view context, std::string_view source, int count = -1);

// Languages the program has catalogues for, besides English.
[[nodiscard]] StringList availableLanguages();
// The language to use for a preference ("system", "en", or a language
// code): "en" when none applies.
[[nodiscard]] std::string resolveLanguage(std::string_view preference,
                                          std::string_view systemLocale);
// The language the user chose in the system, such as "cs_CZ".
[[nodiscard]] std::string systemLanguage();

} // namespace eggbert
