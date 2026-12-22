// SPDX-License-Identifier: GPL-3.0-only
#include "app/core_texts.hpp"

#include "base/translation.hpp"

namespace eggbert {

namespace {

// Patterns of sentences composed in src/world. A sentence that is not
// listed is simply shown in English.
constexpr const char *texts[] = {
    TRANSLATE_NOOP("eggbert::Core",
        "world%1.blp is used by more than one entry."),
    TRANSLATE_NOOP("eggbert::Core",
        "u%1-%2.blp is used by more than one entry."),
    TRANSLATE_NOOP("eggbert::Core",
        "world%1.txt is used by more than one entry."),
    TRANSLATE_NOOP("eggbert::Core",
        "World %1 is missing: the game always starts a campaign there."),
    TRANSLATE_NOOP("eggbert::Core",
        "World %1 is outside the campaign numbering; the game reaches it only by its "
        "number."),
    TRANSLATE_NOOP("eggbert::Core",
        "Hub %1 is missing, but missions of its group (%2 to %3) are present."),
    TRANSLATE_NOOP("eggbert::Core",
        "Hub %1 has none of its missions (%2 to %3)."),
    TRANSLATE_NOOP("eggbert::Core",
        "World %1, which the game enters after world %2 is won, is missing."),
    TRANSLATE_NOOP("eggbert::Core",
        "numbering rules of the games (hubs are world %1 and multiples of ten, a "
        "group has missions hub+%2 to hub+%3)"),
    TRANSLATE_NOOP("eggbert::Core",
        "Mission %1 has neither a goal nor a key, so it cannot be won."),
    TRANSLATE_NOOP("eggbert::Core",
        "The sign of mission %1 in hub %2 has no door (tile %3) one or two cells beside "
        "it, so the mission can be entered from the start."),
    TRANSLATE_NOOP("eggbert::Core",
        "No mission of hub %1 ends with a key (an object of type %2), so the hub can never "
        "be completed and no barrier of world %3 opens for it."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 missions of hub %2 end with a key; winning any one of them completes the hub."),
    TRANSLATE_NOOP("eggbert::Core",
        "World %1 has %2 barriers (tile %3) but only %4 hubs are present; the game removes "
        "one barrier for every hub that is won."),
    TRANSLATE_NOOP("eggbert::Core",
        "The stamp is empty or damaged."),
    TRANSLATE_NOOP("eggbert::Core",
        "An object of the stamp would lie outside the world here. Place the stamp "
        "further from the edge."),
    TRANSLATE_NOOP("eggbert::Core",
        "This world has no object records."),
    TRANSLATE_NOOP("eggbert::Core",
        "The stamp has %1 object(s) but only %2 object slot(s) are free."),
    TRANSLATE_NOOP("eggbert::Core",
        "The file lists more objects than the game reads."),
    TRANSLATE_NOOP("eggbert::Core",
        "The tile number at column %1, row %2 is too large for the editor."),
    TRANSLATE_NOOP("eggbert::Core",
        "The type of object line %1 is %2, where the game stops reading objects."),
    TRANSLATE_NOOP("eggbert::Core",
        "The start or its direction is missing."),
    TRANSLATE_NOOP("eggbert::Core",
        "This is not the image of a text world."),
    TRANSLATE_NOOP("eggbert::Core",
        "A Mobile Eggbert world has no title; remove it to save."),
    TRANSLATE_NOOP("eggbert::Core",
        "A reserved part of the header was changed; a Mobile Eggbert world cannot store "
        "it."),
    TRANSLATE_NOOP("eggbert::Core",
        "A Mobile Eggbert world has one start; starts %1 to %2 must equal start %3."),
    TRANSLATE_NOOP("eggbert::Core",
        "The object in slot %1 has values a Mobile Eggbert world cannot store."),
    TRANSLATE_NOOP("eggbert::Core",
        "The game reads at most %1 objects."),
    TRANSLATE_NOOP("eggbert::Core",
        "A value could not be written into the text; nothing was changed."),
    TRANSLATE_NOOP("eggbert::Core",
        "There is no DescFile line."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the field dimDecor is missing or is not two numbers followed by a "
        "space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the field posDecor is missing or is not two numbers followed by a "
        "space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the field blupiPos is missing or is not two numbers followed by a "
        "space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the field music is missing or is not a number followed by a space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the field region is missing or is not a number followed by a space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the field blupiDir is missing or is not a number followed by a "
        "space."),
    TRANSLATE_NOOP("eggbert::Core",
        "There is no Decor block."),
    TRANSLATE_NOOP("eggbert::Core",
        "There is no BigDecor block."),
    TRANSLATE_NOOP("eggbert::Core",
        "The Decor block ends after %1 of %2 lines."),
    TRANSLATE_NOOP("eggbert::Core",
        "The BigDecor block ends after %1 of %2 lines."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the Decor block has only %2 of %3 lines before the next section."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the BigDecor block has only %2 of %3 lines before the next section."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the line has %2 entries; a column has %3 cells."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: entry %2 is not a number."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object field type is missing or is not a number followed by a "
        "space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object field channel is missing or is not a number followed by "
        "a space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object field icon is missing or is not a number followed by a "
        "space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object field posStart is missing or is not two numbers followed "
        "by a space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object field posEnd is missing or is not two numbers followed "
        "by a space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object field posCurrent is missing or is not two numbers "
        "followed by a space."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: the object's type is %2 or not readable; the game stops reading "
        "objects here and ignores the %3 object line(s) after it."),
    TRANSLATE_NOOP("eggbert::Core",
        "There are %1 object lines; the game reads the first %2."),
    TRANSLATE_NOOP("eggbert::Core",
        "Only a complete world of revision %1.%2 to %3.%4 can be converted."),
    TRANSLATE_NOOP("eggbert::Core",
        "Choose a revision other than the world's own."),
    TRANSLATE_NOOP("eggbert::Core",
        "The title is kept in the file, but the games read it only from revision "
        "%1.%2."),
    TRANSLATE_NOOP("eggbert::Core",
        "An empty bigDecor layer was added."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 bigDecor cell(s) are not empty; revision %2.%3 has no bigDecor layer."),
    TRANSLATE_NOOP("eggbert::Core",
        "The empty bigDecor layer was left out."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 free object slots were added."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 object(s) are stored in slots %2 to %3; the target revision stores only "
        "%4 slots."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 free slot(s) beyond the target's %2 hold leftover bytes that would be "
        "dropped."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 empty object slots were left out."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 byte(s) after the layout were carried over."),
    TRANSLATE_NOOP("eggbert::Core",
        "All three files must be complete worlds of a known revision."),
    TRANSLATE_NOOP("eggbert::Core",
        "The three files are not of the same revision. Convert them to one revision "
        "first."),
    TRANSLATE_NOOP("eggbert::Core",
        "The three files differ in length (bytes after the world); they cannot be "
        "merged position by position."),
    TRANSLATE_NOOP("eggbert::Core",
        "Choose the two different games to convert between."),
    TRANSLATE_NOOP("eggbert::Core",
        "%1 stored value(s) in %2 place(s) are unknown to the target game."),
    TRANSLATE_NOOP("eggbert::Core",
        "The values unknown to the target game could not be removed."),
    TRANSLATE_NOOP("eggbert::Core",
        "The file is shorter than a recording's %1-byte header."),
    TRANSLATE_NOOP("eggbert::Core",
        "The header does not carry revision %1.%2."),
    TRANSLATE_NOOP("eggbert::Core",
        "The reserved part of the header is not zero."),
    TRANSLATE_NOOP("eggbert::Core",
        "The events do not fill whole four-byte records."),
    TRANSLATE_NOOP("eggbert::Core",
        "There are more than the %1,%2 events the games record."),
    TRANSLATE_NOOP("eggbert::Core",
        "Event %1 is earlier than the one before it."),
    TRANSLATE_NOOP("eggbert::Core",
        "Event %1 holds keys the games do not have."),
    TRANSLATE_NOOP("eggbert::Core",
        "Line %1: expected a name, one of =, >= or <=, and a number."),
    TRANSLATE_NOOP("eggbert::Core",
        "Decor (%1, %2)"),
    TRANSLATE_NOOP("eggbert::Core",
        "BigDecor (%1, %2)"),
    TRANSLATE_NOOP("eggbert::Core",
        "Remove object %1"),
    TRANSLATE_NOOP("eggbert::Core",
        "Duplicate object %1"),
    TRANSLATE_NOOP("eggbert::Core",
        "Add object"),
    TRANSLATE_NOOP("eggbert::Core",
        "Decor: %1 cell(s)"),
    TRANSLATE_NOOP("eggbert::Core",
        "BigDecor: %1 cell(s)"),
};

bool isDigit(char character) {
    return character >= '0' && character <= '9';
}

} // namespace

std::string corePattern(std::string_view english, StringList *numbers) {
    std::string pattern;
    StringList found;
    for (std::size_t index = 0; index < english.size();) {
        if (!isDigit(english[index])) {
            pattern += english[index++];
            continue;
        }
        auto end = index;
        while (end < english.size() && isDigit(english[end])) {
            ++end;
        }
        std::string number(english.substr(index, end - index));
        const bool minus =
            index > 0 && english[index - 1] == '-' &&
            (index == 1 || english[index - 2] == ' ' || english[index - 2] == '(');
        if (minus) {
            pattern.pop_back();
            number.insert(0, 1, '-');
        }
        found << number;
        pattern += '%' + std::to_string(found.size());
        index = end;
    }
    if (numbers != nullptr) {
        *numbers = found;
    }
    return pattern;
}

std::string coreText(std::string_view english) {
    StringList numbers;
    const auto pattern = corePattern(english, &numbers);
    const auto translated = translate("eggbert::Core", pattern);
    if (numbers.size() > 9 || translated == pattern) {
        return std::string(english); // no translation: exactly the core's sentence
    }
    return text::filled(translated, numbers);
}

std::span<const char *const> coreTexts() {
    return texts;
}

} // namespace eggbert
