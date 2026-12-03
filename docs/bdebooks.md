# BDEBooks connector

This downstream feature adds Home → BDEBooks → English genres → popular EPUBs.
The user selected on-device HTML parsing without a companion server. The genre
names are English catalog metadata, independent of the reader's UI language.
The 35 top-level genres are a built-in snapshot; neither search nor PDF downloads
are included. This is a dedicated connector, not a general web browser.

## Website contract

Observed on 2026-12-02:

- [Genre index](https://bdebooks.com/en/book-genres/): the `genre-group-*` jump
  links identify the broad genres. `BdeBooksParser.cpp` stores their slugs.
- [Popular fantasy](https://bdebooks.com/en/genres/fantasy-fiction-ebooks/?_sort_by=popularity):
  `ul.grid-books` contains `li.fl-item` rows, with `a.book-title`, `.book-author`,
  and nested `.fl-chip--epub` badges. Only EPUB rows are retained, in site order.
  Sorted pagination uses `_paged`, not `page`; the parser follows `rel=next/prev`
  links and requires the same genre and popularity sort.
- [Dracula](https://bdebooks.com/en/books/dracula-by-bram-stoker/): the EPUB
  `form[method=post][data-bde-format=epub]` contains a `go=download.<asset-id>`
  button. POST to the book page returns 303 with an HTTPS `/dl/` URL. Downloads
  use the existing streaming downloader after resolving that redirect.

There is no assumed JSON or OPDS API. No login, cookies, JavaScript execution,
or challenge bypass is implemented. HTTP errors and unrecognized HTML offer
Retry/Back. A site markup or download-contract change may need a firmware fix.

## Ownership and resource budget

`BdeBooksActivity` owns its list, current URL, details, and reusable TLS session.
It uses `CatalogActivity` for Wi-Fi, progress, cancellation, sleep gating, and
network exit, and `DetailsActivity` for the retained-parent details view. It
adds no worker, framebuffer, persistent setting, SDK change, or dependency.

The C3 activity allocation is 7,480 bytes, including its existing UI base, the
5,384-byte eight-book window, and 808-byte details record. Each book has title
192, author 128, and path 256 byte buffers. The temporary parser is 2,684 bytes
on C3, allocated with `makeUniqueNoThrow`, checked, and released before opening
details or downloading. It uses a 2 KB tag buffer and skips oversized irrelevant
tags. The checked TLS client object is 452 bytes; its internal allocations and
the retained 3,976-byte details activity are additional. These object sizes were
read from the C3 build's debug information. The SD read buffer is 128 stack bytes.
Repaints use a row provider over existing storage and allocate no row containers.

Catalog and detail HTML stream to separate hidden SD files, each capped at
512 KB, instead of occupying RAM. Local eight-book windows reparse the cached
page; only crossing a site page makes another request. The small form response
is capped at 4 KB; URLs and other strings are bounded by parser/transport limits.
The existing TLS heap floors and font-cache release are used before networking.
Free heap and largest-block behavior still require C3 measurements.

The downloader writes a hidden staging file. Before publication, the connector
checks the first uncompressed `mimetype` entry, ZIP directory, and presence of
a bounded `META-INF/container.xml`. These are basic format checks, not full
EPUB conformance validation. The HAL replaces the destination with recovery
support, then the book cache and Library index are invalidated. Failure or
cancellation removes staging output; an invalid response keeps an existing copy.
Leaving the activity removes HTML/staging files and uses the shared catalog
Wi-Fi shutdown/restart behavior.

## Verification

Host regression target: `BdeBooksTest` in the repository CMake suite.
It covers arbitrary input chunks, nested badges, filtering/order, eight-book
windows, pager validation, comments/raw scripts, large tags, UTF-8 boundaries,
truncation/challenge pages, and EPUB form selection.

With a compatible crosspoint-simulator build:

```sh
python3 test/bdebooks/simulator_smoke.py \
  --binary .pio/build/simulator/program \
  --output .artifacts/bdebooks-smoke
```

Use a new output directory. The script creates isolated SD cards, HTTP fixtures,
and a tiny EPUB, then saves logs and screenshots. It tests paging in both
directions, details/download/return, details Back, error Retry, and invalid EPUB
replacement. It also checks Settings and BDEBooks navigation with Plugins
enabled in all four list themes, including Home menus that need another page.
It also enters the catalog with all four saved reader-orientation settings.
Menus normally use portrait orientation; this does not prove rotated-panel or
touch-device behavior. Simulator heap figures do not model ESP32 memory limits.

With an X4 Pro simulator, `test/bdebooks/simulator_touch.py --binary <program>
--output <new-directory>` checks row taps on all four list themes, including
Settings on a second Home menu page. The host HTTP shim delivers each response
in one callback; it does not reproduce physical button release during a slow
transfer, so mid-transfer cancellation remains a device check.

On hardware, verify Home and return selection with plugins both enabled and
disabled; genres, multi-page browsing, details, Download, Back cancellation,
Retry after Wi-Fi failure, Library discovery, and opening the downloaded book.
Repeat with remapped buttons and all four reading orientations, checking that
returning from the reader restores usable menus. On a touch board, also test
row taps, scrolling, header Back, and download cancellation. Check repeated
genre/detail/download cycles with SD fonts: record internal free heap and largest
blocks, keep more than 50 KB free, and confirm no downward trend after cleanup.
Confirm interrupted transfers leave no visible partial book and redownloading
the same asset invalidates only that book's cache. Hardware checks remain with
the device owner before publication.
