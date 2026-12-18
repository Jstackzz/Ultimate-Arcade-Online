#include "GamePipe.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QRect>
#include <QRectF>
#include <QVariant>

GamePipe::GamePipe(QLocalSocket* socket, QObject* parent) : QObject(parent), socket_(socket)
{
    socket->setParent(this);
    connect(socket, &QLocalSocket::readyRead, this, &GamePipe::onReadable);
    connect(socket, &QLocalSocket::connected, this, [this] {
        if (!waiting_.isEmpty() && socket_) {
            socket_->write(waiting_);
            socket_->flush();
        }
        waiting_.clear();
    });
    connect(socket, &QLocalSocket::disconnected, this, &GamePipe::closed);
    connect(socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        if (e == QLocalSocket::PeerClosedError || e == QLocalSocket::ServerNotFoundError ||
            e == QLocalSocket::ConnectionRefusedError)
            emit closed();
    });
}

GamePipe::~GamePipe()
{
    if (socket_)
        socket_->disconnect(this);
}

bool GamePipe::isOpen() const { return socket_ && socket_->state() == QLocalSocket::ConnectedState; }

void GamePipe::send(const QJsonObject& message)
{
    const QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    if (!socket_)
        return;
    if (socket_->state() != QLocalSocket::ConnectedState) {
        waiting_ += line;
        return;
    }
    socket_->write(line);
    socket_->flush();  // now: the other side may be waiting for it in a game frame
}

void GamePipe::onReadable()
{
    if (!socket_)
        return;
    in_ += socket_->readAll();
    for (qsizetype nl = in_.indexOf('\n'); nl >= 0; nl = in_.indexOf('\n')) {
        const QByteArray line = in_.left(nl);
        in_.remove(0, nl + 1);
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (doc.isObject())
            emit received(doc.object());
    }
}

QJsonValue GamePipe::toJson(const QVariant& v)
{
    if (v.typeId() == QMetaType::QRect || v.typeId() == QMetaType::QRectF) {
        const QRectF r = v.toRectF();
        return QJsonObject{{QStringLiteral("rect"), QJsonArray{r.x(), r.y(), r.width(), r.height()}}};
    }
    return QJsonValue::fromVariant(v);
}

QVariant GamePipe::fromJson(const QJsonValue& v)
{
    if (v.isObject() && v.toObject().contains(QStringLiteral("rect"))) {
        const QJsonArray a = v.toObject().value(QStringLiteral("rect")).toArray();
        return QRect(a.at(0).toInt(), a.at(1).toInt(), a.at(2).toInt(), a.at(3).toInt());
    }
    return v.toVariant();
}
