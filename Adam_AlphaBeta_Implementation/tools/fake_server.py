"""fake_server.py - A MINIMAL stand-in for the professor's server.

Purpose: test our client's PROTOCOL handling (connection, parsing, MOV
encoding, END/BYE, legality) without the real server. It is NOT a rules
simulator: there is no opponent and no battle. Moves are applied naively
(creatures are moved; humans are converted if we are at least as numerous,
otherwise the move is just merged). The real rules must be tested on the
professor's server (docs/TESTING.md).

The server checks every MOV it receives with its own, independent legality
check and reports ILLEGAL moves loudly.

Usage:  python3 tools/fake_server.py [--port 5555] [--turns 10] [--games 2] [--werewolves]
then, in another terminal:  ./vvw 127.0.0.1 5555
"""
import argparse
import socket
import sys

ROWS, COLS = 8, 10         # n rows, m columns
START = (2, 2)             # client's start (vampires by default)
MY_INDEX = 1               # 1 = client plays vampires, 2 = werewolves
INITIAL = {                # (x, y) -> [humans, vampires, werewolves]
    (2, 2): [0, 12, 0],
    (3, 1): [5, 0, 0],
    (1, 3): [6, 0, 0],
    (7, 7): [0, 0, 12],
}


def recv_exact(conn, n):
    data = b""
    while len(data) < n:
        chunk = conn.recv(n - len(data))
        if not chunk:
            raise ConnectionError("client disconnected")
        data += chunk
    return data


def cells_payload(cmd, board, coords):
    out = cmd.encode() + bytes([len(coords)])
    for (x, y) in coords:
        h, v, w = board.get((x, y), [0, 0, 0])
        out += bytes([x, y, h, v, w])
    return out


def check_and_apply(board, moves):
    """Independent legality check (rules 1-6) + naive application.
    Returns (list_of_errors, changed_coords)."""
    errors = []
    if not moves:
        errors.append("no move (rule 1)")
    sent, targets = {}, set()
    for (sx, sy, n, tx, ty) in moves:
        if n < 1:
            errors.append(f"count < 1 in {(sx, sy, n, tx, ty)}")
        if not (0 <= tx < COLS and 0 <= ty < ROWS and 0 <= sx < COLS and 0 <= sy < ROWS):
            errors.append(f"out of board {(sx, sy, n, tx, ty)}")
        if max(abs(sx - tx), abs(sy - ty)) != 1:
            errors.append(f"not adjacent {(sx, sy, n, tx, ty)}")
        sent[(sx, sy)] = sent.get((sx, sy), 0) + n
        targets.add((tx, ty))
    for src, total in sent.items():
        have = board.get(src, [0, 0, 0])[MY_INDEX]
        if total > have:
            errors.append(f"sends {total} from {src} holding {have}")
        if src in targets:
            errors.append(f"{src} is both source and target (rule 5)")
    if errors:
        return errors, []

    changed = set()
    for (sx, sy, n, tx, ty) in moves:
        board[(sx, sy)][MY_INDEX] -= n
        changed.add((sx, sy))
    arriving = {}
    for (sx, sy, n, tx, ty) in moves:
        arriving[(tx, ty)] = arriving.get((tx, ty), 0) + n
    for t, n in arriving.items():
        cell = board.setdefault(t, [0, 0, 0])
        if cell[0] and n >= cell[0]:
            cell[MY_INDEX] += n + cell[0]
            cell[0] = 0
        else:
            cell[MY_INDEX] += n  # naive: no battle simulation
        changed.add(t)
    for c in list(board):
        if board[c] == [0, 0, 0]:
            del board[c]
    return [], sorted(changed)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=5555)
    ap.add_argument("--turns", type=int, default=10)
    ap.add_argument("--games", type=int, default=2)
    ap.add_argument("--werewolves", action="store_true",
                    help="give the client the werewolves (start at (7,7))")
    args = ap.parse_args()
    global START, MY_INDEX
    if args.werewolves:
        START = (7, 7)
        MY_INDEX = 2

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", args.port))
    srv.listen(1)
    print(f"[fake server] listening on port {args.port}")
    conn, addr = srv.accept()
    print(f"[fake server] client connected from {addr}")

    cmd = recv_exact(conn, 3)
    assert cmd == b"NME", f"expected NME, got {cmd!r}"
    name = recv_exact(conn, recv_exact(conn, 1)[0]).decode()
    print(f"[fake server] client name: {name!r}")

    illegal_total = 0
    for game in range(1, args.games + 1):
        board = {k: list(v) for k, v in INITIAL.items()}
        conn.sendall(b"SET" + bytes([ROWS, COLS]))
        houses = [c for c, v in board.items() if v[0] > 0]
        conn.sendall(b"HUM" + bytes([len(houses)]) + b"".join(bytes(c) for c in houses))
        conn.sendall(b"HME" + bytes(START))
        conn.sendall(cells_payload("MAP", board, sorted(board)))
        changed = []
        for turn in range(1, args.turns + 1):
            conn.sendall(cells_payload("UPD", board, changed))
            cmd = recv_exact(conn, 3)
            if cmd != b"MOV":
                print(f"[fake server] PROTOCOL ERROR: expected MOV, got {cmd!r}")
                sys.exit(1)
            n = recv_exact(conn, 1)[0]
            raw = recv_exact(conn, 5 * n)
            moves = [tuple(raw[i:i + 5]) for i in range(0, len(raw), 5)]
            errors, changed = check_and_apply(board, moves)
            if errors:
                illegal_total += 1
                print(f"[fake server] game {game} turn {turn}: ILLEGAL MOV {moves}: {errors}")
                changed = []
            else:
                print(f"[fake server] game {game} turn {turn}: MOV {moves} OK")
        conn.sendall(b"END")
        print(f"[fake server] END of game {game}")
    conn.sendall(b"BYE")
    conn.close()
    print(f"[fake server] done, illegal moves: {illegal_total}")
    sys.exit(1 if illegal_total else 0)


if __name__ == "__main__":
    main()
