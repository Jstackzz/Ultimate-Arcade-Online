#include "FoundSound.h"

#include "Settings.h"
#include "online/AppPaths.h"

#include <QFile>

#include <SDL3/SDL.h>

FoundSound::FoundSound(Settings* settings, bool muted, QObject* parent)
    : QObject(parent), settings_(settings), muted_(muted)
{
}

FoundSound::~FoundSound()
{
    if (stream_)
        SDL_DestroyAudioStream(stream_);
}

bool FoundSound::load()
{
    QFile f(QStringLiteral(":/qt/qml/MKArcade/sounds/match-found.wav"));
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray wav = f.readAll();
    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 size = 0;
    if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(wav.constData(), size_t(wav.size())), true, &spec, &data, &size))
        return false;
    if (!SDL_WasInit(SDL_INIT_AUDIO))
        SDL_InitSubSystem(SDL_INIT_AUDIO);
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (stream_)
        pcm_ = QByteArray(reinterpret_cast<const char*>(data), int(size));
    SDL_free(data);
    return stream_ != nullptr;
}

void FoundSound::play()
{
    if (settings_ && !settings_->foundSound())
        return;
    played_++;
    applog::write(muted_ ? QStringLiteral("sound: match found (muted run: not played)")
                         : QStringLiteral("sound: match found"));
    if (muted_)
        return;
    if (!loaded_) {
        loaded_ = true;  // one try
        if (!load())
            applog::write(QStringLiteral("sound: the match found chime could not be opened"));
    }
    if (!stream_)
        return;
    SDL_ClearAudioStream(stream_);
    SDL_PutAudioStreamData(stream_, pcm_.constData(), pcm_.size());
    SDL_FlushAudioStream(stream_);
    SDL_ResumeAudioStreamDevice(stream_);
}
