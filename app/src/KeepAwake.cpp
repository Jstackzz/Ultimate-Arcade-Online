#include "KeepAwake.h"

#include "online/AppPaths.h"

#include <QCoreApplication>
#include <QThread>

#include <windows.h>

KeepAwake::KeepAwake(std::function<QString()> why, QObject* parent) : QObject(parent), why_(std::move(why))
{
    offLater_.setSingleShot(true);
    offLater_.setInterval(2000);
    connect(&offLater_, &QTimer::timeout, this, [this] {
        if (why_ && why_().isEmpty())
            set(false, QString());
    });
}

KeepAwake::~KeepAwake()
{
    if (on_) {
        SetThreadExecutionState(ES_CONTINUOUS);
        applog::write(QStringLiteral("keep awake: off (the launcher ends)"));
    }
}

void KeepAwake::update()
{
    // the request is the calling thread's: only ever the launcher's main thread
    Q_ASSERT(QThread::currentThread() == QCoreApplication::instance()->thread());
    const QString why = why_ ? why_() : QString();
    if (why.isEmpty()) {
        if (on_ && !offLater_.isActive())
            offLater_.start();
        return;
    }
    offLater_.stop();
    set(true, why);
}

void KeepAwake::set(bool on, const QString& why)
{
    if (on == on_) {
        reason_ = why;
        return;
    }
    const EXECUTION_STATE was = SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED
                                                           : ES_CONTINUOUS);
    on_ = on;
    applog::write(on ? QStringLiteral("keep awake: on (%1)%2").arg(why, was ? QString() : QStringLiteral(", refused"))
                     : QStringLiteral("keep awake: off (the last reason was: %1)").arg(reason_));
    reason_ = why;
}
