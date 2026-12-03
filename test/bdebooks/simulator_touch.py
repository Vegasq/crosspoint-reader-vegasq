#!/usr/bin/env python3
"""Check Home menu hit targets on the X4 Pro simulator (480 x 800)."""
import argparse
from pathlib import Path

from simulator_smoke import run


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    # Centers of the theme's drawn rows, with default built-in UI fonts.
    # Lyra 3 Covers puts Settings on the second menu page.
    centers = [(747, 641), (706, 562), (404, 620), (730, 620)]
    for theme, (settings_y, bdebooks_y) in enumerate(centers):
        script = (
            "0:WAIT:Entering activity: Home;400:UP;800:SHOT:{shot};"
            f"1100:TAP:240,{settings_y};1100:WAIT:Entering activity: Settings;"
            "500:BACK;500:WAIT:Entering activity: Home;400:DOWN;"
            f"900:TAP:240,{bdebooks_y};900:WAIT:Entering activity: BDEBooks;500:QUIT"
        )
        run(args.binary.resolve(), root, f"touch-theme-{theme}", script, [],
            settings={"pluginsEnabled": 1, "uiTheme": theme})
    print("All Home touch checks passed.", flush=True)


if __name__ == "__main__":
    main()
