"""The MK3D server (with the arcade products) on 127.0.0.1 for local tests: a fresh database and certificate in the
folder given, fixed ports. Prints READY <tcp port> <fingerprint> once it listens, then runs until killed.

  python -I local_server.py <mk3d-rollback repo> <work folder> <tcp port> <udp port> [accept_timeout=<s>]
                            [relay_delay=<ms>] [direct_above=<ms>] [apart=<s>] [rematch_timeout=<s>]
                            [invite_seconds=<s>] [lobby_countdown=<s>]

accept_timeout: the seconds a found match waits for its answers (20; shorter makes a "not answered" test quick);
apart: the seconds two players who declined are kept from each other (90);
rematch_timeout: the seconds a Kasual series (a private match's too) waits for both players' REMATCH (60);
invite_seconds: how long a lobby invite stays open (45); lobby_countdown: the seconds from both players of a lobby
ready to its match (3).
It is the real server, the repository's own (server.app.Server), so what a client gets from it is what the live one
gives it, private matches (hello's feature "duel") and the series after their first match included.
relay_delay: every packet the relay passes on is held that long (a server far away: with a player who hides their IP
address, a ping over direct_above (100 ms) makes the server try the two directly: Settings, Hide my IP address).
"""
import asyncio
import os
import sys

repo, work, tcp, udp = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
opts = dict(a.split("=", 1) for a in sys.argv[5:] if "=" in a)
sys.path.insert(0, repo)
from server.app import Server, ServerConfig  # noqa: E402
from server.makecert import generate  # noqa: E402
from server.matchmaking import MatchmakingConfig  # noqa: E402


async def main():
    os.makedirs(work, exist_ok=True)
    fp = generate(os.path.join(work, "c.pem"), os.path.join(work, "k.pem"))
    extra = {}
    if "accept_timeout" in opts:
        extra["accept_timeout"] = float(opts["accept_timeout"])
    if "relay_delay" in opts:
        extra["relay_test_delay_ms"] = int(opts["relay_delay"])
    if "apart" in opts:
        extra["apart_after_decline"] = float(opts["apart"])
    if "direct_above" in opts:
        extra["direct_above_ms"] = int(opts["direct_above"])
    if "rematch_timeout" in opts:
        extra["rematch_timeout"] = float(opts["rematch_timeout"])
    if "invite_seconds" in opts:
        extra["invite_seconds"] = float(opts["invite_seconds"])
    if "lobby_countdown" in opts:
        extra["lobby_countdown"] = float(opts["lobby_countdown"])
    cfg = ServerConfig(host="127.0.0.1", port=tcp, udp_port=udp, db_path=os.path.join(work, "s.sqlite"),
                       certfile=os.path.join(work, "c.pem"), keyfile=os.path.join(work, "k.pem"),
                       mm=MatchmakingConfig(allow_same_ip=True), relay_only=False, **extra)
    srv = Server(cfg)
    await srv.start()
    print("READY", srv.tcp_port, fp, flush=True)
    await asyncio.Event().wait()


asyncio.run(main())
