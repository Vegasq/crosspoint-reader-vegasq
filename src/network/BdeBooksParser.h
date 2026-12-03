#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace bdebooks {
constexpr size_t PAGE_SIZE = 8;
struct Genre {
  const char* title;
  const char* slug;
};
extern const Genre GENRES[];
extern const size_t GENRE_COUNT;

struct Book {
  char title[192]{};
  char author[128]{};
  char path[256]{};
};
struct Page {
  std::array<Book, PAGE_SIZE> books{};
  size_t count = 0;
  size_t total = 0;
  char previous[384]{};
  char next[384]{};
};
struct Details {
  char action[40]{};
  char description[768]{};
};

bool bookPath(std::string_view path);
bool pagePath(std::string_view path, std::string_view genreSlug);
bool downloadUrl(std::string_view url);

// Fixed-memory HTML tokenizer. The caller streams bytes and owns the result;
// only one eight-book window is retained, irrespective of response size.
class Parser {
 public:
  explicit Parser(Page& page, size_t offset = 0);
  explicit Parser(Details& details);
  void feed(const char* data, size_t length);
  bool finish();

 private:
  enum class Lex { TEXT, TAG, COMMENT };
  enum class Capture { NONE, TITLE, AUTHOR };
  Page* page = nullptr;
  Details* details = nullptr;
  size_t offset = 0;
  Lex lex = Lex::TEXT;
  Capture capture = Capture::NONE;
  char tag[2048]{};
  size_t tagLength = 0;
  char quote = 0;
  char rawTag[8]{};
  unsigned commentDashes = 0;
  bool tagOverflow = false;
  bool invalid = false;
  bool gridSeen = false;
  bool gridClosed = false;
  unsigned gridDepth = 0;
  unsigned itemDepth = 0;
  bool epub = false;
  bool epubForm = false;
  Book current;
  size_t textLength = 0;
  void consumeTag();
  void finishItem();
  void finishText();
};
}  // namespace bdebooks
