#include "BdeBooksActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>
#include <ZipFile.h>
#include <strings.h>

#include <cstring>

#include "MappedInputManager.h"
#include "activities/util/DetailsActivity.h"
#include "components/CatalogScreens.h"
#include "util/BookCacheUtils.h"
#include "util/PluginHttp.h"
#include "util/StringUtils.h"

namespace fui = freeink::ui;
namespace {
constexpr char ORIGIN[] = "https://bdebooks.com";
constexpr char PAGE_FILE[] = "/.bdebooks-page.html";
constexpr char DETAILS_FILE[] = "/.bdebooks-details.html";
constexpr char DOWNLOAD_FILE[] = "/.bdebooks-download";
constexpr char BOOK_DIR[] = "/Books/BDEBooks";
constexpr size_t MAX_HTML = 512 * 1024;

bool validEpub(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("BDE", path, file)) return false;
  // EPUB requires the uncompressed mimetype member first, with no extra field.
  uint8_t header[38];
  char mime[20];
  const bool valid = file.read(header, sizeof(header)) == sizeof(header) && std::memcmp(header, "PK\003\004", 4) == 0 &&
                     header[8] == 0 && header[9] == 0 && header[26] == 8 && header[27] == 0 && header[28] == 0 &&
                     header[29] == 0 && std::memcmp(header + 30, "mimetype", 8) == 0 &&
                     file.read(mime, sizeof(mime)) == sizeof(mime) &&
                     std::memcmp(mime, "application/epub+zip", sizeof(mime)) == 0;
  file.close();
  if (!valid) return false;
  ZipFile zip(path);
  size_t size = 0;
  return zip.getInflatedFileSize("mimetype", &size) && size == sizeof(mime) &&
         zip.getInflatedFileSize("META-INF/container.xml", &size) && size > 0 && size <= 64 * 1024;
}
}  // namespace

BdeBooksActivity::BdeBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : CatalogActivity("BDEBooks", renderer, mappedInput) {}
BdeBooksActivity::~BdeBooksActivity() = default;

void BdeBooksActivity::onEnter() {
  CatalogActivity::onEnter();
  showGenres();
}
void BdeBooksActivity::onExit() {
  session.reset();
  Storage.remove(PAGE_FILE);
  Storage.remove(DETAILS_FILE);
  Storage.remove(DOWNLOAD_FILE);
  Storage.remove("/.bdebooks-download.part");
  CatalogActivity::onExit();
}
void BdeBooksActivity::showGenres() {
  session.reset();
  {
    RenderLock lock;
    closeRouting();
    nav = {};
    nav.selected = genre < 0 ? 0 : genre;
    genre = -1;
    state = State::LIST_PICKER;
  }
  requestUpdate();
}
void BdeBooksActivity::showBooks(bool resetSelection) {
  {
    RenderLock lock;
    closeRouting();
    if (resetSelection) nav = {};
    state = State::BROWSING;
  }
  requestUpdate();
}
void BdeBooksActivity::onBackButton() {
  if (state == State::LIST_PICKER) {
    onGoHome(HomeMenuItem::BDEBOOKS);
    return;
  }
  if (state == State::DONE || (state == State::ERROR && operation != Operation::PAGE)) {
    showBooks(false);
    return;
  }
  showGenres();
}
void BdeBooksActivity::wifiSelectionCancelled() { showGenres(); }
bool BdeBooksActivity::handleCustomInput() {
  if (state == State::DONE) {
    int x = 0, y = 0;
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
      showBooks(false);
      return true;
    }
  }
  return CatalogActivity::handleCustomInput();
}
void BdeBooksActivity::startBrowse() {
  switch (operation) {
    case Operation::PAGE:
      loadPage();
      break;
    case Operation::DETAILS:
      openDetails();
      break;
    case Operation::DOWNLOAD:
      downloadBook();
      break;
  }
}
bool BdeBooksActivity::prepareSession() {
  if (session) return true;
  if (auto* fonts = renderer.getFontCacheManager()) fonts->releaseSdFontCaches();
  if (ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP ||
      ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC) {
    LOG_ERR("BDE", "Insufficient TLS heap: %u free, %u largest", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    fail(StrId::STR_MEMORY_ERROR);
    return false;
  }
  session = makeUniqueNoThrow<freeink::SecureHttpClient>();
  if (!session) {
    LOG_ERR("BDE", "OOM: TLS client (%u bytes)", unsigned(sizeof(freeink::SecureHttpClient)));
    fail(StrId::STR_MEMORY_ERROR);
    return false;
  }
  return true;
}
bool BdeBooksActivity::fetchHtml(const std::string& url, const char* path) {
  if (!prepareSession()) return false;
  const int status = pluginhttp::requestToFile(session.get(), url, "GET", "", {}, path, MAX_HTML);
  if (status == 200) return true;
  LOG_ERR("BDE", "HTML request failed: HTTP %d", status);
  fail(StrId::STR_FETCH_FEED_FAILED, "HTTP " + std::to_string(status));
  return false;
}
bool BdeBooksActivity::parseFile(const char* path, bdebooks::Parser& parser) {
  HalFile file;
  if (!Storage.openFileForRead("BDE", path, file)) return false;
  char bytes[128];
  bool complete = true;
  while (file.available()) {
    const int count = file.read(bytes, sizeof(bytes));
    if (count <= 0) {
      complete = false;
      break;
    }
    parser.feed(bytes, count);
    delay(1);
  }
  file.close();
  return complete && parser.finish();
}
bool BdeBooksActivity::readPage() {
  auto parser = makeUniqueNoThrow<bdebooks::Parser>(page, offset);
  if (!parser) {
    LOG_ERR("BDE", "OOM: HTML parser (%u bytes)", unsigned(sizeof(bdebooks::Parser)));
    fail(StrId::STR_MEMORY_ERROR);
    return false;
  }
  if (!parseFile(PAGE_FILE, *parser) ||
      (page.next[0] && !bdebooks::pagePath(page.next, bdebooks::GENRES[genre].slug)) ||
      (page.previous[0] && !bdebooks::pagePath(page.previous, bdebooks::GENRES[genre].slug))) {
    LOG_ERR("BDE", "Unrecognized catalog HTML or pagination");
    fail(StrId::STR_BDEBOOKS_CHANGED);
    return false;
  }
  return true;
}
void BdeBooksActivity::loadPage() {
  beginLoading();
  requestUpdateAndWait();
  if (!fetchHtml(pageUrl, PAGE_FILE) || !readPage()) return;
  if (lastWindow) {
    offset = page.total ? ((page.total - 1) / bdebooks::PAGE_SIZE) * bdebooks::PAGE_SIZE : 0;
    if (!readPage()) return;
    lastWindow = false;
  }
  showBooks(true);
}
bool BdeBooksActivity::previousVisible() const { return offset > 0 || page.previous[0]; }
bool BdeBooksActivity::nextVisible() const { return offset + page.count < page.total || page.next[0]; }
int BdeBooksActivity::listCount() const {
  if (state == State::LIST_PICKER) return bdebooks::GENRE_COUNT;
  if (state == State::BROWSING) return page.count + previousVisible() + nextVisible();
  return 0;
}
void BdeBooksActivity::activateIndex(int index) {
  app.clearTapFlash();
  if (state == State::DONE) {
    showBooks(false);
    return;
  }
  if (index < 0 || index >= listCount()) return;
  if (state == State::LIST_PICKER) {
    genre = index;
    offset = 0;
    lastWindow = false;
    pageUrl = std::string(ORIGIN) + "/en/genres/" + bdebooks::GENRES[genre].slug + "/?_sort_by=popularity";
    operation = Operation::PAGE;
    checkAndConnectWifi();
    return;
  }
  const bool previous = previousVisible() && index == 0;
  const bool next = nextVisible() && index == listCount() - 1;
  if (previous || next) {
    operation = Operation::PAGE;
    const bool local = previous ? offset > 0 : offset + page.count < page.total;
    if (local) {
      beginLoading();
      requestUpdateAndWait();
      offset = previous ? offset - bdebooks::PAGE_SIZE : offset + bdebooks::PAGE_SIZE;
      if (readPage()) showBooks(true);
    } else {
      pageUrl = std::string(ORIGIN) + (previous ? page.previous : page.next);
      offset = 0;
      lastWindow = previous;
      checkAndConnectWifi();
    }
    return;
  }
  selectedBook = index - previousVisible();
  operation = Operation::DETAILS;
  checkAndConnectWifi();
}
void BdeBooksActivity::openDetails() {
  beginLoading();
  requestUpdateAndWait();
  const auto& book = page.books[selectedBook];
  if (!fetchHtml(std::string(ORIGIN) + book.path, DETAILS_FILE)) return;
  auto parser = makeUniqueNoThrow<bdebooks::Parser>(details);
  if (!parser) {
    LOG_ERR("BDE", "OOM: HTML parser (%u bytes)", unsigned(sizeof(bdebooks::Parser)));
    fail(StrId::STR_MEMORY_ERROR);
    return;
  }
  const bool parsed = parseFile(DETAILS_FILE, *parser);
  parser.reset();
  Storage.remove(DETAILS_FILE);
  if (!parsed) {
    LOG_ERR("BDE", "Missing EPUB form");
    fail(StrId::STR_BDEBOOKS_CHANGED);
    return;
  }
  DetailsSpec spec;
  spec.header = spec.source = tr(STR_BDEBOOKS);
  spec.title = book.title;
  spec.author = book.author;
  spec.metadata = "EPUB";
  spec.description = details.description;
  spec.actionLabel = tr(STR_DOWNLOAD);
  auto child = makeUniqueNoThrow<DetailsActivity>(renderer, mappedInput, std::move(spec));
  if (!child) {
    LOG_ERR("BDE", "OOM: details activity (%u bytes)", unsigned(sizeof(DetailsActivity)));
    fail(StrId::STR_MEMORY_ERROR);
    return;
  }
  showBooks(false);
  startActivityForResult(std::move(child), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    operation = Operation::DOWNLOAD;
    checkAndConnectWifi();
  });
}
void BdeBooksActivity::downloadBook() {
  beginLoading();
  requestUpdateAndWait();
  if (!prepareSession()) return;
  const auto& book = page.books[selectedBook];
  std::string url;
  int status;
  {
    String response;
    pluginhttp::Headers headers;
    status =
        pluginhttp::request(session.get(), std::string(ORIGIN) + book.path, "POST", std::string("go=") + details.action,
                            {{"Content-Type", "application/x-www-form-urlencoded"}}, response, 4096, &headers);
    for (const auto& header : headers)
      if (strcasecmp(header.first.c_str(), "Location") == 0) url = header.second;
  }
  session.reset();
  if (status != 303 || !bdebooks::downloadUrl(url)) {
    LOG_ERR("BDE", "Download redirect rejected: HTTP %d", status);
    fail(StrId::STR_DOWNLOAD_FAILED, "HTTP " + std::to_string(status));
    return;
  }
  beginDownload(book.title);
  auto result = downloadFile(url, DOWNLOAD_FILE);
  std::string error;
  if (result == HttpDownloader::OK) {
    if (!validEpub(DOWNLOAD_FILE)) {
      LOG_ERR("BDE", "Response is not an EPUB");
      result = HttpDownloader::FILE_ERROR;
      error = tr(STR_BDEBOOKS_INVALID_EPUB);
    } else {
      const std::string filename =
          std::string(details.action + 9) + " - " + StringUtils::sanitizeFilename(book.title, 100) + ".epub";
      const std::string destination = std::string(BOOK_DIR) + "/" + filename;
      if (!Storage.ensureDirectoryExists(BOOK_DIR) || !Storage.replaceFile(DOWNLOAD_FILE, destination.c_str())) {
        LOG_ERR("BDE", "Cannot publish EPUB");
        result = HttpDownloader::FILE_ERROR;
      } else {
        clearBookCache(destination);
        library::markLibraryIndexDirty();
      }
    }
  } else if (lastDownloadStatus)
    error = "HTTP " + std::to_string(lastDownloadStatus);
  Storage.remove(DOWNLOAD_FILE);
  finishDownload(result, error);
}
void BdeBooksActivity::downloadFinished(bool cancelled) {
  if (cancelled) {
    showBooks(false);
    return;
  }
  state = State::DONE;
  requestUpdate();
}
void BdeBooksActivity::provideRow(void* context, uint16_t index, fui::ListItem& item) {
  const auto& self = *static_cast<BdeBooksActivity*>(context);
  item = {};
  item.actionValue = index;
  if (self.state == State::LIST_PICKER) {
    item.label = bdebooks::GENRES[index].title;
    item.value = ">";
    return;
  }
  if (self.previousVisible() && index == 0) {
    item.label = tr(STR_PREV_PAGE);
    return;
  }
  if (self.nextVisible() && index == self.listCount() - 1) {
    item.label = tr(STR_NEXT_PAGE);
    return;
  }
  const auto& book = self.page.books[index - self.previousVisible()];
  item.label = book.title;
  item.subtitle = book.author;
}
void BdeBooksActivity::buildScreen(UiScreen& screen) {
  screenHeader(screen, genre < 0 ? tr(STR_BDEBOOKS) : bdebooks::GENRES[genre].title);
  if (buildStatusScreen(screen, true, true)) return;
  if (state == State::DONE) {
    catalogCenteredBlock(screen, {{tr(STR_DOWNLOAD_COMPLETE), true}, {BOOK_DIR}});
    return;
  }
  if (state == State::BROWSING) {
    screen.target().text(screen.takeTop(screen.target().lineHeight(screen.theme().smallText.font)),
                         tr(STR_BDEBOOKS_POPULAR), screen.theme().smallText);
    if (page.count == 0)
      screen.target().text(screen.takeTop(screen.target().lineHeight(screen.theme().bodyText.font) * 2),
                           tr(STR_BDEBOOKS_EMPTY), screen.theme().bodyText);
  }
  fui::ListProps props;
  props.count = listCount();
  props.rowProvider = &BdeBooksActivity::provideRow;
  props.rowProviderCtx = this;
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.subtitleText = screen.theme().smallText;
  syncListViewport(screen, props);
  screen.list(props);
}
