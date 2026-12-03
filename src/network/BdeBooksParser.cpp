#include "BdeBooksParser.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace bdebooks {
const Genre GENRES[] = {{"Adventure", "read-action-adventure-online"},
                        {"Arts", "read-arts-design-books-online"},
                        {"Biography", "biography-memoir-books-online"},
                        {"Business", "business-money-reads"},
                        {"Children's Books", "read-childrens-books-online"},
                        {"Christian", "christian-books"},
                        {"Classics", "read-classic-literature-online"},
                        {"Comics", "comics"},
                        {"Cookbooks", "read-cookbooks-online"},
                        {"Crime", "read-crime-fiction-books"},
                        {"Education", "e-education"},
                        {"Fantasy", "fantasy-fiction-ebooks"},
                        {"Health", "e-health-fitness-ebooks"},
                        {"Historical Fiction", "e-historical-fiction-ebooks"},
                        {"History", "read-history-books-online"},
                        {"Horror", "read-horror-novels-online"},
                        {"LGBTQ Fiction", "lgbtq-fiction-reads"},
                        {"Literature", "read-literary-fiction-online"},
                        {"Mystery", "e-mystery-detective-ebooks"},
                        {"Philosophy", "philosophy-reads"},
                        {"Poetry", "poetry"},
                        {"Politics", "read-politics-books-online"},
                        {"Psychology", "e-psychology-ebooks"},
                        {"Religion", "e-religion-ebooks"},
                        {"Romance", "romance-reads"},
                        {"Science", "science-technology-genre"},
                        {"Science Fiction", "e-science-fiction-ebooks"},
                        {"Self Help", "read-self-help-guides-online"},
                        {"Short Stories", "short-stories-genre"},
                        {"Thriller", "read-thriller-books-online"},
                        {"Travel", "travel-reads"},
                        {"True Crime", "e-true-crime"},
                        {"Westerns", "western-stories"},
                        {"Women's Fiction", "womens-fiction-reads"},
                        {"Young Adult", "read-young-adult-novels-online"}};
const size_t GENRE_COUNT = sizeof(GENRES) / sizeof(GENRES[0]);

namespace {
bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
bool starts(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }
bool digits(std::string_view s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
bool token(std::string_view list, std::string_view wanted) {
  while (!list.empty()) {
    while (!list.empty() && space(list.front())) list.remove_prefix(1);
    const auto end = list.find_first_of(" \t\n\r\f");
    if (list.substr(0, end) == wanted) return true;
    if (end == list.npos) break;
    list.remove_prefix(end);
  }
  return false;
}
std::string_view attr(std::string_view tag, std::string_view name) {
  auto pos = tag.find_first_of(" \t\r\n\f");
  if (pos == tag.npos) return {};
  tag.remove_prefix(pos);
  while (!tag.empty()) {
    while (!tag.empty() && (space(tag.front()) || tag.front() == '/')) tag.remove_prefix(1);
    pos = tag.find_first_of("= \t\r\n\f");
    const auto key = tag.substr(0, pos);
    if (pos == tag.npos) return {};
    tag.remove_prefix(pos);
    while (!tag.empty() && space(tag.front())) tag.remove_prefix(1);
    if (tag.empty() || tag.front() != '=') continue;
    tag.remove_prefix(1);
    while (!tag.empty() && space(tag.front())) tag.remove_prefix(1);
    if (tag.empty()) return {};
    const char q = tag.front();
    const bool quoted = q == '\'' || q == '"';
    if (quoted) tag.remove_prefix(1);
    pos = quoted ? tag.find(q) : tag.find_first_of(" \t\r\n\f");
    const auto value = tag.substr(0, pos);
    if (key == name) return value;
    if (pos == tag.npos) return {};
    tag.remove_prefix(pos + (quoted ? 1 : 0));
  }
  return {};
}

// Decoding never expands beyond the source byte count. Unknown named entities
// remain literal; invalid numeric scalars become the replacement character.
void decode(char* out, size_t capacity, std::string_view in) {
  size_t used = 0;
  for (size_t i = 0; i < in.size() && used + 1 < capacity;) {
    uint32_t code = 0;
    size_t consumed = 0;
    if (in[i] == '&') {
      const auto end = in.find(';', i + 1);
      if (end != in.npos && end - i <= 16) {
        const auto entity = in.substr(i + 1, end - i - 1);
        struct Entity {
          const char* name;
          uint32_t code;
        };
        static constexpr Entity ENTITIES[] = {
            {"amp", 38},       {"quot", 34},      {"apos", 39},      {"lt", 60},        {"gt", 62},
            {"nbsp", 32},      {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019},
            {"ldquo", 0x201c}, {"rdquo", 0x201d}, {"hellip", 0x2026}};
        for (const auto& e : ENTITIES)
          if (entity == e.name) code = e.code;
        if (starts(entity, "#")) {
          size_t p = 1;
          const bool hex = p < entity.size() && (entity[p] == 'x' || entity[p] == 'X');
          if (hex) ++p;
          const size_t first = p;
          for (; p < entity.size(); ++p) {
            const char c = entity[p];
            const unsigned d = c >= '0' && c <= '9'          ? c - '0'
                               : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10
                               : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                             : 99;
            if (d >= (hex ? 16u : 10u) || code > 0x10ffff) break;
            code = code * (hex ? 16 : 10) + d;
          }
          if (p != entity.size() || p == first)
            code = 0;
          else if (code < 32 || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            code = 0xfffd;
        }
        if (code) consumed = end - i + 1;
      }
    }
    if (!consumed) {
      const unsigned char c = in[i];
      size_t bytes = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
      if (i + bytes > in.size() || used + bytes >= capacity) break;
      if (space(c)) {
        if (used && out[used - 1] != ' ') out[used++] = ' ';
      } else if (c >= 32) {
        for (size_t n = 0; n < bytes; ++n) out[used++] = in[i + n];
      }
      i += bytes;
      continue;
    }
    const size_t bytes = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    if (used + bytes >= capacity) break;
    if (bytes == 1)
      out[used++] = static_cast<char>(code);
    else {
      out[used++] = static_cast<char>((bytes == 2 ? 0xc0 : bytes == 3 ? 0xe0 : 0xf0) | (code >> (6 * (bytes - 1))));
      for (size_t n = bytes - 1; n > 0; --n) out[used++] = static_cast<char>(0x80 | ((code >> (6 * (n - 1))) & 0x3f));
    }
    i += consumed;
  }
  while (used && out[used - 1] == ' ') --used;
  out[used] = 0;
}
bool copyPath(char* out, size_t capacity, std::string_view value) {
  constexpr std::string_view ORIGIN = "https://bdebooks.com";
  if (starts(value, ORIGIN)) value.remove_prefix(ORIGIN.size());
  if (value.size() >= capacity) return false;
  decode(out, capacity, value);
  return out[0] == '/' && out[1] != '/';
}
}  // namespace

bool bookPath(std::string_view path) {
  constexpr std::string_view PREFIX = "/en/books/";
  if (!starts(path, PREFIX) || path.back() != '/') return false;
  path = path.substr(PREFIX.size(), path.size() - PREFIX.size() - 1);
  return !path.empty() && std::all_of(path.begin(), path.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
  });
}
bool pagePath(std::string_view path, std::string_view genreSlug) {
  constexpr std::string_view PREFIX = "/en/genres/";
  if (!starts(path, PREFIX)) return false;
  path.remove_prefix(PREFIX.size());
  if (!starts(path, genreSlug)) return false;
  path.remove_prefix(genreSlug.size());
  constexpr std::string_view QUERY = "/?_sort_by=popularity";
  if (!starts(path, QUERY)) return false;
  path.remove_prefix(QUERY.size());
  return path.empty() || (starts(path, "&_paged=") && digits(path.substr(8)));
}
bool downloadUrl(std::string_view url) {
  if (!starts(url, "https://bdebooks.com/dl/") || url.size() > 2048) return false;
  return std::all_of(url.begin(), url.end(), [](unsigned char c) { return c > 32 && c < 127 && c != '\\'; });
}

Parser::Parser(Page& result, size_t start) : page(&result), offset(start) {
  page->count = page->total = 0;
  page->previous[0] = page->next[0] = 0;
}
Parser::Parser(Details& result) : details(&result) { details->action[0] = details->description[0] = 0; }

void Parser::feed(const char* data, size_t length) {
  for (size_t i = 0; i < length; ++i) {
    const char c = data[i];
    // Script/style content is raw text: quotes and fake tags inside it must
    // not affect the HTML tokenizer. Only its closing tag ends this mode.
    if (rawTag[0]) {
      if (c == '<') {
        lex = Lex::TAG;
        tagLength = 0;
      } else if (lex == Lex::TAG) {
        if (c == '>') {
          std::string_view closing(tag, tagLength);
          while (!closing.empty() && space(closing.back())) closing.remove_suffix(1);
          if (!closing.empty() && closing.front() == '/' && closing.substr(1) == rawTag) rawTag[0] = 0;
          lex = Lex::TEXT;
        } else if (tagLength + 1 < sizeof(tag))
          tag[tagLength++] = c;
      }
      continue;
    }
    switch (lex) {
      case Lex::COMMENT:
        if (c == '>' && commentDashes >= 2) lex = Lex::TEXT;
        commentDashes = c == '-' ? std::min(commentDashes + 1, 2u) : 0;
        break;
      case Lex::TEXT:
        if (c == '<') {
          lex = Lex::TAG;
          tagLength = 0;
          tagOverflow = false;
          quote = 0;
        } else if (!rawTag[0]) {
          switch (capture) {
            case Capture::NONE:
              break;
            case Capture::TITLE:
              if (textLength + 1 < sizeof(current.title)) current.title[textLength++] = c;
              break;
            case Capture::AUTHOR:
              if (textLength + 1 < sizeof(current.author)) current.author[textLength++] = c;
              break;
          }
        }
        break;
      case Lex::TAG:
        if (!quote && c == '>') {
          if (!tagOverflow) consumeTag();
          lex = Lex::TEXT;
        } else {
          if (!quote && (c == '"' || c == '\''))
            quote = c;
          else if (quote == c)
            quote = 0;
          if (tagLength + 1 < sizeof(tag))
            tag[tagLength++] = c;
          else
            tagOverflow = true;
          if (tagLength == 3 && std::string_view(tag, 3) == "!--") {
            lex = Lex::COMMENT;
            commentDashes = 0;
          }
        }
        break;
    }
  }
}
void Parser::finishText() {
  switch (capture) {
    case Capture::NONE:
      break;
    case Capture::TITLE:
      decode(current.title, sizeof(current.title), {current.title, textLength});
      break;
    case Capture::AUTHOR:
      decode(current.author, sizeof(current.author), {current.author, textLength});
      break;
  }
  capture = Capture::NONE;
  textLength = 0;
}
void Parser::finishItem() {
  finishText();
  if (!epub) return;
  if (!current.title[0] || !bookPath(current.path)) {
    invalid = true;
    return;
  }
  if (page->total >= offset && page->count < PAGE_SIZE) page->books[page->count++] = current;
  ++page->total;
}
void Parser::consumeTag() {
  std::string_view text(tag, tagLength);
  const bool closing = !text.empty() && text.front() == '/';
  if (closing) text.remove_prefix(1);
  const auto name = text.substr(0, text.find_first_of(" \t\r\n\f/"));
  if (rawTag[0]) {
    if (closing && name == rawTag) rawTag[0] = 0;
    return;
  }
  if (!closing && (name == "script" || name == "style")) {
    std::memcpy(rawTag, name.data(), name.size());
    rawTag[name.size()] = 0;
    return;
  }
  if (details) {
    if (name == "meta" && attr(text, "name") == "description")
      decode(details->description, sizeof(details->description), attr(text, "content"));
    if (name == "form")
      epubForm = !closing && attr(text, "method") == "post" && attr(text, "data-bde-format") == "epub";
    if (epubForm && !closing && name == "button" && attr(text, "name") == "go") {
      const auto value = attr(text, "value");
      if (starts(value, "download.") && digits(value.substr(9)) && value.size() < sizeof(details->action)) {
        std::memcpy(details->action, value.data(), value.size());
        details->action[value.size()] = 0;
      }
    }
    return;
  }
  const auto classes = attr(text, "class");
  if (name == "ul") {
    if (!closing && token(classes, "grid-books")) {
      gridSeen = true;
      gridDepth = 1;
    } else if (gridDepth) {
      if (closing) {
        if (--gridDepth == 0) gridClosed = true;
      } else
        ++gridDepth;
    }
  }
  if (gridDepth && name == "li") {
    if (!closing && !itemDepth && token(classes, "fl-item")) {
      current.title[0] = current.author[0] = current.path[0] = 0;
      itemDepth = 1;
      epub = false;
    } else if (itemDepth) {
      if (closing) {
        if (--itemDepth == 0) finishItem();
      } else
        ++itemDepth;
    }
    if (!closing && itemDepth && token(classes, "fl-chip--epub")) epub = true;
  }
  if (itemDepth) {
    if (closing && ((capture == Capture::TITLE && name == "a") || (capture == Capture::AUTHOR && name == "div")))
      finishText();
    if (!closing && name == "a" && token(classes, "book-title")) {
      if (!copyPath(current.path, sizeof(current.path), attr(text, "href"))) current.path[0] = 0;
      capture = Capture::TITLE;
      textLength = 0;
    }
    if (!closing && token(classes, "book-author")) {
      capture = Capture::AUTHOR;
      textLength = 0;
    }
  }
  if (!closing && name == "a" && gridClosed) {
    const auto rel = attr(text, "rel");
    if (token(rel, "next") && !copyPath(page->next, sizeof(page->next), attr(text, "href"))) invalid = true;
    if (token(rel, "prev") && !copyPath(page->previous, sizeof(page->previous), attr(text, "href"))) invalid = true;
  }
}
bool Parser::finish() {
  if (invalid || lex != Lex::TEXT || rawTag[0]) return false;
  return details ? details->action[0] != 0 : gridSeen && gridClosed && !itemDepth;
}
}  // namespace bdebooks
