// SPDX-License-Identifier: GPL-3.0-only
#include "app/doctor_texts.hpp"

#include "app/catalog_texts.hpp"
#include "base/translation.hpp"

namespace eggbert {

namespace {

// Keep in step with the patterns in src/world/doctor.cpp (the `translation`
// test fails when one is missing).
constexpr const char *texts[] = {
    TRANSLATE_NOOP("eggbert::Doctor",
        "The file has %1 byte(s); at least 4 are needed for the revision field."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Revision field %1.%2 is later than every known revision; its layout is "
        "unverified."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Revision field %1.%2 is not a known revision; this may not be a world file."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "The file ends at offset %1; %2 byte(s) of the revision %3.%4 layout are "
        "missing."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 byte(s) follow the layout; they are kept unchanged."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Revision %1.%2 can be viewed and inspected but not edited in this editor."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Music %1 is outside %2 to %3."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Region %1 is outside %2 to %3; the game would look for a background picture "
        "that it does not offer."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Start %1 at (%2, %3) is outside the 6400 x 6400 pixel world."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Start %1 has direction %2; the games treat anything but 1 as facing right."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "The title fills all 100 bytes without a terminator; the game copies it as a C "
        "string and would read past the field."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "The title fills all 100 bytes without a terminator."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "The title has %1 bytes; a player can type at most 40."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Non-zero bytes follow the title's terminator; they are kept unchanged."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "This file is not revision 1.3, so the games do not read its stored title."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 is not all zero; it is kept unchanged (demo editions use its first value as "
        "a marker)."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 is not all zero; it is kept unchanged."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "dimDecor holds %1; the games only test it for zero, so it behaves like 100."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 %2 cell(s) store %3: values below -1 are not tile numbers."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 %2 cell(s) store %3: the chosen game's picture table has no such entry, so "
        "nothing is drawn."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 %2 cell(s) store %3: the chosen game has a picture but no collision data "
        "for it and treats it as passable."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 foreground cell(s) store 48 to 67; Speedy Blupi 2 shows them as 215 after "
        "loading. The file keeps the stored values."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 %2 cell(s) store 0, which Mobile Eggbert reads as an empty cell: nothing is "
        "drawn or stood on there."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 foreground cell(s) store %2 where the game's editor would currently give a "
        "different border form (%3 at the first of them). This can be intentional."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 (%2, %3) is outside the 6400 x 6400 pixel world."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "start and end differ but a travel duration is 0; the engines skip the movement "
        "when the duration is 0, so the object never arrives."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "type %1 (%2) is created by the game only while playing."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "type %1 is not an object type of the chosen game."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "channel %1 is not one the game's editor writes for %2."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "icon %1 has no entry in the chosen game's tile picture table, so nothing is "
        "drawn."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "All %1 object slots are in use. This is the format's hard limit: nothing can "
        "be added and effects the game creates while playing find no slot."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "Only %1 object slot(s) are free; fewer than %2 may leave no room for effects "
        "created while playing. This is an estimate, not a proven limit."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "%1 free slot(s) hold other non-zero bytes; they are kept unchanged until the "
        "slot is reused."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "The goal in slot %1 at (%2, %3) is in a cell that no chain of cells free of "
        "fully solid tiles connects to a start. Unless the game changes the map while "
        "playing (a block destroyed, a crate pushed), it cannot be collected. Jumps, "
        "falls and lifts are not judged."),
    TRANSLATE_NOOP("eggbert::Doctor",
        "The treasure in slot %1 at (%2, %3) is in a cell that no chain of cells free "
        "of fully solid tiles connects to a start. Unless the game changes the map "
        "while playing (a block destroyed, a crate pushed), it cannot be collected. "
        "Jumps, falls and lifts are not judged."),
};

// Keep in step with the fact patterns in src/world/encyclopedia.cpp.
constexpr const char *factTexts[] = {
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Foreground tile %1"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Foreground tiles %1"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Back layer (bigDecor) tile %1"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Back layer (bigDecor) tiles %1"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "; the game's editor cycles through them in this order"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "; reshaped to fit its neighbours (adaptive family %1)"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "."),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Object type %1 (%2); channel %3, icon %4; placed %5, %6 pixels into its "
        "cell"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "; travels between its start and its end, %1 tick(s) per cell out and %2 "
        "back"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        ", waiting %1 tick(s) at the start and %2 at the end"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "; the stored icon is a tile number of your choice"),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Border family painted from tile %1; its own cells keep their value and "
        "border tiles are written into the empty cells around them."),
    TRANSLATE_NOOP("eggbert::Encyclopedia",
        "Border family painted from tile %1; each cell takes the form that fits its "
        "four neighbours."),
};

const char *const slotPrefix = TRANSLATE_NOOP("eggbert::Doctor", "Slot %1: %2");

std::string translated(std::string_view text) {
    return translate("eggbert::Doctor", text);
}

} // namespace

std::string findingText(const Finding &finding) {
    if (finding.messagePattern.empty()) {
        return finding.message;
    }
    StringList arguments;
    for (const auto &argument : finding.messageArguments) {
        // Numbers and field names have no translation and stay as they are.
        arguments << catalogText(argument);
    }
    const auto sentence = text::filled(translated(finding.messagePattern), arguments);
    if (!finding.slotPrefix || !finding.slot) {
        return sentence;
    }
    return text::filled(translated(slotPrefix), {std::to_string(*finding.slot), sentence});
}

std::string confidenceText(Confidence confidence) {
    switch (confidence) {
    case Confidence::structural:
        return translate("eggbert::Doctor", "structural fact");
    case Confidence::provenLimit:
        return translate("eggbert::Doctor", "read in the game's source");
    case Confidence::verifiedRange:
        return translate("eggbert::Doctor",
                                           "outside the game's verified range");
    case Confidence::reported:
        return translate("eggbert::Doctor", "reported, not re-checked");
    case Confidence::estimate:
        return translate("eggbert::Doctor", "estimate");
    }
    return {};
}

std::span<const char *const> doctorTexts() {
    return texts;
}

std::string encyclopediaFactsText(const EncyclopediaEntry &entry) {
    if (entry.factParts.empty()) {
        return entry.facts;
    }
    std::string sentence;
    for (const auto &part : entry.factParts) {
        sentence += text::filled(translate("eggbert::Encyclopedia", part.pattern),
                                 {part.arguments.begin(), part.arguments.end()});
    }
    return sentence;
}

std::span<const char *const> encyclopediaTexts() {
    return factTexts;
}

} // namespace eggbert
