// SPDX-License-Identifier: GPL-3.0-only
#include "music_player.hpp"


#include "app/core_texts.hpp"
#include "app/midi_synth.hpp"

#include <string_view>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mmsystem.h>
#endif

namespace eggbert {

namespace {

#ifdef Q_OS_WIN
// One command to Windows' media control interface; the answer, when wanted.
bool mediaControl(const std::string &command, std::string *answer = nullptr) {
    wchar_t buffer[128] = {};
    const auto error = mciSendStringW(reinterpret_cast<const wchar_t *>(command.utf16()), buffer,
                                      127, nullptr);
    if (answer != nullptr) {
        *answer = QString::fromWCharArray(buffer);
    }
    return error == 0;
}
constexpr char nativeAlias[] = "eggberteditormusic";
#endif

constexpr std::int64_t maximumMusicBytes = 16 * 1024 * 1024;

std::string findSoundFont() {
    for (const char *directory : {"/usr/share/sounds/sf2", "/usr/share/sounds/sf3",
                                  "/usr/share/soundfonts", "/usr/share/sf2"}) {
        const QDir dir(directory);
        const auto fonts = dir.entryList({"*.sf2", "*.sf3"},
                                         QDir::Files, QDir::Name);
        if (!fonts.empty()) {
            return dir.filePath(fonts.first());
        }
    }
    return {};
}

} // namespace

MusicPlayer::MusicPlayer(QObject *parent) : QObject(parent), backend_(detectBackend()) {
    process_.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process_, &QProcess::stateChanged, this, [this] { stateChanged(); });
    nativeTimer_ = new QTimer(this);
    nativeTimer_->setInterval(500);
    connect(nativeTimer_, &QTimer::timeout, this, [this] {
#ifdef Q_OS_WIN
        std::string mode;
        if (nativePlaying_ &&
            (!mediaControl(Phrase("status %1 mode").arg(nativeAlias),
                           &mode) ||
             mode != "playing")) {
            stopNative();
            stateChanged();
        }
#endif
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && backend_) {
            lastError_ = tr("%1 could not be started.").arg(backend_->name);
        }
        stateChanged();
    });
    connect(&process_, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus status) {
                // A player that gives up at once usually lacks its sound
                // set; show what it said.
                if (!stopping_ && (status != QProcess::NormalExit || exitCode != 0) && backend_) {
                    const auto output = text::trimmed(QString::fromLocal8Bit(process_.readAll()));
                    lastError_ = tr("%1 stopped with an error%2")
                                     .arg(backend_->name,
                                          output.empty()
                                              ? "."
                                              : std::string(": ") + text::right(output, 300));
                }
                stopping_ = false;
                stateChanged();
            });
}

MusicPlayer::~MusicPlayer() {
    disconnect(&process_, nullptr, this, nullptr);
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(1000);
    }
}

std::optional<MusicPlayer::Backend> MusicPlayer::backendFromCommand(const std::string &command) {
    auto parts = QProcess::splitCommand(text::trimmed(command));
    if (parts.empty()) {
        return std::nullopt;
    }
    Backend backend;
    backend.program = parts.takeFirst();
    backend.arguments = parts;
    if (!backend.arguments.contains("%f")) {
        backend.arguments << "%f";
    }
    backend.name = files::name(backend.program);
    return backend;
}

std::optional<MusicPlayer::Backend> MusicPlayer::detectBackend() {
    const auto custom = QSettings().value("music/command").toString();
    if (!text::trimmed(custom).empty()) {
        if (auto backend = backendFromCommand(custom)) {
            return backend;
        }
    }
#ifdef Q_OS_WIN
    return Backend{std::string(), {}, "Windows", false, true};
#endif
    if (const auto fluid = QStandardPaths::findExecutable("fluidsynth");
        !fluid.empty()) {
        if (const auto font = findSoundFont(); !font.empty()) {
            return Backend{fluid, {"-i", "-n", "-q",
                                   font, "%f"},
                           "FluidSynth"};
        }
    }
    if (const auto timidity = QStandardPaths::findExecutable("timidity");
        !timidity.empty()) {
        return Backend{timidity, {"%f"}, "TiMidity++"};
    }
    if (const auto wild = QStandardPaths::findExecutable("wildmidi");
        !wild.empty()) {
        return Backend{wild, {"%f"}, "WildMIDI"};
    }
    // No MIDI player: the editor renders the music itself and only needs
    // something that plays a WAV file.
    for (const char *player : {"afplay", "pw-play", "paplay", "aplay"}) {
        if (const auto found = QStandardPaths::findExecutable(player);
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
    return nativePlaying_ || process_.state() != QProcess::NotRunning;
}

void MusicPlayer::stopNative() {
#ifdef Q_OS_WIN
    mediaControl(Phrase("stop %1").arg(nativeAlias));
    mediaControl(Phrase("close %1").arg(nativeAlias));
#endif
    nativeTimer_->stop();
    nativePlaying_ = false;
    copy_.reset();
}

std::optional<int> MusicPlayer::durationSeconds(const std::string &musicFile) {
    QFile file(musicFile);
    if (musicFile.empty() || !file.open(QIODevice::ReadOnly) ||
        file.size() > static_cast<std::int64_t>(midiLargestFile)) {
        return std::nullopt;
    }
    const auto bytes = file.readAll();
    const auto song = parseMidi({reinterpret_cast<const std::byte *>(bytes),
                                 static_cast<std::size_t>(bytes.size())});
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
            .arg(*seconds % 60, 2, 10, '0');
    }
    return tr("Music %1").arg(number);
}

void MusicPlayer::stop() {
    if (nativePlaying_) {
        stopNative();
        stateChanged();
        return;
    }
    if (process_.state() == QProcess::NotRunning) {
        return;
    }
    stopping_ = true;
    process_.terminate();
    if (!process_.waitForFinished(500)) {
        process_.kill();
        process_.waitForFinished(1000);
    }
    stopping_ = false;
    copy_.reset();
    stateChanged();
}

bool MusicPlayer::play(const std::string &musicFile, int musicNumber) {
    stop();
    lastError_.clear();
    if (!backend_) {
        lastError_ = statusText();
        stateChanged();
        return false;
    }
    QFile source(musicFile);
    if (musicFile.empty() || !source.open(QIODevice::ReadOnly) ||
        source.size() > maximumMusicBytes) {
        lastError_ = tr("The music file of music %1 was not found in the game directory.")
                         .arg(musicNumber);
        stateChanged();
        return false;
    }
    const auto bytes = source.readAll();
    if (!bytes.starts_with("MThd")) {
        lastError_ = tr("The file of music %1 is not a MIDI file.").arg(musicNumber);
        stateChanged();
        return false;
    }
    // What is played: the MIDI file itself, or its sound from the editor's
    // own synthesizer.
    auto played = bytes;
    if (backend_->rendersSound) {
        const auto song = parseMidi({reinterpret_cast<const std::byte *>(bytes),
                                     static_cast<std::size_t>(bytes.size())});
        if (!song) {
            lastError_ = tr("Music %1 cannot be played: %2")
                             .arg(musicNumber)
                             .arg(coreText(song.error()));
            stateChanged();
            return false;
        }
        const auto wave = wavFile(renderMidi(*song));
        played = std::string(reinterpret_cast<const char *>(wave.data()),
                            static_cast<std::size_t>(wave.size()));
    }
    copy_ = std::make_unique<QTemporaryFile>(
        QDir::tempPath() + (backend_->rendersSound ? "/eggbert-music-XXXXXX.wav"
                                                   : "/eggbert-music-XXXXXX.mid"));
    if (!copy_->open() || copy_->write(played) != played.size()) {
        lastError_ = tr("A temporary copy of the music could not be written.");
        copy_.reset();
        stateChanged();
        return false;
    }
    copy_->close();
    number_ = musicNumber;
    if (backend_->native) {
#ifdef Q_OS_WIN
        const auto alias = nativeAlias;
        if (mediaControl(Phrase("open \"%1\" type sequencer alias %2")
                             .arg(files::display(copy_->fileName()), alias)) &&
            mediaControl(Phrase("play %1").arg(alias))) {
            nativePlaying_ = true;
            nativeTimer_->start();
            stateChanged();
            return true;
        }
        mediaControl(Phrase("close %1").arg(alias));
#endif
        lastError_ = tr("%1 could not play the music.").arg(backend_->name);
        copy_.reset();
        stateChanged();
        return false;
    }
    auto arguments = backend_->arguments;
    arguments.replaceInStrings("%f", copy_->fileName());
    number_ = musicNumber;
    process_.start(backend_->program, arguments, QIODevice::ReadOnly);
    if (!process_.waitForStarted(2000)) {
        lastError_ = tr("%1 could not be started.").arg(backend_->name);
        copy_.reset();
        stateChanged();
        return false;
    }
    stateChanged();
    return true;
}

} // namespace eggbert
