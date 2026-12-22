#include <gtest/gtest.h>

#include "clippings/HighlightListCore.h"

using highlightList::Index;

TEST(HighlightList, AnEmptyListHasNoEntries) {
  const Index index;
  size_t book = 99;
  size_t clipping = 99;
  EXPECT_EQ(index.total, 0u);
  EXPECT_FALSE(index.locate(0, book, clipping));
}

TEST(HighlightList, NumbersTheBooksOneAfterTheOther) {
  Index index;
  index.setCount(0, 2);
  index.setCount(1, 0);  // a book without highlights takes no place
  index.setCount(2, 3);
  ASSERT_EQ(index.total, 5u);

  const size_t books[] = {0, 0, 2, 2, 2};
  const size_t clippings[] = {0, 1, 0, 1, 2};
  for (size_t entry = 0; entry < index.total; ++entry) {
    size_t book = 99;
    size_t clipping = 99;
    ASSERT_TRUE(index.locate(entry, book, clipping)) << entry;
    EXPECT_EQ(book, books[entry]) << entry;
    EXPECT_EQ(clipping, clippings[entry]) << entry;
  }
}

TEST(HighlightList, HasNoEntryPastTheLastOne) {
  Index index;
  index.setCount(0, 2);
  index.setCount(highlightList::MAX_BOOKS - 1, 1);
  size_t book = 99;
  size_t clipping = 99;
  ASSERT_TRUE(index.locate(2, book, clipping));
  EXPECT_EQ(book, highlightList::MAX_BOOKS - 1);
  EXPECT_EQ(clipping, 0u);
  EXPECT_FALSE(index.locate(3, book, clipping));
  EXPECT_FALSE(index.locate(SIZE_MAX, book, clipping));
}

TEST(HighlightList, CountingABookAgainReplacesItsCount) {
  Index index;
  index.setCount(1, 4);
  index.setCount(1, 1);
  EXPECT_EQ(index.total, 1u);
  size_t book = 99;
  size_t clipping = 99;
  ASSERT_TRUE(index.locate(0, book, clipping));
  EXPECT_EQ(book, 1u);
  EXPECT_EQ(clipping, 0u);
  EXPECT_FALSE(index.locate(1, book, clipping));
  index.setCount(highlightList::MAX_BOOKS, 7);  // not a book of the list
  EXPECT_EQ(index.total, 1u);
}
