#include "ChessStore.h"

#if CROSSPOINT_CHESS

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <cstring>

namespace {
constexpr char TEMP_PATH[] = "/.crosspoint/chess.tmp";
// The first line names the format; the second holds the moves (chess::Game::serialize).
constexpr char HEADER[] = "zentalio-chess 1\n";
constexpr size_t HEADER_BYTES = sizeof(HEADER) - 1;
constexpr size_t FILE_BYTES = HEADER_BYTES + chess::Game::TEXT_BYTES;
}  // namespace

bool chessStore::load(chess::Game& game) {
  game.reset();
  if (!Storage.exists(PATH)) return false;
  HalFile file = Storage.open(PATH);
  if (!file) return false;
  // The whole file is small: at most FILE_BYTES (about 3.6 KB), freed on return.
  const auto buffer = makeUniqueNoThrow<char[]>(FILE_BYTES);
  if (!buffer) {
    LOG_ERR("CHESS", "OOM: reading the saved game (%u bytes)", static_cast<unsigned>(FILE_BYTES));
    file.close();
    return false;
  }
  const int got = file.read(buffer.get(), FILE_BYTES);
  file.close();
  if (got < static_cast<int>(HEADER_BYTES) || memcmp(buffer.get(), HEADER, HEADER_BYTES) != 0) {
    LOG_ERR("CHESS", "Saved game not recognised; starting a new one");
    return false;
  }
  if (!game.deserialize(buffer.get() + HEADER_BYTES, static_cast<size_t>(got) - HEADER_BYTES)) {
    LOG_ERR("CHESS", "Saved game has an illegal move; starting a new one");
    return false;
  }
  return true;
}

bool chessStore::save(const chess::Game& game) {
  const auto buffer = makeUniqueNoThrow<char[]>(FILE_BYTES);
  if (!buffer) {
    LOG_ERR("CHESS", "OOM: saving the game (%u bytes)", static_cast<unsigned>(FILE_BYTES));
    return false;
  }
  memcpy(buffer.get(), HEADER, HEADER_BYTES);
  size_t length = HEADER_BYTES + game.serialize(buffer.get() + HEADER_BYTES, chess::Game::TEXT_BYTES);
  buffer[length++] = '\n';

  Storage.mkdir("/.crosspoint");
  HalFile out = Storage.open(TEMP_PATH, O_RDWR | O_CREAT | O_TRUNC);
  if (!out) {
    LOG_ERR("CHESS", "Cannot write the saved game");
    return false;
  }
  const bool written = out.write(buffer.get(), length) == length;
  // A failed close can leave a short file: keep the old game then.
  const bool closed = out.close();
  if (!written || !closed || !Storage.replaceFile(TEMP_PATH, PATH)) {
    LOG_ERR("CHESS", "Saving the game failed");
    Storage.remove(TEMP_PATH);
    return false;
  }
  return true;
}

#endif
