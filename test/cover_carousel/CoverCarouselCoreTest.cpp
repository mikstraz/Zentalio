#include <gtest/gtest.h>

#include "activities/library/CoverCarouselCore.h"

using namespace coverCarousel;

TEST(CoverCarousel, TheChosenCoverIsCenteredAtTheTop) {
  const Box middle = box(0, 100);
  EXPECT_EQ(middle.x, 192);
  EXPECT_EQ(middle.y, 100);
  EXPECT_EQ(middle.width, CENTER_WIDTH);
  EXPECT_EQ(middle.height, CENTER_HEIGHT);
  EXPECT_EQ(middle.x + middle.width / 2, SCREEN_WIDTH / 2);
}

TEST(CoverCarousel, TheNeighboursAreSmallerAndCutByTheScreenEdges) {
  const Box middle = box(0, 100);
  const Box left = box(-1, 100);
  const Box right = box(1, 100);
  EXPECT_EQ(left.width, SIDE_WIDTH);
  EXPECT_EQ(left.height, SIDE_HEIGHT);
  EXPECT_EQ(right.width, SIDE_WIDTH);
  EXPECT_EQ(right.height, SIDE_HEIGHT);
  EXPECT_LT(left.width, middle.width);
  EXPECT_LT(left.height, middle.height);
  EXPECT_LT(left.x, 0);
  EXPECT_GT(right.x + right.width, SCREEN_WIDTH);
  // Each neighbour is as far from the chosen cover as the other, and centered on its height.
  EXPECT_EQ(middle.x - (left.x + left.width), right.x - (middle.x + middle.width));
  EXPECT_GT(middle.x - (left.x + left.width), 0);
  EXPECT_EQ(left.y - middle.y, (middle.y + middle.height) - (left.y + left.height));
  EXPECT_EQ(right.y, left.y);
}

TEST(CoverCarousel, ATouchBelongsToTheNearestCover) {
  const Box middle = box(0, 0);
  const Box left = box(-1, 0);
  const Box right = box(1, 0);
  EXPECT_EQ(offsetAt(0), -1);
  EXPECT_EQ(offsetAt(left.x + left.width - 1), -1);
  EXPECT_EQ(offsetAt(middle.x), 0);
  EXPECT_EQ(offsetAt(SCREEN_WIDTH / 2), 0);
  EXPECT_EQ(offsetAt(middle.x + middle.width - 1), 0);
  EXPECT_EQ(offsetAt(right.x), 1);
  EXPECT_EQ(offsetAt(SCREEN_WIDTH - 1), 1);
  // The gap between two covers is split in its middle.
  const int gap = middle.x - (left.x + left.width);
  EXPECT_EQ(offsetAt(middle.x - gap / 2 - 1), -1);
  EXPECT_EQ(offsetAt(middle.x - gap / 2), 0);
  EXPECT_EQ(offsetAt(middle.x + middle.width + gap / 2 - 1), 0);
  EXPECT_EQ(offsetAt(middle.x + middle.width + gap / 2), 1);
}

TEST(CoverCarousel, NoBookIsShownPastEitherEndOfTheList) {
  EXPECT_EQ(entryAt(0, -1, 5), -1);
  EXPECT_EQ(entryAt(0, 0, 5), 0);
  EXPECT_EQ(entryAt(0, 1, 5), 1);
  EXPECT_EQ(entryAt(4, 1, 5), -1);
  EXPECT_EQ(entryAt(4, -2, 5), 2);
  EXPECT_EQ(entryAt(3, 2, 5), -1);
  EXPECT_EQ(entryAt(0, 0, 0), -1);
  EXPECT_EQ(entryAt(0, 0, 1), 0);
  EXPECT_EQ(entryAt(0, 1, 1), -1);
}

TEST(CoverCarousel, AMoveStopsAtTheEndsOfTheList) {
  EXPECT_EQ(moved(2, 1, 5), 3);
  EXPECT_EQ(moved(2, -1, 5), 1);
  EXPECT_EQ(moved(0, -1, 5), 0);
  EXPECT_EQ(moved(4, 1, 5), 4);
  EXPECT_EQ(moved(1, 9, 5), 4);
  EXPECT_EQ(moved(3, -9, 5), 0);
}

TEST(CoverCarousel, AShorterListPullsTheChosenPlaceBackOntoABook) {
  EXPECT_EQ(moved(7, 0, 5), 4);
  EXPECT_EQ(moved(7, 0, 1), 0);
  EXPECT_EQ(moved(7, 0, 0), 0);
  EXPECT_EQ(moved(0, 1, 0), 0);
}
