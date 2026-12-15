#pragma once
// The spectator feed of this app's games: what each player's game writes during a lobby match, so that a spectator's
// game plays the same match from it (mk3d-rollback docs/PROTOCOL.md 1.10.1). MK3D's server passes it on and reads only
// each packet's first six bytes, MK3D's header: "MKDR", the packet's type (5 to 9) and the sender's side (0 player 1,
// 1 player 2). The next two bytes are the feed's format here (MK3D's game puts its own there; the server leaves them
// alone), and what follows is this app's own, little endian:
//
//   6 MEET   u32 seed, u8 n, n x u32 words (MeetWord)  once, after the power-on and join, before netplay's frame 0:
//                                                      the seed of the versus stage and how the game started
//   7 OWN    u32 first, u8 n, n x u16 input            the player's own inputs of netplay frames first .. first+n-1,
//                                                      as netplay played them (this app's netplay version in the top
//                                                      four bits); frames 0 .. delay-1 are 0
//   8 CHECK  u32 frame, u32 hash                       the state's hash right after frame (every 300th), sent once no
//                                                      rollback can reach that frame any more
//   9 END    u32 frames, u8 how                        the game stopped after running that many frames: how 0 after the
//                                                      match's result, 1 otherwise (the other player gone, out of
//                                                      step, the player left)
//
// Between a game and its launcher's FeedLink (and from a spectator's FeedLink to its game) each packet goes after its
// u16 length. Everything is confirmed: each player writes only its own inputs, which netplay never predicts, so a
// spectator runs each frame once from both players' and never rolls back.
#include <QByteArray>
#include <QMutex>

#include <cstdint>
#include <map>
#include <vector>

namespace feed {

constexpr uint16_t kFormat = 1;
enum Type : uint8_t { kMeet = 6, kOwn = 7, kCheck = 8, kEnd = 9 };
// MEET's words: the feed's format, the netplay version (GameSession's kNetSync), the frames before netplay's frame 0
// (the power-on and join), whether the stage comes from the seed (1) or is the game's own (0), the input delay
enum MeetWord { kWordFormat, kWordNetSync, kWordPreroll, kWordStage, kWordDelay, kMeetWords };
// a feed's frames at most (21 hours of a match): another player's data, so everything read from it has a limit
constexpr uint64_t kMaxFrames = uint64_t(1) << 22;
constexpr int kOwnBatch = 6;        // a player's inputs go out every 6 frames (0.11 s)
constexpr uint64_t kCheckEvery = 300;  // a CHECK every 300 frames (5.5 s)
constexpr uint64_t kCheckAfter = 40;   // sent once the player has run 40 frames past it: beyond any rollback

// the whole packets at the front of a stream of [u16 length][packet]: their bytes (the rest is part of the next)
qsizetype WholePackets(const QByteArray& data);

// a player's game (the game thread): the packets, each after its u16 length, ready for its FeedLink
class Writer {
public:
    explicit Writer(int side) : side_(uint8_t(side == 2 ? 1 : 0)) {}
    void meet(uint32_t seed, const uint32_t (&words)[kMeetWords]);
    void own(uint16_t input);  // the next frame's, from frame 0 on
    void check(uint64_t frame, uint32_t hash);
    void end(bool afterResult);  // after the last frame's own input
    uint64_t frames() const { return next_; }  // own inputs written: the next frame's number
    // what was written since the last take; own inputs wait for a batch of kOwnBatch unless flush
    QByteArray take(bool flush);

private:
    void packet(Type type, const QByteArray& payload);
    void packOwn();
    uint8_t side_;
    uint64_t next_ = 0;
    std::vector<uint16_t> own_;  // frames next_ - own_.size() .. next_ - 1, not in a packet yet
    QByteArray out_;
};

// both players' feeds as a spectator's game gets them: add() takes what came (the main thread: in any order, again or
// not, whole packets after their lengths); the game thread reads. Anything that does not read as this app's packets
// is counted and left out.
class WatchFeed {
public:
    struct Meet {
        bool have = false;
        uint32_t seed = 0;
        std::vector<uint32_t> words;
    };
    struct End {
        bool have = false;
        uint64_t frames = 0;
        int how = 1;
    };

    void add(const QByteArray& framed);

    // frames 0 .. ready() - 1 have both players' inputs
    uint64_t ready() const;
    // the most frames either player's inputs reach (how far the players are, as far as this feed knows)
    uint64_t newest() const;
    // the inputs of frames from .. from + n - 1 (n at most what is ready from there): how many
    int inputs(uint64_t from, int n, uint16_t* p1, uint16_t* p2) const;
    bool meet(int side, Meet& out) const;  // side 0 or 1
    bool check(int side, uint64_t frame, uint32_t& hash) const;
    End end(int side) const;
    // the first frame that can never come (a player's game stopped before it); kMaxFrames while both run
    uint64_t over() const;
    bool anything() const;    // a packet of this app's came
    int bad() const;          // packets that were not this app's (or broken)
    int otherFormat() const;  // this app's header with another feed format: another version wrote them

private:
    struct Side {
        std::vector<uint16_t> input;
        std::vector<uint8_t> have;
        uint64_t contiguous = 0;  // frames 0 .. contiguous - 1 are here
        Meet meet;
        std::map<uint64_t, uint32_t> checks;
        End end;
    };
    void read(const uint8_t* p, int n);
    mutable QMutex m_;
    Side side_[2];
    int bad_ = 0, otherFormat_ = 0, good_ = 0;
};

}  // namespace feed
