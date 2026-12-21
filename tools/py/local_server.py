"""The MK3D server (with the arcade products) on 127.0.0.1 for local tests: a fresh database and certificate in the
folder given, fixed ports. Prints READY <tcp port> <fingerprint> once it listens, then runs until killed.

  python -I local_server.py <mk3d-rollback repo> <work folder> <tcp port> <udp port> [accept_timeout=<s>]
                            [relay_delay=<ms>] [direct_above=<ms>] [apart=<s>] [rematch_timeout=<s>]
                            [invite_seconds=<s>] [lobby_countdown=<s>] [reports=<folder>]
                            [login_fail_limit=<n>] [login_fail_window=<s>] [keep_cert=1]

accept_timeout: the seconds a found match waits for its answers (20; shorter makes a "not answered" test quick);
apart: the seconds two players who declined are kept from each other (90);
rematch_timeout: the seconds a Kasual series (a private match's too) waits for both players' REMATCH (60);
invite_seconds: how long a lobby invite stays open (45); lobby_countdown: the seconds from both players of a lobby
ready to its match (3).
login_fail_limit, login_fail_window: wrong passwords (and refused saved sign-ins) from one address before the server
answers rate_limited, and the seconds it remembers them (10, 300);
keep_cert=1: the work folder's certificate again if it has one (and its database, as always), so a server started
again after a stop is the same one to the apps that pinned it (a server restart, as a deploy does it).
It is the real server, the repository's own (server.app.Server), so what a client gets from it is what the live one
gives it, private matches (hello's feature "duel") and the series after their first match included.
relay_delay: every packet the relay passes on is held that long (a server far away: with a player who hides their IP
address, a ping over direct_above (100 ms) makes the server try the two directly: Settings, Hide my IP address).

The server's log goes to server.log in the work folder: crash notes (crash_report, answered by crash_ack) as CRASH
lines, F3 reports (report_file parts, report_done, answered by report_saved) as REPORT lines. The reports' files are
kept in reports= (<work folder>/reports).
"""
import asyncio
import logging
import os
import sys

repo, work, tcp, udp = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
opts = dict(a.split("=", 1) for a in sys.argv[5:] if "=" in a)
sys.path.insert(0, repo)
from server.app import Server, ServerConfig  # noqa: E402
from server.makecert import fingerprint_of_pem, generate  # noqa: E402
from server.matchmaking import MatchmakingConfig  # noqa: E402


async def main():
    os.makedirs(work, exist_ok=True)
    logging.basicConfig(filename=os.path.join(work, "server.log"), level=logging.INFO,
                        format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    cert, key = os.path.join(work, "c.pem"), os.path.join(work, "k.pem")
    if opts.get("keep_cert") == "1" and os.path.exists(cert) and os.path.exists(key):
        fp = fingerprint_of_pem(cert)
    else:
        fp = generate(cert, key)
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
    if "login_fail_limit" in opts:
        extra["login_fail_limit"] = int(opts["login_fail_limit"])
    if "login_fail_window" in opts:
        extra["login_fail_window"] = float(opts["login_fail_window"])
    cfg = ServerConfig(host="127.0.0.1", port=tcp, udp_port=udp, db_path=os.path.join(work, "s.sqlite"),
                       certfile=os.path.join(work, "c.pem"), keyfile=os.path.join(work, "k.pem"),
                       mm=MatchmakingConfig(allow_same_ip=True), relay_only=False,
                       reports_dir=opts.get("reports", os.path.join(work, "reports")), **extra)
    srv = Server(cfg)
    await srv.start()
    print("READY", srv.tcp_port, fp, flush=True)
    await asyncio.Event().wait()


asyncio.run(main())
