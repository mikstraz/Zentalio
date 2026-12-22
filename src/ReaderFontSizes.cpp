#include "ReaderFontSizes.h"

#include <cstring>
#include <iterator>
#include <numeric>

#include "BoardFontSizes.h"

namespace {
bool builtinFamilyActive(const SdCardFontRegistry* registry, const char* sdFamilyName) {
  return !(registry && sdFamilyName && sdFamilyName[0] != '\0' && registry->findFamily(sdFamilyName));
}

// The vector family that takes over above the built-in sizes: one of the
// built-in typeface if the card has it, so that the text keeps its look.
const SdCardFontFamilyInfo* largerSizesFamily(const SdCardFontRegistry* registry) {
  // No family is a vector family in a build without vector fonts.
  if (!CROSSPOINT_VECTOR_FONTS || !registry) return nullptr;
  const SdCardFontFamilyInfo* first = nullptr;
  for (const auto& family : registry->getFamilies()) {
    if (!family.vector || family.name.size() > READER_FONT_FAMILY_NAME_MAX) continue;
    if (family.name.compare(0, strlen(BUILTIN_READER_TYPEFACE), BUILTIN_READER_TYPEFACE) == 0) return &family;
    if (!first) first = &family;
  }
  return first;
}
}  // namespace

std::vector<uint8_t> readerFontPointSizes(const SdCardFontRegistry* registry, const char* sdFamilyName) {
  if (registry && sdFamilyName && sdFamilyName[0] != '\0') {
    if (const auto* family = registry->findFamily(sdFamilyName)) {
      if (family->vector) {
        std::vector<uint8_t> sizes(MAX_VECTOR_READER_POINT_SIZE - MIN_VECTOR_READER_POINT_SIZE + 1);
        std::iota(sizes.begin(), sizes.end(), MIN_VECTOR_READER_POINT_SIZE);
        return sizes;
      }
      auto sizes = family->availableSizes();
      if (!sizes.empty()) return sizes;
    }
  }
  return {std::begin(BUILTIN_READER_POINT_SIZES), std::end(BUILTIN_READER_POINT_SIZES)};
}

std::vector<uint8_t> readerFontSizeChoices(const SdCardFontRegistry* registry, const char* sdFamilyName) {
  std::vector<uint8_t> sizes = readerFontPointSizes(registry, sdFamilyName);
  if (builtinFamilyActive(registry, sdFamilyName) && largerSizesFamily(registry)) {
    sizes.reserve(sizes.size() + (MAX_VECTOR_READER_POINT_SIZE - sizes.back()) / 2);
    for (int pt = sizes.back() + 2; pt <= MAX_VECTOR_READER_POINT_SIZE; pt += 2) {
      sizes.push_back(static_cast<uint8_t>(pt));
    }
  }
  return sizes;
}

size_t currentReaderFontSizeChoice(const std::vector<uint8_t>& choices, const SdCardFontRegistry* registry,
                                   const char* sdFamilyName, const uint8_t storedPointSize) {
  // A card family's choices are its own sizes; a built-in family's also hold
  // the larger sizes it does not have.
  const uint8_t pt =
      builtinFamilyActive(registry, sdFamilyName)
          ? snapToNearestPointSize(BUILTIN_READER_POINT_SIZES, std::size(BUILTIN_READER_POINT_SIZES), storedPointSize)
          : snapToNearestPointSize(choices, storedPointSize);
  const auto found = std::find(choices.begin(), choices.end(), pt);
  return found == choices.end() ? 0 : static_cast<size_t>(found - choices.begin());
}

const SdCardFontFamilyInfo* readerFontFamilyForSize(const SdCardFontRegistry* registry, const char* sdFamilyName,
                                                    const uint8_t pointSize) {
  if (!builtinFamilyActive(registry, sdFamilyName)) return nullptr;
  const auto* const end = std::end(BUILTIN_READER_POINT_SIZES);
  if (std::find(std::begin(BUILTIN_READER_POINT_SIZES), end, pointSize) != end) return nullptr;
  return largerSizesFamily(registry);
}

uint8_t snapToNearestPointSize(const uint8_t* sizes, const size_t count, const uint8_t pt) {
  if (!sizes || count == 0) return pt;

  uint8_t best = sizes[0];
  uint8_t bestDelta = best > pt ? best - pt : pt - best;
  for (size_t i = 1; i < count; i++) {
    const uint8_t delta = sizes[i] > pt ? sizes[i] - pt : pt - sizes[i];
    // Strictly-less keeps the smaller size on a tie, since `sizes` is ascending.
    if (delta < bestDelta) {
      best = sizes[i];
      bestDelta = delta;
    }
  }
  return best;
}
