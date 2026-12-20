#include "options.h"

namespace core {
Options &options() {
  static Options o;
  return o;
}
}  // namespace core
