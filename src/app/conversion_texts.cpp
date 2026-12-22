// SPDX-License-Identifier: GPL-3.0-only
#include "app/conversion_texts.hpp"

#include "app/core_texts.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"

namespace eggbert {

namespace {

// Keep in step with the sentences in src/world/game_convert.cpp (the
// `translation` test fails when one is missing).
constexpr const char *texts[] = {
    TRANSLATE_NOOP("eggbert::Conversion",
        "The first game has no such tile: it draws nothing there and nothing is "
        "solid."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "The second game shows tile 215 for this number; the first game draws its own "
        "block %1 here."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "The second game has no picture for this block: when it loads the world it "
        "shows tile 215 instead."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "The first game has no such back-layer picture and draws nothing."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "The first game's code never refers to this object type."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "The second game's code never refers to this object type."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "This lift or crate uses a tile picture the first game does not have and "
        "would be invisible."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "This lift or crate uses a picture number the second game has no picture for; "
        "the first game draws its block there."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "This lift or crate uses a block picture the second game does not have (its "
        "loader replaces such tiles only in the tile layer)."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "The first game's editor offers backdrops 0 to 23 only."),
    TRANSLATE_NOOP("eggbert::Conversion",
        "This backdrop number is a different picture in the other game."),
};

Phrase translated(std::string_view text) {
    return translate("eggbert::Conversion", text);
}

std::string itemText(GameItem item) {
    switch (item) {
    case GameItem::foregroundTile:
        return translated(TRANSLATE_NOOP("eggbert::Conversion", "foreground tile"));
    case GameItem::bigDecorTile:
        return translated(TRANSLATE_NOOP("eggbert::Conversion", "bigDecor tile"));
    case GameItem::objectType:
        return translated(TRANSLATE_NOOP("eggbert::Conversion", "object type"));
    case GameItem::objectIcon:
        return translated(TRANSLATE_NOOP("eggbert::Conversion", "object picture"));
    case GameItem::region:
        return translated(TRANSLATE_NOOP("eggbert::Conversion", "region"));
    }
    return {};
}

} // namespace

std::string conversionNoteLine(const GameConversionNote &note) {
    std::string where;
    if (note.firstCell) {
        where = translated(TRANSLATE_NOOP("eggbert::Conversion", ", first at cell %1,%2"))
                    .arg(note.firstCell->x)
                    .arg(note.firstCell->y);
    } else if (note.firstSlot) {
        where = translated(TRANSLATE_NOOP("eggbert::Conversion", ", first in slot %1"))
                    .arg(*note.firstSlot);
    }
    // The sentence: its pattern translated and filled with the value, or the
    // core's English text when it has no pattern.
    std::string sentence = note.text;
    if (!note.textPattern.empty()) {
        sentence = text::filled(translated(note.textPattern), {std::to_string(note.value)});
    }
    return translated(TRANSLATE_NOOP("eggbert::Conversion", "[%1] %2 %3 (%4 place(s)%5): %6"))
        .arg(note.kind == CarryKind::unknownToTarget
                 ? translated(TRANSLATE_NOOP("eggbert::Conversion", "unknown"))
                 : translated(TRANSLATE_NOOP("eggbert::Conversion", "differs")),
             itemText(note.item))
        .arg(note.value)
        .arg(note.count)
        .arg(where, sentence);
}

std::span<const char *const> conversionTexts() {
    return texts;
}

std::string conversionFailureText(const ConversionFailure &failure) {
    if (failure.sentences.empty()) {
        return coreText(failure.detail);
    }
    StringList sentences;
    for (const auto &sentence : failure.sentences) {
        sentences << coreText(sentence);
    }
    return sentences.join(" ");
}

std::string conversionNoteText(const std::string &note) {
    constexpr std::string_view lost = "Lost: ";
    if (note.starts_with(lost)) {
        return translate("eggbert::MainWindow", "Lost: %1")
            .arg(coreText(std::string_view(note).substr(lost.size())));
    }
    return coreText(note);
}

} // namespace eggbert
