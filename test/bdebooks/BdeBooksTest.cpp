#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "BdeBooksParser.h"

namespace {
// Structural fixture from the public English genre/detail pages, 2026-12-02.
// Covers and unrelated site chrome are deliberately omitted.
const std::string OPEN = "<ul class='grid-books fl-grid' data-fl-grid role='list'>";
const std::string CLOSE = "</ul>";
std::string book(const std::string& title, bool epub = true,
                 const std::string& path = "/en/books/dracula-by-bram-stoker/") {
  return "<li class='fl-item'><article><a class='book-title book-card__link' href='" + path + "'>" + title +
         "</a><div class='book-author f2-card__author'>Bram Stoker</div></article><ul class='fl-chips'>"
         "<li class='fl-chip fl-chip--pdf'>PDF</li>" +
         (epub ? std::string("<li class='fl-chip fl-chip--epub'>EPUB</li>") : "") + "</ul></li>";
}
bool parse(bdebooks::Parser& parser, const std::string& html, size_t chunk = 1) {
  for (size_t at = 0; at < html.size(); at += chunk) parser.feed(html.data() + at, std::min(chunk, html.size() - at));
  return parser.finish();
}
}  // namespace

TEST(BdeBooks, PreservesOrderFiltersPdfAndDecodesEntitiesAtEveryChunkSize) {
  const auto html = OPEN + book("PDF only", false) + book("Dracula &amp; Friends &#x2014; &#233;") +
                    book("Next <em>book</em>") + CLOSE;
  for (size_t chunk : {1, 7, 128, 8192}) {
    bdebooks::Page page;
    bdebooks::Parser parser(page);
    ASSERT_TRUE(parse(parser, html, chunk));
    ASSERT_EQ(page.count, 2u);
    EXPECT_STREQ(page.books[0].title, "Dracula & Friends — é");
    EXPECT_STREQ(page.books[0].author, "Bram Stoker");
    EXPECT_STREQ(page.books[1].title, "Next book");
  }
}
TEST(BdeBooks, WindowsDoNotRepeatOrSkipBooks) {
  std::string html = OPEN;
  for (int i = 0; i < 21; ++i) html += book(std::to_string(i));
  html += CLOSE;
  for (size_t offset : {0, 8, 16}) {
    bdebooks::Page page;
    bdebooks::Parser parser(page, offset);
    ASSERT_TRUE(parse(parser, html));
    EXPECT_EQ(page.total, 21u);
    EXPECT_EQ(page.count, std::min(size_t(8), 21 - offset));
    EXPECT_EQ(std::string(page.books[0].title), std::to_string(offset));
    EXPECT_EQ(std::string(page.books[page.count - 1].title), std::to_string(offset + page.count - 1));
  }
}
TEST(BdeBooks, FollowsSortedPagerAndKeepsEmptyPagesNavigable) {
  const auto html = OPEN + book("PDF", false) + CLOSE +
                    "<nav><a rel='prev nofollow' href='/en/genres/comics/?_sort_by=popularity'>Prev</a>"
                    "<a rel='next nofollow' "
                    "href='https://bdebooks.com/en/genres/comics/?_sort_by=popularity&amp;_paged=3'>Next</a></nav>";
  bdebooks::Page page;
  bdebooks::Parser parser(page);
  ASSERT_TRUE(parse(parser, html));
  EXPECT_EQ(page.count, 0u);
  EXPECT_STREQ(page.next, "/en/genres/comics/?_sort_by=popularity&_paged=3");
  EXPECT_TRUE(bdebooks::pagePath(page.next, "comics"));
  EXPECT_TRUE(bdebooks::pagePath(page.previous, "comics"));
}
TEST(BdeBooks, IgnoresScriptsStylesCommentsAndOversizeCoverTags) {
  const auto html = "<!-- " + OPEN + book("Hidden") + CLOSE +
                    " -->"
                    "<script>let x = '<a href=\"broken'; if (1 < 2) {} " +
                    OPEN + book("Fake") + CLOSE +
                    "</script >"
                    "<style>a:before{content:'<a>'}</style>" +
                    OPEN + "<img alt='" + std::string(9000, 'x') + "'>" + book("Visible") + CLOSE;
  bdebooks::Page page;
  bdebooks::Parser parser(page);
  ASSERT_TRUE(parse(parser, html));
  ASSERT_EQ(page.count, 1u);
  EXPECT_STREQ(page.books[0].title, "Visible");
}
TEST(BdeBooks, RejectsChallengesTruncationAndBrokenEpubRows) {
  for (const auto& html :
       {std::string("<html>Checking your browser...</html>"), OPEN + book("Truncated"), OPEN + book("", true) + CLOSE,
        OPEN + book("Unsafe", true, "https://evil.test/book/") + CLOSE}) {
    bdebooks::Page page;
    bdebooks::Parser parser(page);
    EXPECT_FALSE(parse(parser, html));
  }
}
TEST(BdeBooks, BoundsTextAtUtf8BoundaryAndRejectsOversizePaths) {
  bdebooks::Page page;
  bdebooks::Parser parser(page);
  ASSERT_TRUE(parse(parser, OPEN + book(std::string(189, 'a') + "é€") + CLOSE));
  EXPECT_EQ(std::string(page.books[0].title), std::string(189, 'a') + "é");
  bdebooks::Parser bad(page);
  EXPECT_FALSE(parse(bad, OPEN + book("Long URL", true, "/en/books/" + std::string(280, 'a') + "/") + CLOSE));
}
TEST(BdeBooks, ExtractsOnlyTheEpubPostForm) {
  const std::string html =
      "<meta name='description' content='A &quot;classic&quot; story.'>"
      "<form method='post' data-bde-format='pdf'><button name='go' value='download.111'>PDF</button></form>"
      "<form hidden method='post' data-bde-download data-bde-format='epub'>"
      "<button type='submit' name='go' value='download.128249'>Download EPUB</button></form>"
      "<button name='go' value='download.222'>Outside form</button>";
  bdebooks::Details details;
  bdebooks::Parser parser(details);
  ASSERT_TRUE(parse(parser, html));
  EXPECT_STREQ(details.action, "download.128249");
  EXPECT_STREQ(details.description, "A \"classic\" story.");
}
TEST(BdeBooks, RejectsMissingAndInvalidDownloadActions) {
  for (const auto& action : {"", "download.12&evil=true", "download.-1", "read.123"}) {
    bdebooks::Details details;
    bdebooks::Parser parser(details);
    EXPECT_FALSE(parse(parser, "<form method='post' data-bde-format='epub'><button name='go' value='" +
                                   std::string(action) + "'></button></form>"));
  }
}
TEST(BdeBooks, RestrictsNavigationToEnglishAndTheSamePopularityGenre) {
  EXPECT_TRUE(bdebooks::bookPath("/en/books/dracula-by-bram-stoker/"));
  for (const auto& url : {"/en/books/../foo/", "/bn/books/foo/", "//evil.test/en/books/a/", "/en/books/a/?go=1"})
    EXPECT_FALSE(bdebooks::bookPath(url));
  for (const auto& url :
       {"/en/genres/comics/?page=2", "/en/genres/comics/?_sort_by=latest", "/en/genres/poetry/?_sort_by=popularity",
        "/en/genres/comics/?_sort_by=popularity&_paged=2&x=1", "/en/genres/comics/?_sort_by=popularity&_paged="})
    EXPECT_FALSE(bdebooks::pagePath(url, "comics"));
  EXPECT_TRUE(bdebooks::downloadUrl("https://bdebooks.com/dl/v1/token.epub"));
  for (const auto& url :
       {"http://bdebooks.com/dl/a", "https://bdebooks.com.evil/dl/a", "https://bdebooks.com/dl/a\r\nX: 1",
        "https://evil.test/dl/a", "https://bdebooks.com/en/books/a/"})
    EXPECT_FALSE(bdebooks::downloadUrl(url));
}
