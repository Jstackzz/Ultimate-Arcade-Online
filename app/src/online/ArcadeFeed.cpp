#include "ArcadeFeed.h"

#include <algorithm>
#include <cstring>

namespace feed {

namespace {
constexpr char kMagic[4] = {'M', 'K', 'D', 'R'};
// an OWN packet may start at most this far past the inputs already here (they come in order; a gap this big is not a
// game's): the memory another player's data can take stays small
constexpr uint64_t kMaxGap = 1 << 16;
constexpr size_t kMaxChecks = 20000;  // CHECKs kept per side (a 30-hour match's)

void Put16(QByteArray& b, uint16_t v)
{
    b.append(char(v & 0xFF));
    b.append(char(v >> 8));
}
void Put32(QByteArray& b, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        b.append(char((v >> (8 * i)) & 0xFF));
}
uint16_t Get16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t Get32(const uint8_t* p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
}  // namespace

qsizetype WholePackets(const QByteArray& data)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>(data.constData());
    qsizetype at = 0;
    while (data.size() - at >= 2) {
        const qsizetype n = Get16(p + at);
        if (data.size() - at - 2 < n)
            break;
        at += 2 + n;
    }
    return at;
}

// ------------------------------------------------------------------------------------------------------ Writer

void Writer::packet(Type type, const QByteArray& payload)
{
    QByteArray p;
    p.reserve(8 + payload.size());
    p.append(kMagic, 4);
    p.append(char(type));
    p.append(char(side_));
    Put16(p, kFormat);
    p += payload;
    Put16(out_, uint16_t(p.size()));
    out_ += p;
}

void Writer::meet(uint32_t seed, const uint32_t (&words)[kMeetWords])
{
    QByteArray b;
    Put32(b, seed);
    b.append(char(kMeetWords));
    for (uint32_t w : words)
        Put32(b, w);
    packet(kMeet, b);
}

void Writer::own(uint16_t input)
{
    if (next_ >= kMaxFrames)
        return;
    own_.push_back(input);
    next_++;
    if (int(own_.size()) >= kOwnBatch)
        packOwn();
}

void Writer::packOwn()
{
    if (own_.empty())
        return;
    QByteArray b;
    Put32(b, uint32_t(next_ - own_.size()));
    b.append(char(own_.size()));
    for (uint16_t v : own_)
        Put16(b, v);
    own_.clear();
    packet(kOwn, b);
}

void Writer::check(uint64_t frame, uint32_t hash)
{
    if (frame >= kMaxFrames)
        return;
    QByteArray b;
    Put32(b, uint32_t(frame));
    Put32(b, hash);
    packet(kCheck, b);
}

void Writer::end(bool afterResult)
{
    packOwn();
    QByteArray b;
    Put32(b, uint32_t(next_));
    b.append(char(afterResult ? 0 : 1));
    packet(kEnd, b);
}

QByteArray Writer::take(bool flush)
{
    if (flush)
        packOwn();
    QByteArray out;
    out.swap(out_);
    return out;
}

// --------------------------------------------------------------------------------------------------- WatchFeed

void WatchFeed::add(const QByteArray& framed)
{
    QMutexLocker lock(&m_);
    const uint8_t* p = reinterpret_cast<const uint8_t*>(framed.constData());
    const qsizetype size = framed.size();
    qsizetype at = 0;
    while (size - at >= 2) {
        const int n = Get16(p + at);
        if (size - at - 2 < n)
            break;  // part of a packet (never given: whole ones only)
        read(p + at + 2, n);
        at += 2 + n;
    }
}

void WatchFeed::read(const uint8_t* p, int n)
{
    if (n < 8 || memcmp(p, kMagic, 4) != 0 || p[4] < kMeet || p[4] > kEnd || p[5] > 1) {
        bad_++;
        return;
    }
    if (Get16(p + 6) != kFormat) {
        otherFormat_++;
        return;
    }
    Side& s = side_[p[5]];
    const uint8_t* d = p + 8;
    const int len = n - 8;
    switch (p[4]) {
    case kMeet: {
        if (len < 5 || len < 5 + 4 * int(d[4])) {
            bad_++;
            return;
        }
        s.meet.have = true;
        s.meet.seed = Get32(d);
        s.meet.words.clear();
        for (int i = 0; i < int(d[4]); i++)
            s.meet.words.push_back(Get32(d + 5 + 4 * i));
        break;
    }
    case kOwn: {
        if (len < 5) {
            bad_++;
            return;
        }
        const uint64_t first = Get32(d);
        const int count = d[4];
        if (len < 5 + 2 * count || first + uint64_t(count) > kMaxFrames || first > s.contiguous + kMaxGap) {
            bad_++;
            return;
        }
        if (s.input.size() < first + count) {
            s.input.resize(size_t(first + count), 0);
            s.have.resize(size_t(first + count), 0);
        }
        for (int i = 0; i < count; i++) {
            s.input[size_t(first) + i] = Get16(d + 5 + 2 * i);
            s.have[size_t(first) + i] = 1;
        }
        while (s.contiguous < s.have.size() && s.have[size_t(s.contiguous)])
            s.contiguous++;
        break;
    }
    case kCheck: {
        if (len < 8) {
            bad_++;
            return;
        }
        const uint64_t frame = Get32(d);
        if (frame >= kMaxFrames || (s.checks.size() >= kMaxChecks && !s.checks.count(frame))) {
            bad_++;
            return;
        }
        s.checks[frame] = Get32(d + 4);
        break;
    }
    case kEnd: {
        if (len < 5) {
            bad_++;
            return;
        }
        s.end.have = true;
        s.end.frames = std::min<uint64_t>(Get32(d), kMaxFrames);
        s.end.how = d[4];
        break;
    }
    default:
        bad_++;
        return;
    }
    good_++;
}

uint64_t WatchFeed::ready() const
{
    QMutexLocker lock(&m_);
    return std::min(side_[0].contiguous, side_[1].contiguous);
}

uint64_t WatchFeed::newest() const
{
    QMutexLocker lock(&m_);
    return std::max(side_[0].contiguous, side_[1].contiguous);
}

int WatchFeed::inputs(uint64_t from, int n, uint16_t* p1, uint16_t* p2) const
{
    QMutexLocker lock(&m_);
    const uint64_t have = std::min(side_[0].contiguous, side_[1].contiguous);
    if (from >= have || n <= 0)
        return 0;
    const int count = int(std::min<uint64_t>(uint64_t(n), have - from));
    for (int i = 0; i < count; i++) {
        p1[i] = side_[0].input[size_t(from) + i];
        p2[i] = side_[1].input[size_t(from) + i];
    }
    return count;
}

bool WatchFeed::meet(int side, Meet& out) const
{
    QMutexLocker lock(&m_);
    if (side < 0 || side > 1 || !side_[side].meet.have)
        return false;
    out = side_[side].meet;
    return true;
}

bool WatchFeed::check(int side, uint64_t frame, uint32_t& hash) const
{
    QMutexLocker lock(&m_);
    if (side < 0 || side > 1)
        return false;
    const auto it = side_[side].checks.find(frame);
    if (it == side_[side].checks.end())
        return false;
    hash = it->second;
    return true;
}

WatchFeed::End WatchFeed::end(int side) const
{
    QMutexLocker lock(&m_);
    return side >= 0 && side <= 1 ? side_[side].end : End{};
}

uint64_t WatchFeed::over() const
{
    QMutexLocker lock(&m_);
    uint64_t at = kMaxFrames;
    for (const Side& s : side_)
        if (s.end.have)
            at = std::min(at, s.end.frames);
    return at;
}

bool WatchFeed::anything() const
{
    QMutexLocker lock(&m_);
    return good_ > 0;
}

int WatchFeed::bad() const
{
    QMutexLocker lock(&m_);
    return bad_;
}

int WatchFeed::otherFormat() const
{
    QMutexLocker lock(&m_);
    return otherFormat_;
}

}  // namespace feed
