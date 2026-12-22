// SPDX-License-Identifier: GPL-3.0-only
#include "app/music_player.hpp"

#include <string_view>

#include "app/core_texts.hpp"
#include "app/midi_synth.hpp"
#include "base/settings.hpp"
#include "base/translation.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mmsystem.h>
#endif

namespace eggbert {

namespace {

#ifdef _WIN32
// One command to Windows' media control interface; the answer, when wanted.
bool mediaControl(const std::string &command, std::string *answer = nullptr) {
    wchar_t buffer[128] = {};
    const auto error = mciSendStringW(files::native(command).wstring().c_str(), buffer, 127,
                                      nullptr);
    if (answer != nullptr) {
        *answer = files::fromNative(buffer);
    }
    return error == 0;
}
constexpr char nativeAlias[] = "eggberteditormusic";
#endif

Phrase tr(std::string_view text) {
    return translate("eggbert::MusicPlayer", text);
}

constexpr std::int64_t maximumMusicBytes = 16 * 1024 * 1024;

std::string findSoundFont() {
    for (const char *directory : {"/usr/share/sounds/sf2", "/usr/share/sounds/sf3",
                                  "/usr/share/soundfonts", "/usr/share/sf2"}) {
        const auto fonts = files::list(directory, files::Kind::files, false, {"sf2", "sf3"});
        if (!fonts.empty()) {
            return files::join(directory, fonts.front());
        }
    }
    return {};
}

} // namespace

MusicPlayer::MusicPlayer() : backend_(detectBackend()), clock_(200, true, [this] { look(); }) {}

MusicPlayer::~MusicPlayer() {
#ifdef _WIN32
    if (playing_ && backend_->native) {
        mediaControl(Phrase("close %1").arg(nativeAlias));
    }
#endif
}

void MusicPlayer::look() {
    if (!playing_) {
        clock_.stop();
        return;
    }
#ifdef _WIN32
    if (backend_->native) {
        std::string mode;
        if (!mediaControl(Phrase("status %1 mode").arg(nativeAlias), &mode) ||
            mode != "playing") {
            stop();
        }
        return;
    }
#endif
    if (process_.poll()) {
        return;
    }
    clock_.stop();
    playing_ = false;
    copy_.reset();
    if (!process_.succeeded()) {
        // A player that gives up at once usually lacks its sound set; show
        // what it said.
        const auto output = text::trimmed(process_.output());
        lastError_ = tr("%1 stopped with an error%2")
                         .arg(backend_->name,
                              output.empty() ? "." : ": " + text::right(output, 300));
    }
    stateChanged();
}

std::optional<MusicPlayer::Backend> MusicPlayer::backendFromCommand(const std::string &command) {
    auto parts = splitCommand(command);
    if (parts.empty()) {
        return std::nullopt;
    }
    Backend backend;
    backend.program = parts.front();
    backend.arguments.assign(parts.begin() + 1, parts.end());
    if (!backend.arguments.contains("%f")) {
        backend.arguments << "%f";
    }
    backend.name = files::name(backend.program);
    return backend;
}

std::optional<MusicPlayer::Backend> MusicPlayer::detectBackend() {
    const auto custom = settings::text("music/command");
    if (!text::trimmed(custom).empty()) {
        if (auto backend = backendFromCommand(custom)) {
            return backend;
        }
    }
#ifdef _WIN32
    return Backend{std::string(), {}, "Windows", false, true};
#endif
    if (const auto fluid = files::findProgram("fluidsynth");
        !fluid.empty()) {
        if (const auto font = findSoundFont(); !font.empty()) {
            return Backend{fluid, {"-i", "-n", "-q",
                                   font, "%f"},
                           "FluidSynth"};
        }
    }
    if (const auto timidity = files::findProgram("timidity");
        !timidity.empty()) {
        return Backend{timidity, {"%f"}, "TiMidity++"};
    }
    if (const auto wild = files::findProgram("wildmidi");
        !wild.empty()) {
        return Backend{wild, {"%f"}, "WildMIDI"};
    }
    // No MIDI player: the editor renders the music itself and only needs
    // something that plays a WAV file.
    for (const char *player : {"afplay", "pw-play", "paplay", "aplay"}) {
        if (const auto found = files::findProgram(player);
            !found.empty()) {
            return Backend{found,
                           player == std::string_view("aplay")
                               ? StringList{"-q", "%f"}
                               : StringList{"%f"},
                           tr("the editor's own synthesizer (through %1)")
                               .arg(player),
                           true, false};
        }
    }
    return std::nullopt;
}

void MusicPlayer::setBackend(std::optional<Backend> backend) {
    stop();
    backend_ = std::move(backend);
    stateChanged();
}

std::string MusicPlayer::statusText() const {
    if (!backend_) {
        return tr("No MIDI player and no sound player was found. The editor can turn the "
                  "games' music into sound itself, but it needs a program that plays sound: "
                  "pw-play, paplay or aplay (PipeWire, PulseAudio or ALSA utilities), or a MIDI "
                  "player such as FluidSynth or TiMidity++.");
    }
    if (isPlaying()) {
        return tr("Playing music %1 with %2.").arg(number_).arg(backend_->name);
    }
    if (!lastError_.empty()) {
        return lastError_;
    }
    return tr("Music is played with %1.").arg(backend_->name);
}

bool MusicPlayer::isPlaying() const {
    return playing_;
}

std::optional<int> MusicPlayer::durationSeconds(const std::string &musicFile) {
    const auto bytes = musicFile.empty()
                           ? std::nullopt
                           : files::read(musicFile, static_cast<std::int64_t>(midiLargestFile));
    if (!bytes) {
        return std::nullopt;
    }
    const auto song = parseMidi(bytesOf(*bytes));
    if (!song) {
        return std::nullopt;
    }
    return static_cast<int>(song->duration + 0.5);
}

std::string MusicPlayer::trackLabel(int number, const std::string &musicFile) {
    if (number == 0) {
        return tr("No music");
    }
    if (const auto seconds = durationSeconds(musicFile)) {
        return tr("Music %1 - %2:%3")
            .arg(number)
            .arg(*seconds / 60)
            .arg(text::padded(*seconds % 60, 2, '0'));
    }
    return tr("Music %1").arg(number);
}

void MusicPlayer::stop() {
    if (!playing_) {
        return;
    }
#ifdef _WIN32
    if (backend_->native) {
        mediaControl(Phrase("stop %1").arg(nativeAlias));
        mediaControl(Phrase("close %1").arg(nativeAlias));
    }
#endif
    process_.stop();
    clock_.stop();
    playing_ = false;
    copy_.reset();
    stateChanged();
}

bool MusicPlayer::fail(std::string reason) {
    lastError_ = std::move(reason);
    copy_.reset();
    stateChanged();
    return false;
}

bool MusicPlayer::play(const std::string &musicFile, int musicNumber) {
    stop();
    lastError_.clear();
    if (!backend_) {
        return fail(statusText());
    }
    auto played = musicFile.empty() ? std::nullopt : files::read(musicFile, maximumMusicBytes);
    if (!played) {
        return fail(tr("The music file of music %1 was not found in the game directory.")
                        .arg(musicNumber));
    }
    if (!played->starts_with("MThd")) {
        return fail(tr("The file of music %1 is not a MIDI file.").arg(musicNumber));
    }
    // What is played: the MIDI file itself, or its sound from the editor's
    // own synthesizer.
    if (backend_->rendersSound) {
        const auto song = parseMidi(bytesOf(*played));
        if (!song) {
            return fail(tr("Music %1 cannot be played: %2")
                            .arg(musicNumber)
                            .arg(coreText(song.error())));
        }
        const auto wave = wavFile(renderMidi(*song));
        played->assign(reinterpret_cast<const char *>(wave.data()), wave.size());
    }
    copy_ = std::make_unique<TemporaryFile>(files::temporaryDirectory() + "/eggbert-music-",
                                            backend_->rendersSound ? ".wav" : ".mid", *played);
    if (!copy_->isValid()) {
        return fail(tr("A temporary copy of the music could not be written."));
    }
    number_ = musicNumber;
    if (backend_->native) {
#ifdef _WIN32
        if (mediaControl(Phrase("open \"%1\" type sequencer alias %2")
                             .arg(files::display(copy_->path()), nativeAlias)) &&
            mediaControl(Phrase("play %1").arg(nativeAlias))) {
            playing_ = true;
            clock_.start();
            stateChanged();
            return true;
        }
        mediaControl(Phrase("close %1").arg(nativeAlias));
#endif
        return fail(tr("%1 could not play the music.").arg(backend_->name));
    }
    auto arguments = backend_->arguments;
    for (auto &argument : arguments) {
        argument = text::replaced(argument, "%f", files::display(copy_->path()));
    }
    if (!process_.start(backend_->program, arguments)) {
        return fail(tr("%1 could not be started.").arg(backend_->name));
    }
    playing_ = true;
    clock_.start();
    stateChanged();
    return true;
}

} // namespace eggbert
