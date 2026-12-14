"""python3 -m stinger_runtime [--port 47950] [--root FOLDER]: run the runtime for the Stinger window (one per person)."""
import argparse
import fcntl
import os
import signal
import sys
import threading
import time

from . import VERSION, config, server


def main(argv=None):
    p = argparse.ArgumentParser(prog='stinger-runtime', description=__doc__)
    p.add_argument('--port', type=int, default=int(os.environ.get('STINGER_PORT', 47950)))
    p.add_argument('--root', default=os.environ.get('STINGER_ROOT') or None, help='one folder for settings, chats and state (default: the XDG folders)')
    p.add_argument('--idle-exit', type=float, default=float(os.environ.get('STINGER_IDLE_EXIT', 30)),
                   help='minutes with no window, no answer and no model loaded before it closes by itself (0: never)')
    a = p.parse_args(argv)
    paths = config.Paths(a.root)
    paths.make()
    lock = os.fdopen(os.open(paths.lock, os.O_RDWR | os.O_CREAT, 0o600), 'w')
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        print('stinger-runtime: already running for this person', file=sys.stderr, flush=True)
        return 1
    os.fchmod(lock.fileno(), 0o600)                 # the window checks this too; a lock left from before may have other rights
    rt = server.Runtime(paths, config.Settings(paths.settings), log=lambda m: print('stinger-runtime:', m, file=sys.stderr, flush=True))
    try:
        paths.token.unlink()                        # an old secret from a runtime that did not close cleanly
    except OSError:
        pass
    try:
        srv = server.make(rt, a.port)
    except OSError as e:
        print(f'stinger-runtime: cannot listen on 127.0.0.1:{a.port} ({e.strerror})', file=sys.stderr, flush=True)
        return 1
    srv.token = server.write_token(paths.token)     # only once the port is ours

    def stop(*_):
        threading.Thread(target=srv.shutdown, daemon=True).start()

    def idle():
        every = 30 if not a.idle_exit else max(0.2, min(30, a.idle_exit * 60 / 4))
        while True:
            time.sleep(every)
            if not rt.turns:
                rt.runner.idle_check(rt.settings.get('keep_loaded_minutes'))
            if a.idle_exit and rt.idle_for() >= a.idle_exit * 60:
                rt.log(f'no window for {a.idle_exit:g} minutes: closing')
                stop()
                return
    threading.Thread(target=idle, daemon=True).start()
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    print(f'stinger-runtime {VERSION} on 127.0.0.1:{a.port}', file=sys.stderr, flush=True)
    try:
        srv.serve_forever(poll_interval=5)          # wakes only for requests (and every 5 s to notice a close)
    finally:
        close(rt, srv, paths)
    return 0


def close(rt, srv, paths):
    """Take the secret away first: from then on no window connects, so nothing a window sends can reach
    whatever takes the port after us. Only then stop the answers and the model, and give the port up last."""
    try:
        paths.token.unlink()
    except OSError:
        pass
    rt.shutdown()
    srv.server_close()


if __name__ == '__main__':
    sys.exit(main())
