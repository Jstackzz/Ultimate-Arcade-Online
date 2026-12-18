#pragma once
// The launcher (UltimateArcade.exe) and the game's own process (UltimateArcadeGame.exe) talk over a local socket (a
// named pipe the launcher listens on): one JSON object per line, {"t": what, ...}. docs/GAME-PROCESS.md lists the
// messages. Nothing a player presses goes through it: the game reads its own controllers and keys.
#include <QByteArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>

class GamePipe : public QObject {
    Q_OBJECT
public:
    // takes the socket (connected, or connecting: what is sent meanwhile waits)
    explicit GamePipe(QLocalSocket* socket, QObject* parent = nullptr);
    ~GamePipe() override;

    void send(const QJsonObject& message);
    bool isOpen() const;
    QLocalSocket* socket() const { return socket_; }

    // a value for a message: QRect and QRectF as {"rect": [x, y, w, h]}, the rest as JSON has it
    static QJsonValue toJson(const QVariant& v);
    static QVariant fromJson(const QJsonValue& v);

signals:
    void received(const QJsonObject& message);
    void closed();

private:
    void onReadable();
    QPointer<QLocalSocket> socket_;
    QByteArray in_;
    QByteArray waiting_;  // sent before the connection was made
};
