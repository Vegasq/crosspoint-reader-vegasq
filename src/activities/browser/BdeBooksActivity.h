#pragma once

#include "activities/CatalogActivity.h"
#include "network/BdeBooksParser.h"

namespace freeink {
class SecureHttpClient;
}

class BdeBooksActivity final : public CatalogActivity {
 public:
  BdeBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  ~BdeBooksActivity() override;
  void onEnter() override;
  void onExit() override;

 private:
  enum class Operation { PAGE, DETAILS, DOWNLOAD };
  Operation operation = Operation::PAGE;
  int genre = -1;
  size_t offset = 0;
  size_t selectedBook = 0;
  bool lastWindow = false;
  std::string pageUrl;
  bdebooks::Page page;
  bdebooks::Details details;
  std::unique_ptr<freeink::SecureHttpClient> session;

  void startBrowse() override;
  bool hasSearch() const override { return false; }
  void performSearch(const std::string&) override {}
  void downloadFinished(bool cancelled) override;
  void wifiSelectionCancelled() override;
  bool handleCustomInput() override;
  void onBackButton() override;
  int listCount() const override;
  void activateIndex(int index) override;
  void buildScreen(UiScreen& screen) override;
  static void provideRow(void* context, uint16_t index, freeink::ui::ListItem& item);
  bool previousVisible() const;
  bool nextVisible() const;
  void showGenres();
  void showBooks(bool resetSelection);
  bool prepareSession();
  bool fetchHtml(const std::string& url, const char* path);
  bool parseFile(const char* path, bdebooks::Parser& parser);
  bool readPage();
  void loadPage();
  void openDetails();
  void downloadBook();
};
