#!/usr/bin/env python3
"""Play the game by script with the ARM headless build: tables, saves, settings, restart and extras."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import tempfile


def check_ppm(path, width, height):
    header = f"P6\n{width} {height}\n255\n".encode()
    data = path.read_bytes()
    if not data.startswith(header) or len(data) != len(header) + width * height * 3:
        raise ValueError(f"{path.name}: expected a complete {width}x{height} image")


def check_table(command, output, field, view):
    selection = "640:RIGHT," if field == 1 else ""
    keys = (
        f"100:START,250:START,400:START,550:A,{selection}650:A,750:A,"
        "950:A+R,1050:A+R,1150:A+R,1250:A+R"
    )
    env = os.environ.copy()
    env.pop("PORT_NOTALL", None)
    env.update(PORT_TEST_BONUS="1", PORT_TEST_TRACE="1", PORT_LAYOUTDUMP="1",
               PORT_VIEW=str(view), PORT_DEPTH="0")
    run = subprocess.run(
        [*command, "--frames", "1900", "--dump", "550,1200,1450,1800",
         "--keys", keys, "--out", str(output)],
        env=env, capture_output=True, text=True, timeout=90,
    )
    if run.returncode:
        tail = "\n".join(run.stderr.splitlines()[-15:])
        raise ValueError(f"headless exited with status {run.returncode}\n{tail}")

    transitions = re.findall(r"^check: (enter bonus|leave bonus)$", run.stderr, re.M)
    if transitions != ["enter bonus", "leave bonus"]:
        raise ValueError(f"unexpected bonus transitions {transitions}")

    frames = {
        int(frame): (int(board), int(ball), int(row), int(moving))
        for frame, board, ball, row, moving in re.findall(
            r"^check: tall (\d+) (\d+) (-?\d+) (\d+) ([01])$", run.stderr, re.M
        )
    }
    if frames.get(1200, (None,))[0] != field or frames.get(1800, (None,))[0] != field:
        raise ValueError("the replay did not enter and return to the expected table")
    if 1450 in frames:
        raise ValueError("the bonus stage rendered in tall mode")

    for frame, height in [(550, 160), (1200, 480), (1450, 160), (1800, 480)]:
        check_ppm(output / f"f{frame:05d}.ppm", 240, height)
        check_ppm(output / f"f{frame:05d}_top.ppm", 400, 240)
        check_ppm(output / f"f{frame:05d}_bot.ppm", 320, 240)

    if view:
        # With the default eight-row gap the camera can scroll through 112 source rows.
        if any(row > 112 * 16 for _, _, row, _ in frames.values()):
            raise ValueError("the follow camera exceeded the table bounds")
        if not any(moving for _, _, _, moving in frames.values()):
            raise ValueError("the follow camera never moved")
        if field == 0:
            for frame in range(1201, 1300):
                _, previous_ball, previous_row, _ = frames[frame - 1]
                _, ball, row, _ = frames[frame]
                if previous_ball >= 0 and ball - previous_ball >= 4 and row > previous_row:
                    break
            else:
                raise ValueError("the follow camera did not track a fast descent on Ruby")


def check_system(command, output):
    """Break the music and visit the HOME Menu mid-game: the music restarts and the table pauses."""
    keys = "100:START,250:START,400:START,550:A,650:A,750:A,950:A+R,1050:A+R,1150:A+R,1250:A+R"
    env = os.environ.copy()
    env.update(PORT_TEST_SUSPEND="1300", PORT_TEST_BREAKBGM="1000", PORT_VIEW="0", PORT_DEPTH="0")
    run = subprocess.run(
        [*command, "--frames", "1600", "--keys", keys, "--out", str(output)],
        env=env, capture_output=True, text=True, timeout=90,
    )
    if run.returncode:
        raise ValueError(f"headless exited with status {run.returncode}")
    log = run.stderr + run.stdout
    broke = re.search(r"^check: broke (\d+) music track", log, re.M)
    if not broke or int(broke.group(1)) == 0:
        raise ValueError("no music was playing to break")
    if "audio: restarted music" not in log:
        raise ValueError("the music was not restarted after its tracks broke")
    if not re.search(r"^check: suspend at frame 1300, table state 0$", log, re.M):
        raise ValueError("the table was not in play when the HOME Menu opened")
    if "system: table paused" not in log or not re.search(r"^check: table state 1 at", log, re.M):
        raise ValueError("the table was not paused after the HOME Menu")


START = "100:START,250:START,400:START,550:A,"


def play(command, output, frames, keys, dump="", **settings):
    """One run in `output`, which keeps the saves of the run before. Returns the log and {frame: (score, table)}."""
    env = os.environ.copy()
    env.update(PORT_TEST_TRACE="1", PORT_DEPTH="0", PORT_VIEW="0", **settings)
    run = subprocess.run(
        [*command, "--frames", str(frames), "--dump", dump or "1", "--keys", keys, "--out", str(output)],
        env=env, capture_output=True, text=True, timeout=90,
    )
    log = run.stderr + run.stdout
    if run.returncode:
        raise ValueError(f"headless exited with status {run.returncode}\n" + "\n".join(log.splitlines()[-15:]))
    scores = {}
    for line in log.splitlines():
        if line.startswith("trace "):
            part = line.split()
            scores[int(part[1])] = (int(part[7]), int(part[9]))
    return log, scores


def check_saves(command, output):
    """Save during a game, continue it, then lose the save file and get the game back from the backup."""
    _, scores = play(command, output, 2600, START + "640:RIGHT,700:A,800:A,2200:START,2260:UP,2290:A,2380:A",
                     dump="2590", PORT_TEST_BOT="2")
    score = scores[2199]
    if score[0] == 0 or score[1] != 1:
        raise ValueError(f"no Sapphire game was played: {score}")
    check_ppm(output / "f02590.ppm", 240, 160)          # the opening movie is one screen again
    resume = "100:START,250:START,400:A,550:A"
    log, scores = play(command, output, 800, resume)
    if "save: loaded" not in log or scores[700] != score:
        raise ValueError(f"continued with {scores[700]} instead of {score}")
    save = output / "pinball.sav"
    if not (output / "pinball.sav.bak1").exists():
        raise ValueError("no backup was made")
    save.write_bytes(save.read_bytes()[:5000])
    log, scores = play(command, output, 800, resume)
    if "save: recovered from backup" not in log or scores[700] != score:
        raise ValueError("the backup was not used for a damaged save")


def check_settings(command, output):
    """Change settings with buttons and with the touch screen, and find them in the file."""
    keys = "100:START,250:START,400:X,430:R,460:A,490:T110.20,520:T100.113,550:B"
    play(command, output, 900, keys)
    text = (output / "settings.cfg").read_text()
    for want in ("controls=1", "touch=0", "depth=2"):
        if want not in text.split():
            raise ValueError(f"{want} is not in settings.cfg: {text.split()}")


def check_restart(command, output):
    """Start the table again from the settings panel, in the middle of a game."""
    keys = START + "700:A,800:A,1700:START,1750:X,1780:DOWN,1800:A,1820:A"
    _, scores = play(command, output, 2300, keys, PORT_TEST_BOT="1")
    if scores[1699][0] == 0:
        raise ValueError("nothing was scored before the restart")
    if scores[2050] != (0, 0):
        raise ValueError(f"the table did not start again: {scores[2050]}")


def check_extras(command, output):
    """A long automatic game with every extra on."""
    _, scores = play(command, output, 5000, START + "700:A,800:A", PORT_TEST_BOT="3", PORT_EXTRAS="15")
    if scores[4900][0] == 0:
        raise ValueError("nothing was scored")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", nargs="?", type=Path, default=Path("build/pinball_headless"))
    parser.add_argument("--qemu", default="qemu-arm", help="ARM emulator executable")
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    args = parser.parse_args()
    command = [args.qemu, str(args.binary.resolve())]

    checks = [
        (f"{table}, {layout}", lambda c, o, field=field, view=view: check_table(c, o, field, view))
        for field, table in enumerate(("Ruby", "Sapphire"))
        for view, layout in enumerate(("whole table", "follow ball"))
    ]
    checks += [
        ("Music recovery and HOME Menu pause", check_system),
        ("Saves and backups", check_saves),
        ("Settings", check_settings),
        ("Restart from the settings panel", check_restart),
        ("Extras", check_extras),
    ]

    def run(check):
        with tempfile.TemporaryDirectory(prefix="pinball-check-") as output:
            try:
                check[1](command, Path(output))
            except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
                return error
        return None

    failed = 0
    with ThreadPoolExecutor(args.jobs) as pool:
        for (name, _), error in zip(checks, pool.map(run, checks)):
            print(f"FAIL {name}: {error!r}" if error else f"PASS {name}", flush=True)
            failed += error is not None
    raise SystemExit(failed != 0)


if __name__ == "__main__":
    main()
