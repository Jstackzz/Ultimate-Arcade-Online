#pragma once
// The chime that says a match was found (Project 3DO's match-found.wav, our own, made by its tools/py/make_chime.py):
// played once for each match that wants an answer, by the launcher alone (the game's window shows the card but never
// plays it), through SDL, which the app has: no Qt Multimedia, so no more DLLs in the zip. It keeps one audio stream
// open between plays. Its level is its own: the games' volume does not move it. Never in a test (--shot, the test
// modes, MKA_NO_SOUND): a muted run only logs that it would have played.
#include <QByteArray>
#include <QObject>

struct SDL_AudioStream;

class Settings;

class FoundSound : public QObject {
    Q_OBJECT
public:
    FoundSound(Settings* settings, bool muted, QObject* parent = nullptr);
    ~FoundSound() override;

    // the match found wants an answer: play once (Settings, ONLINE, Match found sound)
    void play();
    int played() const { return played_; }

private:
    Settings* settings_;
    bool muted_;
    int played_ = 0;
    SDL_AudioStream* stream_ = nullptr;
    QByteArray pcm_;
    bool loaded_ = false;
    bool load();
};
