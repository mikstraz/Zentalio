#pragma once

// Where the covers of the Library's carousel sit and which book each one shows:
// the chosen book in the middle and one smaller neighbour on each side, cut by the
// screen edge. Plain C++ with host tests. Not the SDK's FreeInkUI component of
// the same name: Zentalio screens draw without FreeInkUI frames.
namespace coverCarousel {

struct Box {
  int x;
  int y;
  int width;
  int height;
};

// Panel pixels for the 684 x 1216 portrait screen.
constexpr int SCREEN_WIDTH = 684;
constexpr int CENTER_WIDTH = 300;
constexpr int CENTER_HEIGHT = 450;
constexpr int SIDE_WIDTH = 236;
constexpr int SIDE_HEIGHT = 354;
// From the middle of one cover to the middle of the next.
constexpr int PITCH = 290;
constexpr int HEIGHT = CENTER_HEIGHT;
constexpr int CENTER_LEFT = (SCREEN_WIDTH - CENTER_WIDTH) / 2;
// Half of the space between the middle cover and a neighbour.
constexpr int HALF_GAP = (PITCH - CENTER_WIDTH / 2 - SIDE_WIDTH / 2) / 2;

// The cover at offset -1 (left), 0 (middle) or 1 (right); top is the carousel's top edge.
constexpr Box box(const int offset, const int top) {
  if (offset == 0) return {CENTER_LEFT, top, CENTER_WIDTH, CENTER_HEIGHT};
  return {SCREEN_WIDTH / 2 + offset * PITCH - SIDE_WIDTH / 2, top + (CENTER_HEIGHT - SIDE_HEIGHT) / 2, SIDE_WIDTH,
          SIDE_HEIGHT};
}

// The offset of the cover a touch at x belongs to. The gap between two covers is
// split in its middle.
constexpr int offsetAt(const int x) {
  if (x < CENTER_LEFT - HALF_GAP) return -1;
  if (x >= CENTER_LEFT + CENTER_WIDTH + HALF_GAP) return 1;
  return 0;
}

// The book at offset from the chosen one, or -1 where the list ends.
constexpr int entryAt(const int chosen, const int offset, const int count) {
  const int entry = chosen + offset;
  return entry >= 0 && entry < count ? entry : -1;
}

// The chosen book after a move by delta, kept inside the list.
constexpr int moved(const int chosen, const int delta, const int count) {
  if (count <= 0) return 0;
  const int target = chosen + delta;
  return target < 0 ? 0 : target >= count ? count - 1 : target;
}

}  // namespace coverCarousel
