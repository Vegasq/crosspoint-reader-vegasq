#!/usr/bin/env python3
"""Exercise the BDEBooks UI with deterministic HTTP, using a built simulator."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import zipfile

ORIGIN = "https://bdebooks.com"
GENRE = "/en/genres/read-action-adventure-online/?_sort_by=popularity"
BOOK = "/en/books/dracula-by-bram-stoker/"
OPEN = (
    "0:WAIT:Entering activity: Home;400:DOWN;700:DOWN;1000:ENTER;"
    "1000:WAIT:Entering activity: BDEBooks;400:ENTER;"
    "400:WAIT:Entering activity: WifiSelection;900:ENTER;"
    "900:WAIT:Exiting activity: WifiSelection;"
)


def catalog(first, last, previous=False, next_page=False):
    rows = ["<ul class='grid-books fl-grid'>"]
    for number in range(first, last + 1):
        title = "Dracula" if number == 1 else f"Catalog Book {number:02}"
        rows.append(
            f"<li class='fl-item'><article><a class='book-title' href='{BOOK}'>{title}</a>"
            "<div class='book-author'>Bram Stoker</div></article><ul>"
            "<li class='fl-chip fl-chip--epub'>EPUB</li></ul></li>"
        )
    rows.append("</ul><nav class='fl-pager'>")
    if previous:
        rows.append(f"<a rel='prev' href='{GENRE}'>Previous</a>")
    if next_page:
        rows.append(f"<a rel='next' href='{GENRE}&amp;_paged=2'>Next</a>")
    rows.append("</nav>")
    return "".join(rows)


def run(binary, root, name, script, routes, orientation=0, existing=False, settings=None):
    case = root / name
    sd = case / "sd"
    (sd / ".crosspoint").mkdir(parents=True, exist_ok=True)
    configuration = {
        "pluginsEnabled": 0, "pluginHubPromptHidden": 1, "orientation": orientation,
    }
    configuration.update(settings or {})
    (sd / ".crosspoint/settings.json").write_text(json.dumps(configuration))
    destination = sd / "Books/BDEBooks/128249 - Dracula.epub"
    if existing:
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(b"previous copy")
    route_file = case / "routes.json"
    route_file.write_text(json.dumps({"unmatched": "fail", "routes": routes}))
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", CROSSPOINT_SIM_SCREEN_TEXT="1",
               CROSSPOINT_SIM_SD=str(sd), CROSSPOINT_SIM_HTTP_ROUTES=str(route_file),
               CROSSPOINT_SIM_INPUT_SCRIPT=script.replace("{shot}", str(case / "screen.bmp")))
    result = subprocess.run([str(binary)], env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=70)
    log = result.stdout.decode(errors="replace")
    (case / "run.log").write_text(log)
    assert result.returncode == 0, f"{name}: exit {result.returncode}; see {case / 'run.log'}"
    assert "mock route unmatched" not in log.lower(), name
    print(f"PASS {name}", flush=True)
    return log, destination


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, default=Path(".pio/build/simulator/program"))
    parser.add_argument("--output", type=Path, required=True, help="New directory for isolated SD cards and logs")
    args = parser.parse_args()
    binary, root = args.binary.resolve(), args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    epub = root / "fixture.epub"
    with zipfile.ZipFile(epub, "w") as archive:
        archive.writestr("mimetype", "application/epub+zip", compress_type=zipfile.ZIP_STORED)
        archive.writestr("META-INF/container.xml", '<?xml version="1.0"?><container version="1.0" '
                        'xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>'
                        '<rootfile full-path="book.opf" media-type="application/oebps-package+xml"/>'
                        '</rootfiles></container>')
        archive.writestr("book.opf", '<package xmlns="http://www.idpf.org/2007/opf" version="2.0" '
                        'unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/">'
                        '<dc:identifier id="id">test</dc:identifier><dc:title>Dracula</dc:title>'
                        '<dc:language>en</dc:language></metadata><manifest><item id="text" '
                        'href="text.xhtml" media-type="application/xhtml+xml"/></manifest>'
                        '<spine><itemref idref="text"/></spine></package>')
        archive.writestr("text.xhtml", '<html xmlns="http://www.w3.org/1999/xhtml"><head>'
                        '<title>Fixture</title></head><body><p>Simulator fixture.</p></body></html>')
    routes = [
        {"method": "GET", "url": ORIGIN + GENRE, "body": catalog(1, 18, next_page=True)},
        {"method": "GET", "url": ORIGIN + GENRE + "&_paged=2", "body": catalog(19, 20, previous=True)},
        {"method": "GET", "url": ORIGIN + BOOK, "body": '<meta name="description" content="A classic novel.">'
         '<form method="post" data-bde-format="epub"><button name="go" value="download.128249">EPUB</button></form>'},
        {"method": "POST", "url": ORIGIN + BOOK, "status": 303,
         "headers": {"Location": ORIGIN + "/dl/v1/fixture.epub"}, "body": ""},
        {"method": "GET", "url": ORIGIN + "/dl/v1/fixture.epub", "body_file": str(epub)},
    ]
    for orientation in range(4):
        script = OPEN + "0:WAIT:SCREEN:.*EPUBs by popularity;500:SHOT:{shot};700:QUIT"
        log, _ = run(binary, root, f"orientation-{orientation}", script, routes, orientation)
        assert "Dracula" in log
    for theme in range(4):
        script = (
            "0:WAIT:Entering activity: Home;400:UP;800:SHOT:{shot};1100:ENTER;"
            "1100:WAIT:Entering activity: Settings;300:BACK;"
            "300:WAIT:Entering activity: Home;300:UP;600:UP;900:ENTER;"
            "900:WAIT:Entering activity: BDEBooks;300:QUIT"
        )
        run(binary, root, f"home-theme-{theme}", script, routes,
            settings={"pluginsEnabled": 1, "uiTheme": theme})
    details_back = OPEN + (
        "0:WAIT:SCREEN:.*Dracula;300:ENTER;300:WAIT:Entering activity: Details;"
        "500:BACK;500:WAIT:SCREEN:.*EPUBs by popularity;400:QUIT"
    )
    run(binary, root, "details-back", details_back, routes)
    paging = OPEN + (
        "0:WAIT:SCREEN:.*Dracula;300:UP;600:ENTER;600:WAIT:SCREEN:.*Catalog Book 09;"
        "300:UP;600:ENTER;600:WAIT:SCREEN:.*Catalog Book 17;"
        "300:UP;600:ENTER;600:WAIT:SCREEN:.*Catalog Book 19;"
        "300:ENTER;300:WAIT:SCREEN:.*Catalog Book 17;500:SHOT:{shot};700:QUIT"
    )
    run(binary, root, "paging", paging, routes)
    download = OPEN + (
        "0:WAIT:SCREEN:.*Dracula;300:ENTER;300:WAIT:Entering activity: Details;"
        "600:SHOT:{shot};900:ENTER;900:WAIT:SCREEN:.*Download complete;300:ENTER;"
        "300:WAIT:SCREEN:.*EPUBs by popularity;500:QUIT"
    )
    _, destination = run(binary, root, "download", download, routes)
    assert hashlib.sha256(destination.read_bytes()).digest() == hashlib.sha256(epub.read_bytes()).digest()
    bad_routes = routes[:-1] + [{"method": "GET", "url": ORIGIN + "/dl/v1/fixture.epub",
                                "body": "<html>Service unavailable</html>"}]
    invalid = download[:download.index("900:WAIT:SCREEN:.*Download complete")] + (
        "900:WAIT:SCREEN:.*valid EPUB;300:BACK;300:WAIT:SCREEN:.*EPUBs by popularity;500:QUIT"
    )
    _, destination = run(binary, root, "invalid-epub", invalid, bad_routes, existing=True)
    assert destination.read_bytes() == b"previous copy"
    assert not (destination.parents[2] / ".bdebooks-download").exists()
    error = OPEN + ("0:WAIT:SCREEN:.*HTTP 403;300:ENTER;300:WAIT:HTML request failed;"
                    "300:BACK;300:WAIT:SCREEN:.*BDEBooks;500:SHOT:{shot};700:QUIT")
    log, _ = run(binary, root, "http-error", error,
        [{"url": ORIGIN + GENRE, "status": 403, "body": "Blocked"}])
    assert len(re.findall(r"^\[\d+\] \[ERR\] \[BDE\] HTML request failed", log, re.MULTILINE)) == 2
    print("All BDEBooks simulator checks passed.", flush=True)


if __name__ == "__main__":
    main()
