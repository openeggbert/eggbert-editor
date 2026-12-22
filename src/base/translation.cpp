// SPDX-License-Identifier: GPL-3.0-only
#include "base/translation.hpp"

#include <algorithm>
#include <cstdlib>

#include "base/resources.hpp"
#include "base/xml.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace eggbert {

namespace {

std::string keyOf(std::string_view context, std::string_view source) {
    std::string key(context);
    key += '\0';
    return key.append(source);
}

Catalog &current() {
    static Catalog catalog;
    return catalog;
}

} // namespace

bool Catalog::load(std::string_view ts) {
    *this = {};
    Catalog read;
    XmlReader xml(ts);
    std::string context;
    bool sawRoot = false;
    for (auto token = xml.next();
         token != XmlReader::Token::finished && token != XmlReader::Token::error;
         token = xml.next()) {
        if (token != XmlReader::Token::start) {
            continue;
        }
        if (xml.name() == "TS") {
            sawRoot = true;
            read.language_ = xml.attribute("language").substr(0, 2);
        } else if (xml.name() == "name") {
            context = xml.elementText();
        } else if (xml.name() == "message") {
            ++read.messageCount_;
            std::string source;
            StringList forms;
            bool finished = false;
            for (token = xml.next();
                 token != XmlReader::Token::end && token != XmlReader::Token::error;
                 token = xml.next()) {
                if (token != XmlReader::Token::start) {
                    continue;
                }
                if (xml.name() == "source") {
                    source = xml.elementText();
                } else if (xml.name() == "translation") {
                    finished = xml.attribute("type") != "unfinished";
                    std::string text;
                    for (token = xml.next();
                         token != XmlReader::Token::end && token != XmlReader::Token::error;
                         token = xml.next()) {
                        if (token == XmlReader::Token::text) {
                            text += xml.text();
                        } else if (xml.name() == "numerusform") {
                            forms << xml.elementText();
                        } else {
                            xml.skipElement();
                        }
                    }
                    if (forms.empty()) {
                        forms << text;
                    }
                } else {
                    xml.skipElement();
                }
            }
            const bool usable =
                finished && !forms.empty() && std::ranges::none_of(forms, [](const auto &form) {
                    return text::trimmed(form).empty();
                });
            if (usable && !source.empty()) {
                read.messages_.insert_or_assign(keyOf(context, source), forms);
            }
        }
    }
    if (xml.failed() || !sawRoot) {
        return false;
    }
    *this = std::move(read);
    return true;
}

bool Catalog::loadLanguage(std::string_view language) {
    const auto file = resource("translations/eggbert-editor_" + std::string(language) + ".ts");
    return !file.empty() && load(file);
}

std::vector<Catalog::Message> Catalog::translatedMessages() const {
    std::vector<Message> result;
    for (const auto &[key, forms] : messages_) {
        const auto end = key.find('\0');
        result.push_back({key.substr(0, end), key.substr(end + 1), forms});
    }
    return result;
}

int Catalog::pluralForm(std::string_view language, int count) {
    if (language == "cs") {
        return count == 1 ? 0 : (count >= 2 && count <= 4 ? 1 : 2);
    }
    return count == 1 ? 0 : 1;
}

std::string Catalog::translate(std::string_view context, std::string_view source,
                               int count) const {
    const auto found = messages_.find(keyOf(context, source));
    if (found == messages_.end()) {
        return {};
    }
    const auto &forms = found->second;
    if (count < 0 || forms.size() == 1) {
        return forms.front();
    }
    const auto index = static_cast<std::size_t>(pluralForm(language_, count));
    return forms[std::min(index, forms.size() - 1)];
}

void installCatalog(Catalog catalog) {
    current() = std::move(catalog);
}

const Catalog &installedCatalog() {
    return current();
}

Phrase translate(std::string_view context, std::string_view source, int count) {
    auto text = current().translate(context, source, count);
    if (text.empty()) {
        text = source;
    }
    return count < 0 ? Phrase(std::move(text))
                     : Phrase(text::replaced(std::move(text), "%n", std::to_string(count)));
}

StringList availableLanguages() {
    return {"cs"};
}

std::string resolveLanguage(std::string_view preference, std::string_view systemLocale) {
    const std::string wanted(preference == "system" || preference.empty()
                                 ? systemLocale.substr(0, 2)
                                 : preference);
    return availableLanguages().contains(wanted) ? wanted : "en";
}

std::string systemLanguage() {
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    std::string result;
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) != 0) {
        for (const auto *at = name; *at != 0; ++at) {
            result += *at == L'-' ? '_' : static_cast<char>(*at);
        }
    }
    return result;
#else
    for (const char *variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const auto *value = std::getenv(variable);
        if (value != nullptr && *value != '\0') {
            return value;
        }
    }
    return "C";
#endif
}

} // namespace eggbert
